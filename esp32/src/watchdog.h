#pragma once
#include <stdint.h>

// Hardware-Watchdog: startet den ESP32 neu, wenn ein überwachter Task
// länger als "timeoutS" Sekunden nicht mehr watchdogFeed() aufruft.

void watchdogBegin(uint32_t timeoutS);   // einmal in setup()
void watchdogAddThisTask();              // den aufrufenden Task überwachen
void watchdogFeed();                     // "ich lebe noch" - regelmäßig im überwachten Task
void watchdogSuspend();                  // Überwachung des aufrufenden Tasks pausieren (z. B. Kalibrierung)
void watchdogResume();                   // und wieder aktivieren
