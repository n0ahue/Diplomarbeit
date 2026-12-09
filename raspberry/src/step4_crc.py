#!/usr/bin/env python3
"""Schritt 4 des ADS-B-Decoders: Pruefsumme (CRC24) - welche Nachrichten sind echt?

Aufruf (am Pi, mit der Aufnahme aus Schritt 1):
    python3 step4_crc.py capture.bin

Die letzten 24 Bit jeder Nachricht sind eine Pruefsumme. Das Verfahren:
  - die ganze Nachricht (Daten + Pruefsumme) wird als riesige Binaerzahl durch ein
    festes "Generatorpolynom" (0x1FFF409) geteilt, per XOR statt Subtraktion,
  - bei einer fehlerfreien DF-17-Nachricht bleibt Rest 0 uebrig.
  - Ein einziger falsch gelesenes Bit aendert den Rest -> Nachricht wird verworfen.

Nachrichtenlaenge: DF 0, 4, 5, 11 = kurz (56 Bit), alle anderen (ab DF 16) = lang (112 Bit).

Bei den anderen Typen steckt in den letzten 24 Bit die ICAO-Adresse "eingerechnet"
(Adresse XOR Pruefsumme). Dort ist der Rest also die Flugzeug-Adresse. Wir akzeptieren
sie nur, wenn diese Adresse schon von einer sicher fehlerfreien Nachricht
(DF 17 oder DF 11) bekannt ist.

Benoetigt step2_preamble.py und step3_bits.py im selben Ordner.
"""
import sys
from collections import Counter
import numpy as np

from step2_preamble import load_magnitude, find_preambles, SAMPLE_RATE
from step3_bits import read_bits, bits_to_hex

POLY = 0x1FFF409            # Generatorpolynom von Mode S (25 Bit)
SHORT_DF = (0, 4, 5, 11)    # Nachrichtentypen mit nur 56 Bit


def crc_remainder(value, nbits):
    """Teilt die Nachricht (als Zahl mit nbits Bit) durch POLY, gibt den 24-Bit-Rest zurueck."""
    for shift in range(nbits - 25, -1, -1):
        if (value >> (shift + 24)) & 1:                 # oberstes Bit gesetzt?
            value ^= POLY << shift                      # dann "abziehen" (XOR)
    return value & 0xFFFFFF


def main():
    if len(sys.argv) < 2:
        sys.exit("Aufruf: python3 step4_crc.py capture.bin")
    m = load_magnitude(sys.argv[1])
    noise = float(np.median(m))
    starts, _ = find_preambles(m, noise * 3)

    msgs = []                                            # (zeit_ms, df, nbits, hex, rest)
    for s in starts:
        bits = read_bits(m, int(s))
        if bits is None:
            continue
        full = bits_to_hex(bits)
        df = int(full[:2], 16) >> 3
        nbits = 56 if df in SHORT_DF else 112
        hexmsg = full[: nbits // 4]
        rest = crc_remainder(int(hexmsg, 16), nbits)
        msgs.append((s / SAMPLE_RATE * 1000, df, nbits, hexmsg, rest))

    # Runde 1: sicher fehlerfrei = DF 17 mit Rest 0, DF 11 mit Rest < 128
    valid, known_icao = [], set()
    for t, df, nbits, h, rest in msgs:
        if df == 17 and rest == 0:
            valid.append((t, df, h[2:8], h))
            known_icao.add(h[2:8])
        elif df == 11 and rest < 128:
            valid.append((t, df, h[2:8], h))
            known_icao.add(h[2:8])
    # Runde 2: Rest = bekannte ICAO-Adresse -> ebenfalls gueltig
    for t, df, nbits, h, rest in msgs:
        if df in (0, 4, 5, 16, 20, 21) and f"{rest:06X}" in known_icao:
            valid.append((t, df, f"{rest:06X}", h))
    valid.sort()

    print(f"Kandidaten (Vorspann gefunden):   {len(msgs)}")
    print(f"Davon mit gueltiger Pruefsumme:   {len(valid)}")
    print(f"Verschiedene Flugzeuge (ICAO):    {len({v[2] for v in valid})}")
    print("\nGueltige Nachrichten je Typ:")
    for df, c in sorted(Counter(v[1] for v in valid).items()):
        print(f"  DF {df:2d}: {c}")
    print("\nFlugzeuge und Anzahl ihrer Nachrichten:")
    for icao, c in Counter(v[2] for v in valid).most_common():
        print(f"  {icao}: {c}")
    print("\nGueltige DF-17-Nachrichten:")
    for t, df, icao, h in valid:
        if df == 17:
            tc = int(h[8:10], 16) >> 3                   # Type Code: sagt, was die Nachricht enthaelt
            print(f"  {t:8.3f} ms  {icao}  TC {tc:2d}  {h}")


if __name__ == "__main__":
    main()
