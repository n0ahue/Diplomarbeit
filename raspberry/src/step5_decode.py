#!/usr/bin/env python3
"""Schritt 5 des ADS-B-Decoders: Inhalt der Nachrichten lesen.

Aufruf (am Pi, mit einer Aufnahme):
    python3 step5_decode.py capture.bin

Aus jeder fehlerfreien DF-17-Nachricht (Aufbau: 8 Bit DF/CA | 24 Bit ICAO | 56 Bit ME | 24 Bit CRC)
wird der ME-Teil ("Message, Extended squitter") ausgewertet. Sein Typ steht in den ersten 5 Bit (TC):
   TC  1- 4   Flugzeugkennung (Callsign)
   TC  9-18   Position + Hoehe (Barometer)
   TC 19      Geschwindigkeit und Kurs
Die Position ist in "CPR" verpackt: Es gibt gerade (even) und ungerade (odd) Nachrichten.
Aus einem Paar (gerade + ungerade, nicht aelter als 10 s) wird die Position berechnet.

Benoetigt step2_preamble.py, step3_bits.py und step4_crc.py im selben Ordner.
"""
import math
import sys
import numpy as np

from step2_preamble import load_magnitude, find_preambles, SAMPLE_RATE
from step3_bits import read_bits, bits_to_hex
from step4_crc import crc_remainder

CHARSET = "#ABCDEFGHIJKLMNOPQRSTUVWXYZ#####_###############0123456789######"
PAIR_MAX_MS = 10_000          # gerade + ungerade Nachricht duerfen max. 10 s auseinander liegen


# ---------------------------------------------------------------- Felder lesen
def me_of(hexmsg):
    """Die 56 Bit 'ME' einer 112-Bit-Nachricht als Zahl (CRC unten abschneiden)."""
    return (int(hexmsg, 16) >> 24) & ((1 << 56) - 1)


def decode_callsign(me):
    # 8 Zeichen zu je 6 Bit, beginnend bei ME-Bit 8
    chars = [CHARSET[(me >> (42 - 6 * i)) & 0x3F] for i in range(8)]
    return "".join(chars).replace("_", " ").replace("#", "").strip()


def decode_altitude(me):
    """Hoehe in Fuss (nur mit Q-Bit = 25-Fuss-Schritte), sonst None."""
    ac12 = (me >> 36) & 0xFFF
    if not (ac12 & 0x10):                       # Q-Bit nicht gesetzt: alter Gillham-Code, ignorieren
        return None
    n = ((ac12 & 0x0FE0) >> 1) | (ac12 & 0x000F)   # Q-Bit herausnehmen
    return n * 25 - 1000


def decode_velocity(me):
    """(Geschwindigkeit in kt, Kurs in Grad, Steigrate in ft/min) oder None."""
    st = (me >> 48) & 7                          # Untertyp: 1 = Boden, 2 = Ueberschall
    if st not in (1, 2):
        return None
    s_ew = (me >> 42) & 1
    v_ew = (me >> 32) & 0x3FF
    s_ns = (me >> 31) & 1
    v_ns = (me >> 21) & 0x3FF
    if v_ew == 0 or v_ns == 0:
        return None
    mult = 4 if st == 2 else 1
    vx = (v_ew - 1) * mult * (-1 if s_ew else 1)     # Ost-West: Vorzeichen 1 = nach Westen
    vy = (v_ns - 1) * mult * (-1 if s_ns else 1)     # Nord-Sued: Vorzeichen 1 = nach Sueden
    speed = math.hypot(vx, vy)
    heading = math.degrees(math.atan2(vx, vy)) % 360
    s_vr = (me >> 19) & 1
    vr = (me >> 10) & 0x1FF
    vrate = None if vr == 0 else (vr - 1) * 64 * (-1 if s_vr else 1)
    return speed, heading, vrate


def cpr_fields(me):
    """(odd-Flag, lat_cpr, lon_cpr)"""
    return (me >> 34) & 1, (me >> 17) & 0x1FFFF, me & 0x1FFFF


# ---------------------------------------------------------------- Position (CPR)
def nl(lat):
    """Anzahl Laengenzonen auf dieser Breite (1..59)."""
    lat = abs(lat)
    if lat == 0:
        return 59
    if lat == 87:
        return 2
    if lat > 87:
        return 1
    a = 1 - (1 - math.cos(math.pi / 30)) / (math.cos(math.radians(lat)) ** 2)
    return int(math.floor(2 * math.pi / math.acos(a)))


