#!/usr/bin/env python3
"""Schritt 6 des ADS-B-Decoders: Dauerbetrieb (live) mit JSON-Ausgabe.

Live vom SDR-Stick (readsb vorher stoppen, Stick braucht root):
    sudo python3 step6_live.py

Zum Testen mit einer Aufnahme (ohne Stick):
    python3 step6_live.py --file capture10.bin

Das Programm
  1. holt vom Stick laufend Messpunkte (je 1 Sekunde = 2 Mio. Messpunkte),
  2. sucht Vorspann, liest Bits, prueft CRC, liest Inhalt  (Schritte 2-5),
  3. merkt sich alle Flugzeuge und schreibt sie einmal pro Sekunde als JSON-Datei
     im gleichen Format wie readsb (aircraft.json).

Zwischen zwei Sekunden-Stuecken bleibt ein Rest (300 Messpunkte) erhalten, damit eine
Nachricht, die genau an der Grenze liegt, nicht verloren geht.

Benoetigt step2_preamble.py, step3_bits.py, step4_crc.py, step5_decode.py im selben Ordner.
"""
import argparse
import json
import os
import subprocess
import sys
import time
import numpy as np

from step2_preamble import find_preambles, SAMPLE_RATE
from step3_bits import read_bits, bits_to_hex
from step4_crc import crc_remainder
from step5_decode import Aircraft, me_of

OVERLAP = 300                 # Messpunkte, die zwischen zwei Stuecken uebernommen werden
MSG_LEN = 240                 # Laenge einer Nachricht in Messpunkten (16 Vorspann + 224 Daten)
MAX_KEEP_S = 120              # Flugzeuge, die so lange stumm sind, werden vergessen

# Tabelle fuer die 1-Bit-Korrektur: Welcher Rest entsteht, wenn genau Bit Nr. i falsch ist?
# (Die CRC ist linear: Rest(Nachricht mit Fehler) = Rest(richtige Nachricht) XOR Rest(Fehler).
#  Bei einer sonst richtigen Nachricht ist der Rest also direkt der Rest des Fehlers.)
SYNDROME_TO_BIT = {crc_remainder(1 << (111 - i), 112): i for i in range(112)}


class LiveAircraft(Aircraft):
    """Wie Aircraft aus Schritt 5, merkt sich zusaetzlich, wann etwas zuletzt kam."""
    def __init__(self, icao):
        super().__init__(icao)
        self.last_seen = 0.0          # Strom-Zeit in Sekunden
        self.last_pos = None

    def update(self, t_ms, hexmsg):
        super().update(t_ms, hexmsg)
        self.last_seen = t_ms / 1000.0
        tc = me_of(hexmsg) >> 51
        if 9 <= tc <= 18 and self.lat is not None:
            self.last_pos = t_ms / 1000.0


