#pragma once
#include <Arduino.h>
#include "lcd7.h"

// Startanimation mit dem FlightScnr-Logo.
//
// splashPlay() blockiert etwa SPLASH_TOTAL_MS (siehe splash.cpp) und laesst danach
// einen schwarzen Bildschirm zurueck. Aufruf in setup(), direkt nach lcd.begin().
void splashPlay(Lcd7& lcd);

// Zeichnet ein einzelnes Bild der Animation zum Zeitpunkt t_ms (fuer Tests/Vorschau).
void splashDrawFrame(Lcd7& lcd, uint32_t t_ms);
