// FlightScanr: ESP32-S3 mit 7"-Display und Touch.
//
// Das Netzwerk läuft in einem eigenen Task (network_task.cpp).
// Diese Schleife kümmert sich nur um Touch und Anzeige und wartet nie auf das Netz.

#include <Arduino.h>
#include "config.h"
#include "network_task.h"
#include "lcd7.h"
#include "touch.h"
#include "gui.h"
#include "watchdog.h"
#include "splash.h" 

static Lcd7             lcd;
static AircraftSnapshot snap;          // lokale Kopie der aktuellen Daten
static uint32_t         seenVersion = 0;

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("\nFlightScanr 7\" gestartet");
  Serial.printf("Datenquelle: %s\n",
                USE_SIMULATION  ? "Simulation (Testflugzeuge)" :
                USE_SAMPLE_DATA ? "feste Beispieldaten" :
                USE_ETHERNET    ? "Raspberry Pi per Ethernet (W5500)" : "Raspberry Pi per WLAN");

  lcd.begin();
  lcd.fillRect(0, 0, LCD_W, LCD_H, 0x0000);
  lcd.begin();
  lcd.fillRect(0, 0, LCD_W, LCD_H, 0x0000);
  splashPlay(lcd);          // NEU: Startanimation (ca. 3 s)
  touchBegin(lcd);
  guiBegin(lcd);
  networkTaskStart();     // WLAN verbinden und Daten holen, läuft im Hintergrund
  watchdogBegin(WDT_TIMEOUT_S);
  watchdogAddThisTask();
}

void loop() {
  watchdogFeed();

  static uint32_t frames = 0, lastPrint = 0, lastTap = 0;
  static uint8_t  touchStreak = 0;
  static bool     wasTouched = false;

  // Touch: Ein Antippen zählt, wenn zwei Messungen hintereinander eine Berührung zeigen
  int16_t tx, ty;
  if (touchGet(tx, ty)) {
    if (touchStreak < 255) touchStreak++;
    if (touchStreak == 2 && !wasTouched && millis() - lastTap > 250) {
      Serial.printf("Touch: X=%d  Y=%d\n", tx, ty);
      guiTap(tx, ty);
      lastTap = millis();
      wasTouched = true;
    }
  } else {
    touchStreak = 0;
    wasTouched = false;
  }

  if (networkGetSnapshot(snap, seenVersion)) {
    guiNewData(snap);
  }

  guiRender();

  frames++;
  if (millis() - lastPrint >= 5000) {
    Serial.printf("Bilder/s: %lu | Flugzeuge: %d | Fehler: %s\n",
                  (unsigned long)(frames / 5), snap.count, snap.error ? snap.error : "keiner");
    frames = 0;
    lastPrint = millis();
  }
}
