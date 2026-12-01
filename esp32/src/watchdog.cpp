#include "watchdog.h"
#include <Arduino.h>
#include <esp_task_wdt.h>

void watchdogBegin(uint32_t timeoutS) {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  // Arduino-ESP32 3.x (IDF 5): Konfiguration per Struktur
  esp_task_wdt_config_t cfg = {};
  cfg.timeout_ms     = timeoutS * 1000;
  cfg.idle_core_mask = 0;        // nur unsere eigenen Tasks überwachen
  cfg.trigger_panic  = true;     // bei Timeout: Neustart
  if (esp_task_wdt_reconfigure(&cfg) != ESP_OK) {
    esp_task_wdt_init(&cfg);
  }
#else
  // Arduino-ESP32 2.x (IDF 4)
  esp_task_wdt_init(timeoutS, true);
#endif
}

void watchdogAddThisTask() { esp_task_wdt_add(NULL); }
void watchdogFeed()        { esp_task_wdt_reset(); }
void watchdogSuspend()     { esp_task_wdt_delete(NULL); }
void watchdogResume()      { esp_task_wdt_add(NULL); esp_task_wdt_reset(); }
