#pragma once
#include <Arduino.h>

// Automatisch erzeugt von make_logo.py - nicht von Hand aendern.
// 1 Byte pro Pixel: Bit 7-6 = Teil (1 Boegen, 2 Leitwerk, 3 Schrift), Bit 5-0 = Deckkraft.
constexpr int LOGO_W = 412;
constexpr int LOGO_H = 360;
constexpr int LOGO_ARC_SX = 34;
constexpr int LOGO_ARC_SY = 270;
constexpr int LOGO_TEXT_X0 = 59;
constexpr int LOGO_TEXT_X1 = 361;
extern const uint8_t LOGO_DATA[LOGO_W * LOGO_H];
