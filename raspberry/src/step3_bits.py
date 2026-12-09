#!/usr/bin/env python3
"""Schritt 3 des ADS-B-Decoders: aus den Messpunkten die Bits lesen.

Aufruf (am Pi, mit der Aufnahme aus Schritt 1):
    python3 step3_bits.py capture.bin

Ablauf:
  1. Vorspann suchen (wie in Schritt 2),
  2. ab Messpunkt 16 (= 8 us) die 112 Bits lesen:
       jedes Bit = 2 Messpunkte (a, b), je 0,5 us
       a > b  -> Bit 1   (Impuls in der ersten Haelfte)
       a < b  -> Bit 0   (Impuls in der zweiten Haelfte)
  3. die 112 Bits als 28 Hex-Zeichen ausgeben,
  4. die ersten 5 Bits sind der Nachrichtentyp "DF" (Downlink Format).
     DF 17 = ADS-B (Position, Kennung, Geschwindigkeit ...).

Die Pruefsumme (CRC) kommt erst in Schritt 4 - bis dahin sind auch Zufallstreffer dabei.
"""
import sys
from collections import Counter
import numpy as np

from step2_preamble import load_magnitude, find_preambles, SAMPLE_RATE

N_BITS = 112


def read_bits(m, start):
    """Liest 112 Bits ab dem Nachrichtenbeginn 'start' (Index des ersten Impulses)."""
    first = start + 16                                  # Datenbits beginnen nach 8 us
    seg = m[first: first + 2 * N_BITS]
    if seg.size < 2 * N_BITS:
        return None
    a = seg[0::2]                                       # erste Haelfte jedes Bits
    b = seg[1::2]                                       # zweite Haelfte jedes Bits
    return (a > b).astype(np.uint8)                     # 1 wenn erste Haelfte hoeher


def bits_to_hex(bits):
    """112 Bits (Werte 0/1) -> 28 Hex-Zeichen."""
    value = 0
    for bit in bits:
        value = (value << 1) | int(bit)
    return f"{value:028X}"


def main():
    if len(sys.argv) < 2:
        sys.exit("Aufruf: python3 step3_bits.py capture.bin")
    m = load_magnitude(sys.argv[1])
    noise = float(np.median(m))
    starts, high = find_preambles(m, noise * 3)

    rows = []                                            # (zeit_ms, hex, df)
    for s in starts:
        bits = read_bits(m, int(s))
        if bits is None:
            continue
        hexmsg = bits_to_hex(bits)
        df = int(hexmsg[:2], 16) >> 3                    # erste 5 Bits
        rows.append((s / SAMPLE_RATE * 1000, hexmsg, df))

    print(f"Kandidaten: {len(rows)}")
    print("\nHaeufigkeit der Nachrichtentypen (DF):")
    for df, count in sorted(Counter(r[2] for r in rows).items(), key=lambda x: -x[1]):
        note = "  <- ADS-B" if df == 17 else ("  <- ADS-B (Bodenstation/TIS-B)" if df == 18 else "")
        print(f"  DF {df:2d}: {count:4d}{note}")

    adsb = [r for r in rows if r[2] == 17]
    print(f"\nDie ersten 12 Nachrichten mit DF 17 (112 Bit = 28 Hex-Zeichen):")
    print("  Zeit[ms]   Nachricht                       ICAO(Flugzeug-Adresse)")
    for t, h, df in adsb[:12]:
        print(f"  {t:8.3f}   {h}    {h[2:8]}")


if __name__ == "__main__":
    main()
