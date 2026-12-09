#!/usr/bin/env python3
"""Schritt 2 des ADS-B-Decoders: den Vorspann (Preamble) finden.

Aufruf (am Pi, mit der Aufnahme aus Schritt 1):
    python3 step2_preamble.py capture.bin

Eine ADS-B-Nachricht beginnt mit 4 kurzen Impulsen (je 0,5 us lang):
    bei 0 us, 1,0 us, 3,5 us und 4,5 us
Bei 2 Messpunkten pro us sind das die Messpunkte Nr. 0, 2, 7 und 9
(Nr. 0 = erster Messpunkt der Nachricht). Dazwischen und danach ist Ruhe.
Ab Messpunkt 16 (= 8 us) kommen die 112 Datenbits.

Das Programm sucht diese Form an jeder Stelle der Aufnahme.
"""
import sys
import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

SAMPLE_RATE = 2_000_000
PULSE_POS = (0, 2, 7, 9)           # Messpunkte der 4 Impulse


def load_magnitude(path):
    raw = np.fromfile(path, dtype=np.uint8)
    if raw.size < 2000:
        sys.exit("Datei ist leer oder viel zu kurz - Aufnahme pruefen.")
    raw = raw[: raw.size // 2 * 2]
    i = raw[0::2].astype(np.float32) - 127.5
    q = raw[1::2].astype(np.float32) - 127.5
    return np.sqrt(i * i + q * q)


def find_preambles(m, min_level):
    """Gibt die Startpositionen aller Stellen zurueck, die wie ein Vorspann aussehen."""
    n = m.size - 16
    # m0..m15 = der Reihe nach verschobene Kopien, damit wir alle Stellen auf einmal pruefen
    p = [m[k:k + n] for k in range(16)]

    # Form: Impulse bei 0,2,7,9 sind hoeher als ihre Nachbarn
    shape = (
        (p[0] > p[1]) & (p[1] < p[2]) & (p[2] > p[3]) & (p[3] < p[0]) &
        (p[4] < p[0]) & (p[5] < p[0]) & (p[6] < p[0]) &
        (p[7] > p[8]) & (p[8] < p[9]) & (p[9] > p[6])
    )
    # Pegel: die Ruhe zwischen den Impulsen muss deutlich unter dem Impulspegel liegen
    high = (p[0] + p[2] + p[7] + p[9]) / 6.0
    quiet = (p[4] < high) & (p[5] < high) & \
            (p[11] < high) & (p[12] < high) & (p[13] < high) & (p[14] < high)
    # Die Impulse selbst muessen deutlich ueber dem Rauschen liegen
    loud = (p[0] > min_level) & (p[2] > min_level) & (p[7] > min_level) & (p[9] > min_level)

    idx = np.flatnonzero(shape & quiet & loud)

    # Nachbarn zusammenfassen: pro Nachricht nur die staerkste Stelle behalten
    keep = []
    for i in idx:
        if keep and i - keep[-1] < 16:
            if high[i] > high[keep[-1]]:
                keep[-1] = i
        else:
            keep.append(i)
    return np.array(keep, dtype=np.int64), high


def main():
    if len(sys.argv) < 2:
        sys.exit("Aufruf: python3 step2_preamble.py capture.bin")
    m = load_magnitude(sys.argv[1])
    noise = float(np.median(m))
    min_level = noise * 3

    starts, high = find_preambles(m, min_level)
    seconds = m.size / SAMPLE_RATE
    print(f"Rauschpegel:            {noise:.1f}")
    print(f"Moegliche Nachrichten:  {starts.size}  in {seconds:.2f} s  ({starts.size / seconds:.0f} pro Sekunde)")
    print("(Das sind nur Kandidaten - einige sind Zufallstreffer im Rauschen.")
    print(" Erst Schritt 3 und 4 (Bits + Pruefsumme) zeigen, welche echt sind.)")

    if starts.size == 0:
        sys.exit("Keine Kandidaten gefunden.")

    print("\nDie 5 staerksten Kandidaten:")
    order = np.argsort(high[starts])[::-1][:6]
    for k in order[:5]:
        s = starts[k]
        print(f"  Zeit {s / SAMPLE_RATE * 1000:9.3f} ms   Pegel {high[s] * 6 / 4:5.1f}")

    # Bild: die 6 staerksten Kandidaten, je 30 Messpunkte (15 us)
    fig, axes = plt.subplots(2, 3, figsize=(12, 6), sharey=False)
    for ax, k in zip(axes.flat, order):
        s = starts[k]
        seg = m[s - 2: s + 28]
        x = (np.arange(seg.size) - 2) * 0.5
        ax.plot(x, seg, "o-", markersize=3, linewidth=0.8)
        for pos in PULSE_POS:
            ax.axvline(pos * 0.5, color="red", linestyle=":", linewidth=0.8)
        ax.axvline(8.0, color="green", linestyle="--", linewidth=0.8)
        ax.set_title(f"bei {s / SAMPLE_RATE * 1000:.2f} ms", fontsize=9)
        ax.set_xlabel("us ab Nachrichtenbeginn")
    fig.suptitle("Kandidaten: rote Linien = erwartete Impulse, gruen = Beginn der Datenbits")
    fig.tight_layout()
    fig.savefig("step2.png", dpi=110)
    print("\nBild gespeichert: step2.png")


if __name__ == "__main__":
    main()