def cpr_global(even, odd, newest_is_odd):
    """even/odd = (lat_cpr, lon_cpr). Gibt (lat, lon) oder None zurueck."""
    lat_e, lon_e = even[0] / 131072.0, even[1] / 131072.0
    lat_o, lon_o = odd[0] / 131072.0, odd[1] / 131072.0
    j = math.floor(59 * lat_e - 60 * lat_o + 0.5)
    rlat_e = 6.0 * ((j % 60) + lat_e)
    rlat_o = (360.0 / 59.0) * ((j % 59) + lat_o)
    if rlat_e >= 270: rlat_e -= 360
    if rlat_o >= 270: rlat_o -= 360
    if nl(rlat_e) != nl(rlat_o):
        return None                              # Paar ueber Zonengrenze: unbrauchbar
    if newest_is_odd:
        lat = rlat_o
        ni = max(nl(lat) - 1, 1)
        m = math.floor(lon_e * (nl(lat) - 1) - lon_o * nl(lat) + 0.5)
        lon = (360.0 / ni) * ((m % ni) + lon_o)
    else:
        lat = rlat_e
        ni = max(nl(lat), 1)
        m = math.floor(lon_e * (nl(lat) - 1) - lon_o * nl(lat) + 0.5)
        lon = (360.0 / ni) * ((m % ni) + lon_e)
    if lon >= 180:
        lon -= 360
    return lat, lon


# ---------------------------------------------------------------- Flugzeug-Speicher
class Aircraft:
    def __init__(self, icao):
        self.icao = icao
        self.callsign = None
        self.alt = None
        self.speed = self.heading = self.vrate = None
        self.lat = self.lon = None
        self.even = None          # (zeit_ms, lat_cpr, lon_cpr)
        self.odd = None
        self.count = 0

    def update(self, t_ms, hexmsg):
        self.count += 1
        me = me_of(hexmsg)
        tc = me >> 51
        if 1 <= tc <= 4:
            self.callsign = decode_callsign(me)
        elif 9 <= tc <= 18:
            alt = decode_altitude(me)
            if alt is not None:
                self.alt = alt
            odd, la, lo = cpr_fields(me)
            if odd:
                self.odd = (t_ms, la, lo)
            else:
                self.even = (t_ms, la, lo)
            if self.even and self.odd and abs(self.even[0] - self.odd[0]) <= PAIR_MAX_MS:
                pos = cpr_global(self.even[1:], self.odd[1:], newest_is_odd=bool(odd))
                if pos and -90 <= pos[0] <= 90:
                    self.lat, self.lon = pos
        elif tc == 19:
            v = decode_velocity(me)
            if v:
                self.speed, self.heading, self.vrate = v


def decode_capture(path):
    m = load_magnitude(path)
    noise = float(np.median(m))
    starts, _ = find_preambles(m, noise * 3)
    planes = {}
    for s in starts:
        bits = read_bits(m, int(s))
        if bits is None:
            continue
        h = bits_to_hex(bits)
        if (int(h[:2], 16) >> 3) != 17:
            continue
        if crc_remainder(int(h, 16), 112) != 0:
            continue
        icao = h[2:8]
        planes.setdefault(icao, Aircraft(icao)).update(s / SAMPLE_RATE * 1000, h)
    return planes


def main():
    if len(sys.argv) < 2:
        sys.exit("Aufruf: python3 step5_decode.py capture.bin")
    planes = decode_capture(sys.argv[1])
    print(f"Flugzeuge mit fehlerfreien ADS-B-Nachrichten: {len(planes)}\n")
    print("ICAO    Callsign  Hoehe[ft]  Speed[kt]  Kurs[Grad]  Steigrate  Position            Nachr.")
    for p in sorted(planes.values(), key=lambda a: -a.count):
        f = lambda v, fmt: "-" if v is None else format(v, fmt)
        pos = "-" if p.lat is None else f"{p.lat:8.4f} {p.lon:8.4f}"
        print(f"{p.icao}  {p.callsign or '-':8s}  {f(p.alt, '9d'):>9s}  {f(p.speed, '9.0f'):>9s}  "
              f"{f(p.heading, '10.0f'):>10s}  {f(p.vrate, '9d'):>9s}  {pos:19s} {p.count:5d}")


if __name__ == "__main__":
    main()
