#pragma once
#include <stdint.h>
#include <stddef.h>

// ---------- Zentrale Konfiguration FlightScanr (ESP32) ----------
constexpr float HOME_LAT = 47.82179f;   // Platzhalter: Antennenstandort anpassen
constexpr float HOME_LON = 13.04613f;   // Platzhalter: Antennenstandort anpassen
constexpr float RANGE_KM = 100.0f;  // Größtes Gebiet (Simulation fliegt in diesem Bereich)

constexpr int    MAX_AC         = 20;     // Max. Flugzeuge im RAM
constexpr size_t JSON_BUF_SIZE  = 8192;   // Puffer für die JSON-Antwort (normaler RAM, nicht PSRAM)

// ---------- Datenquelle ----------
// Reihenfolge: Simulation > Beispieldaten > echte Daten vom Pi
constexpr bool  USE_SIMULATION = false;    // true = fünf bewegte Testflugzeuge
constexpr float SIM_SPEEDUP    = 10.0f;   // Zeitraffer der Simulation
constexpr bool  USE_SAMPLE_DATA = false;  // true = feste Beispieldaten
#define PI_HOST "10.42.0.1"               // IP des Raspberry Pi (Hotspot)
constexpr int PI_PORT = 8080;
#define PI_PATH "/api/radar"

// ---------- Aktualisierung und Animation ----------
constexpr uint32_t REFRESH_MS = 1000;     // Daten holen (Pi/Simulation)
constexpr uint32_t FRAME_MS   = 50;       // Radar neu zeichnen (50 ms = 20 Bilder/s)
constexpr float MAX_EXTRAPOLATION_S = 5.0f; // so lange werden Positionen ohne neue Daten fortgeschrieben
constexpr float STALE_DATA_S = 3.0f;      // ab so vielen Sekunden ohne Daten blinkt die Statusanzeige
constexpr float TIME_SCALE = USE_SIMULATION ? SIM_SPEEDUP : 1.0f;  // Simulation läuft im Zeitraffer

// ---------- Watchdog ----------
constexpr uint32_t WDT_TIMEOUT_S = 20;    // so lange darf ein Task "stumm" sein, danach Neustart

// ---------- Ethernet (W5500) ----------
constexpr bool USE_ETHERNET = true;     // true = W5500, false = WLAN
constexpr int  ETH_CS_PIN   = 36;       // CS-Pin des W5500 (anpassen, falls du einen anderen nimmst)
constexpr int  ETH_RST_PIN  = -1;       // -1 = RST nicht angeschlossen
constexpr int  ETH_SCK = 12, ETH_MISO = 13, ETH_MOSI = 11;
// 1 = Schulnetz (Adresse per DHCP), 0 = Direktverbindung zum Pi (feste Adresse)
#define ETH_USE_DHCP 1

#if ETH_USE_DHCP
  #define ETH_PI_IP 172,16,17,5       // Pi im Schulnetz (eth0)
#else
  #define ETH_PI_IP 192,168,50,1      // Pi direkt am ESP32
#endif