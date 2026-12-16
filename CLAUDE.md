# FlightScnr (HTL-Diplomarbeit)

Komplett lokales 1090-MHz-ADS-B-Flugradar.

- `raspberry/`: Python auf Raspberry Pi 4. readsb läuft als systemd-Dienst, `src/api_server.py` liefert auf Port 8080 unter `/api/radar` ein JSON: `active_count` und `data[]` mit `hex, call, alt, spd, hdg, lat, lon, age, type` (`spd`/`hdg` fehlen, wenn unbekannt).
- `esp32/`: PlatformIO (Arduino, C++) für ESP32-S3 N16R8, 7"-Display 800x480 (SSD1963, 16-Bit-Parallelbus), Touch, W5500-Ethernet per SPI. Radar-GUI, Netzwerk-Task, Tracker, Watchdog.

## Regeln

1. `esp32/src/secrets.h` niemals öffnen, ändern oder committen (steht in `.gitignore`).
2. Das JSON-Format von `/api/radar` darf sich nicht ändern.
3. Keine laufende Funktion entfernen, ohne vorher zu fragen.
4. Nie direkt auf `main` arbeiten. Änderungen auf Branch `optimierung`, danach Pull Request.
5. ESP32-Code muss nach jeder Änderung mit `pio run` kompilieren. Python mit `python -m py_compile` prüfen. Nicht Testbares (Hardware) als "ungetestet" kennzeichnen.
6. Sparsam arbeiten: nur nötige Dateien lesen, kurze Antworten.

## Arbeitsweise

- Nutzer ist Programmier-Anfänger: immer auf Deutsch, einfach erklären.
- Jede Änderung einzeln committen, mit kurzer Erklärung (was und warum).

## Hardware-Hinweise

- ESP32-S3 **N16R8** mit **Octal-PSRAM**: **GPIO35, 36, 37 sind tabu** (vom PSRAM belegt). PSRAM-Einstellungen in `platformio.ini` nicht ändern.
- Eine neue Platine kommt: `ETH_CS` -> GPIO3, Backlight -> GPIO46, Touch GT911 per I2C (SDA GPIO10, SCL GPIO48). Danach hängt nur noch der W5500 am SPI-Bus (kein SPI-Konflikt mit dem Touch mehr).
- Der aktuelle Stand (ETH_CS = GPIO36) ist die alte Platine.