def bytes_to_mag(raw):
    """Rohbytes (I,Q,I,Q,...) -> Signalstaerke je Messpunkt."""
    raw = raw[: raw.size // 2 * 2]
    i = raw[0::2].astype(np.float32) - 127.5
    q = raw[1::2].astype(np.float32) - 127.5
    return np.sqrt(i * i + q * q)


def process_buffer(buf, base_index, min_start, planes, fix=True):
    """Sucht Nachrichten in 'buf'. base_index = Nummer des ersten Messpunkts im Gesamtstrom.
    Nur Starts ab 'min_start' zaehlen (davor liegt, was im vorigen Stueck schon fertig war).
    fix=True: Nachrichten mit genau einem falschen Bit werden repariert.
    Gibt (gueltige Nachrichten, davon repariert) zurueck."""
    noise = float(np.median(buf))
    starts, _ = find_preambles(buf, max(noise * 3, 1.5))
    valid = 0
    fixed = 0
    for s in starts:
        if s < min_start:
            continue
        bits = read_bits(buf, int(s))
        if bits is None:                                   # Nachricht reicht ueber das Ende -> naechstes Mal
            continue
        h = bits_to_hex(bits)
        if (int(h[:2], 16) >> 3) != 17:
            continue
        value = int(h, 16)
        rest = crc_remainder(value, 112)
        if rest != 0:
            bit = SYNDROME_TO_BIT.get(rest) if fix else None
            if bit is None:
                continue                                   # nicht reparierbar -> verwerfen
            value ^= 1 << (111 - bit)                      # falsches Bit umdrehen
            h = f"{value:028X}"
            fixed += 1
        t_ms = (base_index + int(s)) / SAMPLE_RATE * 1000.0
        icao = h[2:8]
        planes.setdefault(icao, LiveAircraft(icao)).update(t_ms, h)
        valid += 1
    return valid, fixed


def write_json(path, planes, now_s):
    """Schreibt die Flugzeuge im readsb-Format (aircraft.json). Erst temporaer, dann umbenennen,
    damit der API-Server nie eine halbe Datei liest."""
    out = []
    for p in planes.values():
        entry = {"hex": p.icao.lower(), "seen": round(now_s - p.last_seen, 1)}
        if p.callsign:
            entry["flight"] = p.callsign
        if p.alt is not None:
            entry["alt_baro"] = p.alt
        if p.lat is not None and p.last_pos is not None:
            entry["lat"] = round(p.lat, 6)
            entry["lon"] = round(p.lon, 6)
            entry["seen_pos"] = round(now_s - p.last_pos, 1)
        if p.speed is not None:
            entry["gs"] = round(p.speed, 1)
        if p.heading is not None:
            entry["track"] = round(p.heading, 1)
        if p.vrate is not None:
            entry["baro_rate"] = p.vrate
        out.append(entry)
    data = {"now": round(time.time(), 1), "messages": 0, "aircraft": out}
    tmp = path + ".tmp"
    with open(tmp, "w") as f:
        json.dump(data, f)
    os.replace(tmp, path)


def chunk_source(args, chunk_bytes):
    """Liefert Stueck fuer Stueck Rohbytes: aus Datei oder live vom Stick."""
    if args.file:
        with open(args.file, "rb") as f:
            while True:
                raw = f.read(chunk_bytes)
                if len(raw) < 2:
                    return
                yield np.frombuffer(raw, dtype=np.uint8)
    else:
        cmd = ["rtl_sdr", "-f", "1090000000", "-s", str(SAMPLE_RATE), "-g", str(args.gain), "-"]
        proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        try:
            while True:
                raw = proc.stdout.read(chunk_bytes)
                if len(raw) < 2:
                    sys.exit("rtl_sdr liefert keine Daten. Laeuft readsb noch (sudo systemctl stop readsb)? "
                             "Mit sudo gestartet?")
                yield np.frombuffer(raw, dtype=np.uint8)
        finally:
            proc.terminate()


def main():
    ap = argparse.ArgumentParser(description="Eigener ADS-B-Decoder, Dauerbetrieb")
    ap.add_argument("--file", help="Aufnahme statt Stick verwenden (zum Testen)")
    ap.add_argument("--out", default="/tmp/ownadsb/aircraft.json", help="Ausgabedatei (JSON)")
    ap.add_argument("--gain", type=float, default=40, help="Verstaerkung des Sticks (dB)")
    ap.add_argument("--chunk", type=float, default=1.0, help="Stueckgroesse in Sekunden")
    ap.add_argument("--seconds", type=float, default=0, help="nach so vielen Sekunden beenden (0 = endlos)")
    ap.add_argument("--no-fix", action="store_true", help="1-Bit-Korrektur ausschalten (fuer Vergleiche)")
    ap.add_argument("--status-every", type=int, default=1,
                    help="Statuszeile nur alle N Sekunden ausgeben (im Dienst z. B. 60, schont den Speicher)")
    args = ap.parse_args()

    os.makedirs(os.path.dirname(args.out) or ".", exist_ok=True)
    chunk_bytes = int(args.chunk * SAMPLE_RATE) * 2
    planes = {}
    carry = np.zeros(0, dtype=np.float32)
    total = 0                                          # Messpunkte, die schon verarbeitet wurden
    total_valid = 0
    total_fixed = 0
    print(f"Eigener ADS-B-Decoder laeuft ({'Datei ' + args.file if args.file else 'live vom Stick'}), "
          f"Ausgabe: {args.out}   (Strg+C beendet)")

    try:
        for raw in chunk_source(args, chunk_bytes):
            t0 = time.time()
            new = bytes_to_mag(raw)
            buf = np.concatenate((carry, new))
            base = total - carry.size
            min_start = max(0, carry.size - MSG_LEN)
            valid, fixed = process_buffer(buf, base, min_start, planes, fix=not args.no_fix)
            total += new.size
            total_valid += valid
            total_fixed += fixed
            carry = buf[-OVERLAP:].copy()

            now_s = total / SAMPLE_RATE
            for icao in [k for k, p in planes.items() if now_s - p.last_seen > MAX_KEEP_S]:
                del planes[icao]
            write_json(args.out, planes, now_s)

            with_pos = sum(1 for p in planes.values() if p.last_pos is not None)
            if int(round(now_s)) % max(args.status_every, 1) == 0:
                print(f"t={now_s:6.1f} s  gueltige Nachrichten: {valid:3d} (gesamt {total_valid}, repariert {total_fixed})  "
                      f"Flugzeuge: {len(planes)} (mit Position: {with_pos})  Rechenzeit: {time.time() - t0:.2f} s",
                      flush=True)
            if args.seconds and now_s >= args.seconds:
                break
    except KeyboardInterrupt:
        pass
    print(f"Beendet. Gesamt: {total_valid} gueltige Nachrichten (davon {total_fixed} repariert), "
          f"{len(planes)} Flugzeuge am Ende.")


if __name__ == "__main__":
    main()
