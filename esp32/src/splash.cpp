// Startanimation: Bögen fliegen von links unten zu ihren Zielpunkten, danach wird das
// Leitwerk (S/F) diagonal eingeblendet und zuletzt der Schriftzug von links nach rechts.
//
// Das Logo liegt als Alpha-Maske im Flash (logo_data.cpp, erzeugt von make_logo.py).
// Es gibt keinen Bildspeicher: Das Bild wird wie die normale Oberflaeche in Streifen
// gezeichnet (Lcd7::render). Pro Streifen werden nur die Logo-Zeilen bearbeitet, die ihn beruehren.

#include "splash.h"
#include <math.h>
#include "logo_data.h"

// ---------- Einstellungen (hier kann man alles anpassen) ----------
// Zeitplan in Millisekunden seit Start der Animation
constexpr uint32_t T_ARC0 = 250,  T_ARC1 = 1250;    // Bögen
constexpr uint32_t T_FIN0 = 800,  T_FIN1 = 1800;    // Leitwerk
constexpr uint32_t T_TXT0 = 1500, T_TXT1 = 2300;    // Schriftzug
constexpr uint32_t SPLASH_TOTAL_MS = 2900;          // Gesamtdauer inkl. kurzer Pause am Ende

// Farben (R, G, B jeweils 0..255)
struct Rgb { uint8_t r, g, b; };
constexpr Rgb COL_ARC = {90, 210, 255};             // Bögen (hellblau)
constexpr Rgb COL_FIN = {255, 255, 255};            // Leitwerk
constexpr Rgb COL_TXT = {255, 255, 255};            // Schriftzug

// Feinabstimmung
constexpr float ARC_ANG_START = 135.0f;             // Grad: Strahl startet steil oben links ...
constexpr float ARC_ANG_END   = 38.0f;              // ... und endet an den Zielpunkten (ca. 47 Grad)
constexpr float ARC_SOFT      = 6.0f;               // weiche Vorderkante in Grad
constexpr float FIN_BAND      = 0.25f;              // weiche Kante der Leitwerk-Blende
constexpr float TXT_BAND      = 0.15f;              // weiche Kante der Schrift-Blende
constexpr int   ARC_START_R   = 12;                 // Radius (Pixel) des Startpunktes, immer sichtbar
// -------------------------------------------------------------------

constexpr int LOGO_X = (LCD_W - LOGO_W) / 2;
constexpr int LOGO_Y = (LCD_H - LOGO_H) / 2;

// Fortschritt fuer das Bild, das gerade gezeichnet wird (die Szene-Funktion hat keine Parameter)
static float s_arcAng = ARC_ANG_START;
static float s_finP   = 0.0f;
static float s_txtP   = 0.0f;

static float ease(float t) {                         // sanfter Anfang und Ende
  if (t <= 0.0f) return 0.0f;
  if (t >= 1.0f) return 1.0f;
  return t * t * (3.0f - 2.0f * t);
}

static float progress(uint32_t t, uint32_t a, uint32_t b) {
  if (t <= a) return 0.0f;
  if (t >= b) return 1.0f;
  return ease((float)(t - a) / (float)(b - a));
}

static inline uint16_t shade(const Rgb& c, int k) {  // k = Helligkeit 0..255
  return rgb565((c.r * k) / 255, (c.g * k) / 255, (c.b * k) / 255);
}

static void splashScene(Stripe& g) {
  for (int y = 0; y < LOGO_H; y++) {
    if (!g.overlaps(LOGO_Y + y, 1)) continue;        // Zeile liegt nicht im aktuellen Streifen
    const uint8_t* row = LOGO_DATA + y * LOGO_W;
    for (int x = 0; x < LOGO_W; x++) {
      const uint8_t v = row[x];
      if (v == 0) continue;                          // transparent
      const int layer = v >> 6;
      const int a6    = v & 63;
      float b;                                       // Sichtbarkeit 0..1 (Blende)
      const Rgb* col;
      if (layer == 1) {                              // Bögen: Strahl dreht sich um den Startpunkt
        const float dx = (float)(x - LOGO_ARC_SX);
        const float dy = (float)(LOGO_ARC_SY - y);
        if (dx * dx + dy * dy < (float)(ARC_START_R * ARC_START_R)) b = 1.0f;
        else b = (atan2f(dy, dx) * 57.29578f - s_arcAng) / ARC_SOFT;
        col = &COL_ARC;
      } else if (layer == 2) {                       // Leitwerk: Blende von links unten nach rechts oben
        const float w = ((float)x / LOGO_W + 1.0f - (float)y / LOGO_H) * 0.5f;
        b = (s_finP - w) / FIN_BAND;
        col = &COL_FIN;
      } else {                                       // Schrift: Blende von links nach rechts
        const float w = (float)(x - LOGO_TEXT_X0) / (float)(LOGO_TEXT_X1 - LOGO_TEXT_X0);
        b = (s_txtP - w) / TXT_BAND;
        col = &COL_TXT;
      }
      if (b <= 0.0f) continue;
      if (b > 1.0f) b = 1.0f;
      const int alpha8 = (a6 << 2) | (a6 >> 4);      // 0..63 -> 0..255
      g.drawPixel(LOGO_X + x, LOGO_Y + y, shade(*col, (int)(alpha8 * b)));
    }
  }
}

void splashDrawFrame(Lcd7& lcd, uint32_t t_ms) {
  s_arcAng = ARC_ANG_START - progress(t_ms, T_ARC0, T_ARC1) * (ARC_ANG_START - ARC_ANG_END);
  s_finP   = progress(t_ms, T_FIN0, T_FIN1) * (1.05f + FIN_BAND);
  s_txtP   = progress(t_ms, T_TXT0, T_TXT1) * (1.05f + TXT_BAND);
  lcd.render(LOGO_X, LOGO_Y, LOGO_W, LOGO_H, 0x0000, splashScene);
}

void splashPlay(Lcd7& lcd) {
  lcd.fillRect(0, 0, LCD_W, LCD_H, 0x0000);
  const uint32_t t0 = millis();
  uint32_t t = 0;
  while (t < T_TXT1) {                               // Animation
    t = millis() - t0;
    splashDrawFrame(lcd, t);
  }
  splashDrawFrame(lcd, T_TXT1);                      // fertiges Logo
  const uint32_t used = millis() - t0;
  if (used < SPLASH_TOTAL_MS) delay(SPLASH_TOTAL_MS - used);   // kurze Pause
  lcd.fillRect(0, 0, LCD_W, LCD_H, 0x0000);
}
