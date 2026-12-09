#!/usr/bin/env python3
"""Schritt 1 des ADS-B-Decoders: Rohdaten des SDR-Sticks ansehen.

Aufnahme (am Pi, readsb vorher stoppen!):
    rtl_sdr -f 1090000000 -s 2000000 -g 40 -n 4000000 capture.bin

Auswerten:
    python3 step1_capture_view.py capture.bin

Das Programm
  1. liest die Rohdaten (abwechselnd I und Q, je 1 Byte, Wert 0..255),
  2. berechnet daraus die Signalstärke (Betrag) jedes Messpunkts,
  3. zeigt Rauschpegel und Spitzenwerte,
  4. speichert ein Bild (step1.png) mit der ganzen Aufnahme und einem Ausschnitt um den stärksten Impuls.
"""
import sys
import numpy as np
import matplotlib
matplotlib.use("Agg")            # Bild in Datei speichern, kein Fenster nötig
import matplotlib.pyplot as plt

SAMPLE_RATE = 2_000_000          # 2 Millionen Messpunkte pro Sekunde -> 0,5 µs pro Messpunkt


def load_magnitude(path):
    raw = np.fromfile(path, dtype=np.uint8)
    if raw.size < 2000:
        sys.exit("Datei ist leer oder viel zu kurz - Aufnahme prüfen.")
    raw = raw[: raw.size // 2 * 2]                     # gerade Anzahl Bytes
    i = raw[0::2].astype(np.float32) - 127.5           # I-Anteil, um 0 zentriert
    q = raw[1::2].astype(np.float32) - 127.5           # Q-Anteil
    return np.sqrt(i * i + q * q)                      # Betrag = Signalstärke


def main():
    if len(sys.argv) < 2:
        sys.exit("Aufruf: python3 step1_capture_view.py capture.bin")
    mag = load_magnitude(sys.argv[1])
    n = mag.size
    seconds = n / SAMPLE_RATE

    noise = float(np.median(mag))                      # typischer Pegel = Rauschen
    peak = float(mag.max())
    threshold = noise * 3                              # grobe Schwelle für "da ist ein Signal"
    above = int(np.count_nonzero(mag > threshold))

    print(f"Messpunkte:       {n}  ({seconds:.2f} s)")
    print(f"Rauschpegel:      {noise:.1f}   (Median)")
    print(f"Maximum:          {peak:.1f}")
    print(f"Schwelle (3x):    {threshold:.1f}")
    print(f"Punkte darüber:   {above}  ({100.0 * above / n:.3f} %)")
    if peak >= 180:
        print("Hinweis: Maximum sehr hoch -> Verstärkung (-g) evtl. zu groß (Übersteuerung).")
    if peak < noise * 4:
        print("Hinweis: keine deutlichen Impulse -> Antenne/Filter prüfen oder länger aufnehmen.")

    # Bild 1: ganze Aufnahme, pro 1000 Messpunkte der höchste Wert
    block = 1000
    blocks = n // block
    coarse = mag[: blocks * block].reshape(blocks, block).max(axis=1)
    t_coarse = np.arange(blocks) * block / SAMPLE_RATE

    # Bild 2: Ausschnitt um den stärksten Impuls (je 400 Messpunkte = 200 µs davor/danach)
    centre = int(np.argmax(mag))
    a = max(0, centre - 400)
    b = min(n, centre + 400)
    t_zoom = (np.arange(a, b) - centre) / SAMPLE_RATE * 1e6   # in µs relativ zum Maximum

    fig, ax = plt.subplots(2, 1, figsize=(11, 7))
    ax[0].plot(t_coarse, coarse, linewidth=0.7)
    ax[0].axhline(threshold, color="r", linestyle="--", linewidth=0.8, label="Schwelle (3x Rauschen)")
    ax[0].set_title("Ganze Aufnahme (höchster Wert je 500 µs)")
    ax[0].set_xlabel("Zeit [s]")
    ax[0].set_ylabel("Signalstärke")
    ax[0].legend()

    ax[1].plot(t_zoom, mag[a:b], marker=".", markersize=3, linewidth=0.7)
    ax[1].axhline(threshold, color="r", linestyle="--", linewidth=0.8)
    ax[1].set_title("Ausschnitt um den stärksten Impuls (jeder Punkt = 0,5 µs)")
    ax[1].set_xlabel("Zeit relativ zum Maximum [µs]")
    ax[1].set_ylabel("Signalstärke")

    fig.tight_layout()
    fig.savefig("step1.png", dpi=110)
    print("Bild gespeichert: step1.png")


if __name__ == "__main__":
    main()
