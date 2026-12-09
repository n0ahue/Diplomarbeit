#include <Arduino.h>
#include <math.h>
#include <Fonts/FreeSans9pt7b.h>
#include <Fonts/FreeSansBold12pt7b.h>
#include <Fonts/FreeSansBold18pt7b.h>
#include "gui.h"
#include "config.h"
#include "geo.h"
#include "airlines.h"
#include "touch.h"
#include <Preferences.h>
#include "tracker.h"
#include "watchdog.h"
#include "units.h"

// ---------- Farben (hoher Kontrast) ----------
constexpr uint16_t COL_BG        = rgb565(0, 0, 0);
constexpr uint16_t COL_RADAR_BG  = rgb565(0, 0, 40);
constexpr uint16_t COL_RING      = rgb565(0, 150, 220);
constexpr uint16_t COL_RING2     = rgb565(0, 0, 110);
constexpr uint16_t COL_TEXT      = rgb565(255, 255, 255);
constexpr uint16_t COL_DIM       = rgb565(0, 140, 210);
constexpr uint16_t COL_PANEL     = rgb565(0, 0, 40);
constexpr uint16_t COL_ROW       = rgb565(0, 0, 100);
constexpr uint16_t COL_ROW_SEL   = rgb565(0, 0, 165);
constexpr uint16_t COL_SEL       = rgb565(255, 255, 255);
constexpr uint16_t COL_BTN       = rgb565(0, 0, 100);
constexpr uint16_t COL_ACCENT    = rgb565(0, 220, 255);
constexpr uint16_t COL_OK        = rgb565(0, 255, 0);
constexpr uint16_t COL_WARN      = rgb565(0, 255, 255);   // Display hat kein Rot: Warnung = Cyan
constexpr uint16_t COL_ERR       = rgb565(255, 255, 255); // Display hat kein Rot: Fehler = Weiss

// 5 Höhenstufen
constexpr uint16_t COL_ALT_LOW   = rgb565(255, 255, 255);  // < 5.000 ft
constexpr uint16_t COL_ALT_MID1  = rgb565(0, 255, 110);    // 5.000..14.999 ft
constexpr uint16_t COL_ALT_MID2  = rgb565(0, 255, 0);      // 15.000..24.999 ft
constexpr uint16_t COL_ALT_HIGH  = rgb565(0, 220, 255);    // 25.000..34.999 ft
constexpr uint16_t COL_ALT_CRZ   = rgb565(0, 110, 255);    // >= 35.000 ft

// ---------- Layout ----------
constexpr int RADAR_W = 480;
constexpr int RADAR_CX = 240, RADAR_CY = 240, RADAR_R = 225;
constexpr int PANEL_X = 480, PANEL_W = 320;
constexpr int SET_BTN_X = PANEL_X + 168, SET_BTN_Y = 8, SET_BTN_W = 96, SET_BTN_H = 32;   // Button "Einstell."
constexpr int BTN_Y = 50, BTN_H = 40, BTN_W = 72, BTN_STEP = 78;
constexpr int ROW_Y = 124, ROW_H = 46, ROW_STEP = 50, ROW_COUNT = 5;
constexpr int CARD_Y = 380;

// Einstellungsseite (ganzer Bildschirm)
constexpr int BACK_X = 640, BACK_Y = 12, BACK_W = 148, BACK_H = 46;                  // "Zurueck"
constexpr int UNIT_X = 24, UNIT_Y = 118, UNIT_W = 240, UNIT_H = 96, UNIT_GAP = 16;   // 3 Einheiten-Tasten
constexpr int PREVIEW_Y = 250;                                                      // Vorschau-Zeile
constexpr int CALB_X = 24, CALB_Y = 310, CALB_W = 300, CALB_H = 64;                  // "Touch kalibrieren"

// Detailseite (ganzer Bildschirm): 4 Zeilen x 2 Spalten mit Werten, rechts ein Kompass
constexpr int DET_COL_X[2] = {24, 270};
constexpr int DET_ROW_Y0 = 150, DET_ROW_STEP = 84;
constexpr int COMPASS_CX = 655, COMPASS_CY = 305, COMPASS_R = 118;
constexpr int DET_PILL_W = 92, DET_PILL_H = 26;                                       // "Details >" in der Karte
constexpr uint32_t DETAIL_REFRESH_MS = 250;                                          // Detailseite 4x pro Sekunde

// Welche der vier Radius-Tasten gewählt ist (die Werte hängen von der Einheit ab, siehe units.cpp)
static int rangeIdx = 2;

// Welche Seite gerade angezeigt wird
enum Page { PAGE_MAIN, PAGE_SETTINGS, PAGE_DETAIL };
static Page page = PAGE_MAIN;
static bool settingsDirty = true;
static bool detailDirty = true;
static uint32_t lastDetail = 0;

// ---------- Zustand ----------
static Lcd7*            lcd = nullptr;
static AircraftSnapshot snap;                 // letzte Daten vom Netzwerk-Task (für Status)
static TrackView        view[MAX_AC];         // geglättete Anzeigezustände vom Tracker
static int              viewCount = 0;
static float            vx[MAX_AC], vy[MAX_AC], vd[MAX_AC];   // aktuelle Position (km Ost/Nord) und Entfernung
static int              order[MAX_AC];        // Flugzeuge nach Entfernung sortiert
static int              selIdx = -1;          // Index in view, -1 = keines
static char             selHex[7] = "";       // merkt sich das Flugzeug über Datenupdates hinweg
static float            ageSec = 0;           // Alter der Daten in Sekunden
static bool             panelDirty = true;
static uint32_t         lastPanel = 0;

static float rangeKm() { return unitsRangeKm(rangeIdx); }

static uint16_t altColor(int altFt) {
  if (altFt < 5000)  return COL_ALT_LOW;
  if (altFt < 15000) return COL_ALT_MID1;
  if (altFt < 25000) return COL_ALT_MID2;
  if (altFt < 35000) return COL_ALT_HIGH;
  return COL_ALT_CRZ;
}

static const char* labelOf(const TrackView& a) {
  return strcmp(a.call, "N/A") == 0 ? a.hex : a.call;
}

// ---------- Berechnung ----------
static void updateView() {
  ageSec = (millis() - snap.lastDataMs) / 1000.0f;

  // Der Tracker liefert ruckelfreie Positionen (Fortschreibung + weiche Korrektur)
  viewCount = trackerGet(view, MAX_AC, millis(), TIME_SCALE);
  for (int i = 0; i < viewCount; i++) {
    vx[i] = view[i].x;
    vy[i] = view[i].y;
    vd[i] = view[i].dist;
    order[i] = i;
  }
  for (int i = 1; i < viewCount; i++) {                // nach Entfernung sortieren
    int k = order[i], j = i - 1;
    while (j >= 0 && vd[order[j]] > vd[k]) { order[j + 1] = order[j]; j--; }
    order[j + 1] = k;
  }

  // Ausgewähltes Flugzeug über den Hex-Code wiederfinden
  selIdx = -1;
  if (selHex[0]) {
    for (int i = 0; i < viewCount; i++) {
      if (strcmp(view[i].hex, selHex) == 0) { selIdx = i; break; }
    }
    if (selIdx < 0) { selHex[0] = 0; panelDirty = true; }   // Flugzeug nicht mehr da
  }
}

static void planePos(int i, int& px, int& py) {
  px = RADAR_CX + (int)lroundf(vx[i] * RADAR_R / rangeKm());
  py = RADAR_CY - (int)lroundf(vy[i] * RADAR_R / rangeKm());
}

// ---------- Zeichnen: Radar ----------
static void rotPoint(float lx, float ly, float c, float s, int cx, int cy, int16_t& ox, int16_t& oy) {
  ox = cx + (int16_t)lroundf(lx * c - ly * s);
  oy = cy + (int16_t)lroundf(lx * s + ly * c);
}

// k = Vergrößerung (1 = Radarsymbol)
static void drawPlane(Stripe& g, int cx, int cy, float hdgDeg, uint16_t col, float k = 1.0f) {
  const float h = hdgDeg * DEG_TO_RAD;
  const float c = cosf(h), s = sinf(h);

  // Kursvektor: Linie in Flugrichtung
  int16_t vxp, vyp;
  rotPoint(0, -34 * k, c, s, cx, cy, vxp, vyp);
  g.drawLine(cx, cy, vxp, vyp, col);

  // Umriss aus Dreiecken, die Nase zeigt bei Kurs 0 nach oben
  static const float T[][6] = {
    {0, -13,   3, 7,  -3, 7},   // Rumpf
    {0,  -3,  13, 5,   0, 2},   // Flügel rechts
    {0,  -3, -13, 5,   0, 2},   // Flügel links
    {0,   4,   6, 9,   0, 7},   // Leitwerk rechts
    {0,   4,  -6, 9,   0, 7},   // Leitwerk links
  };
  for (const auto& t : T) {
    int16_t x0, y0, x1, y1, x2, y2;
    rotPoint(t[0] * k, t[1] * k, c, s, cx, cy, x0, y0);
    rotPoint(t[2] * k, t[3] * k, c, s, cx, cy, x1, y1);
    rotPoint(t[4] * k, t[5] * k, c, s, cx, cy, x2, y2);
    g.fillTriangle(x0, y0, x1, y1, x2, y2, col);
  }
}

static void radarScene(Stripe& g) {
  g.fillCircle(RADAR_CX, RADAR_CY, RADAR_R, COL_RADAR_BG);

  // Ringe und Achsen
  for (int i = 1; i <= 4; i++) {
    g.drawCircle(RADAR_CX, RADAR_CY, RADAR_R * i / 4, i == 4 ? COL_RING : COL_RING2);
  }
  g.drawFastHLine(RADAR_CX - RADAR_R, RADAR_CY, 2 * RADAR_R, COL_RING2);
  g.drawFastVLine(RADAR_CX, RADAR_CY - RADAR_R, 2 * RADAR_R, COL_RING2);

  // Beschriftung der inneren Ringe (in der gewählten Einheit)
  g.setFont(&FreeSans9pt7b);
  g.setTextColor(COL_DIM);
  for (int i = 1; i <= 3; i++) {
    const int y = RADAR_CY - RADAR_R * i / 4;
    if (!g.overlaps(y - 18, 22)) continue;
    g.setCursor(RADAR_CX + 5, y - 3);
    g.printf("%d", unitsRangeValue(rangeIdx) * i / 4);
  }

  // Himmelsrichtungen
  g.setFont(&FreeSansBold12pt7b);
  g.setTextColor(COL_ACCENT);
  if (g.overlaps(RADAR_CY - RADAR_R + 4, 24)) {
    g.setCursor(RADAR_CX - 8, RADAR_CY - RADAR_R + 24);
    g.print("N");
  }
  g.setFont(&FreeSans9pt7b);
  g.setTextColor(COL_DIM);
  if (g.overlaps(RADAR_CY + RADAR_R - 22, 20)) {
    g.setCursor(RADAR_CX - 6, RADAR_CY + RADAR_R - 8);
    g.print("S");
  }
  if (g.overlaps(RADAR_CY - 8, 18)) {
    g.setCursor(RADAR_CX + RADAR_R - 18, RADAR_CY + 5);
    g.print("O");
    g.setCursor(RADAR_CX - RADAR_R + 6, RADAR_CY + 5);
    g.print("W");
  }

  // Standort
  g.fillCircle(RADAR_CX, RADAR_CY, 4, COL_TEXT);
  g.drawCircle(RADAR_CX, RADAR_CY, 7, COL_ACCENT);

  // Flugzeuge
  g.setFont(&FreeSans9pt7b);
  for (int i = 0; i < viewCount; i++) {
    const TrackView& a = view[i];
    int px, py;
    planePos(i, px, py);
    const int dx = px - RADAR_CX, dy = py - RADAR_CY;
    if (dx * dx + dy * dy > RADAR_R * RADAR_R) continue;     // außerhalb des Radars
    if (!g.overlaps(py - 40, 80)) continue;                  // berührt diesen Streifen nicht

    // Ohne frische Position (länger als TRACK_STALE_S) wird das Flugzeug gedimmt gezeichnet
    const uint16_t col = (a.ageS > TRACK_STALE_S) ? COL_DIM : altColor(a.alt);
    drawPlane(g, px, py, a.hdg, col);

    g.setTextColor(i == selIdx ? COL_SEL : col);
    g.setCursor(px + 16, py + 5);
    g.print(labelOf(a));

    if (i == selIdx) {
      g.drawCircle(px, py, 20, COL_SEL);
      g.drawCircle(px, py, 21, COL_SEL);
    }
  }
}

// ---------- Zeichnen: Bedienleiste ----------
static void printRight(Stripe& g, int xRight, int y, const char* s) {
  int16_t bx, by; uint16_t bw, bh;
  g.getTextBounds(s, 0, 0, &bx, &by, &bw, &bh);
  g.setCursor(xRight - bw - bx, y);
  g.print(s);
}

static void printCentered(Stripe& g, int cx, int y, const char* s) {
  int16_t bx, by; uint16_t bw, bh;
  g.getTextBounds(s, 0, 0, &bx, &by, &bw, &bh);
  g.setCursor(cx - (int)bw / 2 - bx, y);
  g.print(s);
}

static void panelScene(Stripe& g) {
  g.fillRect(PANEL_X, 0, PANEL_W, LCD_H, COL_PANEL);
  g.drawFastVLine(PANEL_X, 0, LCD_H, COL_RING);

  // Titel
  g.setFont(&FreeSansBold12pt7b);
  g.setTextColor(COL_TEXT);
  g.setCursor(PANEL_X + 12, 32);
  g.print("Flugradar");

  // Einstellungs-Button (führt zur Seite mit Einheiten und Touch-Kalibrierung)
  g.fillRoundRect(SET_BTN_X, SET_BTN_Y, SET_BTN_W, SET_BTN_H, 6, COL_BTN);
  g.drawRoundRect(SET_BTN_X, SET_BTN_Y, SET_BTN_W, SET_BTN_H, 6, COL_RING);
  g.setFont(&FreeSans9pt7b);
  g.setTextColor(COL_TEXT);
  printCentered(g, SET_BTN_X + SET_BTN_W / 2, SET_BTN_Y + SET_BTN_H / 2 + 5, "Einstell.");

  // Status: Punkt oben rechts, kurzer Text neben der Listenüberschrift
  // (grün = in Ordnung, orange = Daten veraltet, rot = keine Verbindung)
  uint16_t dot = COL_OK;
  const char* status = nullptr;
  if (snap.error) {
    dot = COL_ERR;
    status = (strncmp(snap.error, "Verbinde", 8) == 0) ? "Warte..." : "Offline";
  } else if (ageSec > STALE_DATA_S) {
    dot = COL_WARN;
    status = "veraltet";
  }
  g.fillCircle(PANEL_X + PANEL_W - 20, 22, 7, dot);

  // Radius-Tasten
  g.setFont(&FreeSans9pt7b);
  for (int i = 0; i < 4; i++) {
    const int x = PANEL_X + 8 + i * BTN_STEP;
    const bool active = (i == rangeIdx);
    g.fillRoundRect(x, BTN_Y, BTN_W, BTN_H, 8, active ? COL_ACCENT : COL_BTN);
    if (!active) g.drawRoundRect(x, BTN_Y, BTN_W, BTN_H, 8, COL_RING);
    char buf[12];
    snprintf(buf, sizeof(buf), "%d %s", unitsRangeValue(i), unitsDistUnit());
    g.setTextColor(active ? COL_BG : COL_TEXT);
    printCentered(g, x + BTN_W / 2, BTN_Y + BTN_H / 2 + 6, buf);
  }

  // Listenüberschrift mit Status
  g.setTextColor(COL_DIM);
  g.setCursor(PANEL_X + 12, ROW_Y - 8);
  g.printf("Naechste Flugzeuge (%d)", viewCount);
  if (status) {
    g.setTextColor(dot);
    printRight(g, PANEL_X + PANEL_W - 12, ROW_Y - 8, status);
  }

  // Liste, nach Entfernung sortiert
  if (viewCount == 0) {
    g.setTextColor(COL_DIM);
    g.setCursor(PANEL_X + 18, ROW_Y + 40);
    g.print("Keine Flugzeuge in Reichweite");
  }
  for (int r = 0; r < viewCount && r < ROW_COUNT; r++) {
    const int i = order[r];
    const TrackView& a = view[i];
    const int y = ROW_Y + r * ROW_STEP;
    if (!g.overlaps(y, ROW_H)) continue;
    const bool sel = (i == selIdx);
    const uint16_t aCol = altColor(a.alt);

    g.fillRoundRect(PANEL_X + 8, y, PANEL_W - 16, ROW_H, 6, sel ? COL_SEL : COL_ROW);
    if (sel) g.fillRoundRect(PANEL_X + 10, y + 2, PANEL_W - 20, ROW_H - 4, 5, COL_ROW_SEL);
    g.fillRoundRect(PANEL_X + 12, y + 6, 5, ROW_H - 12, 2, aCol);   // Höhenfarbe

    g.setFont(&FreeSansBold12pt7b);
    g.setTextColor(aCol);
    g.setCursor(PANEL_X + 24, y + 22);
    g.print(labelOf(a));

    g.setFont(&FreeSans9pt7b);
    g.setTextColor(COL_TEXT);
    g.setCursor(PANEL_X + 24, y + 39);
    const char* airline = airlineName(a.call);
    if (airline) g.print(airline); else g.printf("Hex %s", a.hex);

    char flText[16], dText[16];
    fmtAltShort(flText, sizeof(flText), a.alt);      // "FL350" oder "10670 m" oder "35000 ft"
    fmtDistance(dText, sizeof(dText), vd[i]);        // "74 km" / "40 NM" / "46 mi"
    g.setTextColor(COL_TEXT);
    printRight(g, PANEL_X + PANEL_W - 16, y + 22, flText);
    g.setTextColor(COL_DIM);
    printRight(g, PANEL_X + PANEL_W - 16, y + 41, dText);
  }

  // Detailkarte des ausgewählten Flugzeugs
  if (!g.overlaps(CARD_Y, 92)) return;
  g.fillRoundRect(PANEL_X + 8, CARD_Y, PANEL_W - 16, 92, 8, COL_ROW);
  if (selIdx >= 0) {
    const TrackView& a = view[selIdx];
    const uint16_t aCol = altColor(a.alt);
    g.drawRoundRect(PANEL_X + 8, CARD_Y, PANEL_W - 16, 92, 8, COL_SEL);
    g.fillRoundRect(PANEL_X + 12, CARD_Y + 8, 5, 76, 2, aCol);

    g.setFont(&FreeSansBold12pt7b);
    g.setTextColor(COL_SEL);
    g.setCursor(PANEL_X + 24, CARD_Y + 26);
    g.print(labelOf(a));

    // Knopf "Details >": die ganze Karte ist antippbar, der Knopf zeigt nur, dass es mehr gibt
    const int pillX = PANEL_X + PANEL_W - 16 - DET_PILL_W - 4;
    g.fillRoundRect(pillX, CARD_Y + 8, DET_PILL_W, DET_PILL_H, 6, COL_ACCENT);
    g.setFont(&FreeSans9pt7b);
    g.setTextColor(COL_BG);
    printCentered(g, pillX + DET_PILL_W / 2, CARD_Y + 8 + DET_PILL_H / 2 + 5, "Details >");

    char altT[16], spdT[16], distT[16];
    fmtAltLong(altT, sizeof(altT), a.alt);
    fmtSpeed(spdT, sizeof(spdT), a.spd);
    fmtDistance(distT, sizeof(distT), vd[selIdx]);
    g.setTextColor(COL_TEXT);
    g.setCursor(PANEL_X + 24, CARD_Y + 52);
    g.printf("Hoehe: %s  Speed: %s", altT, spdT);
    g.setCursor(PANEL_X + 24, CARD_Y + 76);
    g.printf("Kurs: %03d Grad  Dist.: %s", (int)a.hdg, distT);
  } else {
    g.drawRoundRect(PANEL_X + 8, CARD_Y, PANEL_W - 16, 92, 8, COL_RING);
    g.setFont(&FreeSans9pt7b);
    g.setTextColor(COL_DIM);
    printCentered(g, PANEL_X + PANEL_W / 2, CARD_Y + 50, "Flugzeug auf Radar/Liste antippen");
  }
}

// ---------- Schneller Seitenaufbau ----------
// Jede Seite wird in Streifen gezeichnet und die Szene für jeden Streifen neu aufgerufen.
// Damit das nicht langsam wird, wird alles übersprungen, was den aktuellen Streifen nicht berührt.
// (Textzeilen: y ist die Grundlinie; die Zahlen decken Ober- und Unterlänge der Schrift ab.)
static inline bool seen9 (Stripe& g, int baseline) { return g.overlaps(baseline - 18, 28); }   // FreeSans 9 pt
static inline bool seen12(Stripe& g, int baseline) { return g.overlaps(baseline - 24, 36); }   // FreeSansBold 12 pt
static inline bool seen18(Stripe& g, int baseline) { return g.overlaps(baseline - 34, 48); }   // FreeSansBold 18 pt

// ---------- Zeichnen: Einstellungsseite ----------
static void settingsScene(Stripe& g) {
  // Titel und Zurück-Button
  if (seen12(g, 42)) {
    g.setFont(&FreeSansBold12pt7b);
    g.setTextColor(COL_TEXT);
    g.setCursor(24, 42);
    g.print("Einstellungen");
  }
  if (g.overlaps(BACK_Y, BACK_H)) {
    g.fillRoundRect(BACK_X, BACK_Y, BACK_W, BACK_H, 8, COL_BTN);
    g.drawRoundRect(BACK_X, BACK_Y, BACK_W, BACK_H, 8, COL_RING);
    g.setFont(&FreeSansBold12pt7b);
    g.setTextColor(COL_TEXT);
    printCentered(g, BACK_X + BACK_W / 2, BACK_Y + BACK_H / 2 + 7, "Zurueck");
  }
  if (g.overlaps(70, 1)) g.drawFastHLine(24, 70, LCD_W - 48, COL_RING);

  // Einheiten
  if (seen9(g, UNIT_Y - 12)) {
    g.setFont(&FreeSans9pt7b);
    g.setTextColor(COL_DIM);
    g.setCursor(24, UNIT_Y - 12);
    g.print("Einheiten");
  }
  for (int i = 0; i < UNIT_SYSTEMS && g.overlaps(UNIT_Y, UNIT_H); i++) {
    const int x = UNIT_X + i * (UNIT_W + UNIT_GAP);
    const bool active = (unitsGet() == (UnitSystem)i);
    g.fillRoundRect(x, UNIT_Y, UNIT_W, UNIT_H, 10, active ? COL_ACCENT : COL_BTN);
    if (!active) g.drawRoundRect(x, UNIT_Y, UNIT_W, UNIT_H, 10, COL_RING);
    g.setTextColor(active ? COL_BG : COL_TEXT);
    g.setFont(&FreeSansBold12pt7b);
    printCentered(g, x + UNIT_W / 2, UNIT_Y + 42, unitsName((UnitSystem)i));
    g.setFont(&FreeSans9pt7b);
    printCentered(g, x + UNIT_W / 2, UNIT_Y + 74, unitsSummary((UnitSystem)i));
  }

  // Vorschau in der gewählten Einheit (Beispielwerte: 35000 ft, 450 kn, 74 km)
  char a[16], s[16], d[16], line[64];
  fmtAltShort(a, sizeof(a), 35000);
  fmtSpeed(s, sizeof(s), 450);
  fmtDistance(d, sizeof(d), 74.0f);
  snprintf(line, sizeof(line), "Vorschau:  %s   %s   %s", a, s, d);
  if (seen9(g, PREVIEW_Y)) {
    g.setFont(&FreeSans9pt7b);
    g.setTextColor(COL_TEXT);
    g.setCursor(24, PREVIEW_Y);
    g.print(line);
  }

  // Touch kalibrieren
  if (seen9(g, CALB_Y - 12)) {
    g.setFont(&FreeSans9pt7b);
    g.setTextColor(COL_DIM);
    g.setCursor(24, CALB_Y - 12);
    g.print("Touch");
  }
  if (g.overlaps(CALB_Y, CALB_H)) {
    g.fillRoundRect(CALB_X, CALB_Y, CALB_W, CALB_H, 10, COL_BTN);
    g.drawRoundRect(CALB_X, CALB_Y, CALB_W, CALB_H, 10, COL_RING);
    g.setFont(&FreeSansBold12pt7b);
    g.setTextColor(COL_TEXT);
    printCentered(g, CALB_X + CALB_W / 2, CALB_Y + CALB_H / 2 + 7, "Touch kalibrieren");
  }
  if (seen9(g, CALB_Y + CALB_H + 28)) {
    g.setFont(&FreeSans9pt7b);
    g.setTextColor(COL_DIM);
    g.setCursor(24, CALB_Y + CALB_H + 28);
    g.print("Bei ungenauem Touch: 5 Punkte nacheinander antippen.");
  }
}

// ---------- Zeichnen: Detailseite eines Flugzeugs ----------
static const char* compass8(float deg) {
  static const char* const N[8] = {"N", "NO", "O", "SO", "S", "SW", "W", "NW"};
  while (deg < 0) deg += 360.0f;
  return N[((int)((deg + 22.5f) / 45.0f)) % 8];
}

// Eine Zelle: kleine Beschriftung, großer Wert, optional eine Zeile darunter
static void detailCell(Stripe& g, int col, int row, const char* label, const char* value,
                       const char* sub, uint16_t valueCol) {
  const int x = DET_COL_X[col];
  const int y = DET_ROW_Y0 + row * DET_ROW_STEP;
  if (!g.overlaps(y - 18, DET_ROW_STEP)) return;       // die ganze Zelle liegt außerhalb dieses Streifens
  if (seen9(g, y)) {
    g.setFont(&FreeSans9pt7b);
    g.setTextColor(COL_DIM);
    g.setCursor(x, y);
    g.print(label);
  }
  if (seen18(g, y + 36)) {
    g.setFont(&FreeSansBold18pt7b);
    g.setTextColor(valueCol);
    g.setCursor(x, y + 36);
    g.print(value);
  }
  if (sub && sub[0] && seen9(g, y + 60)) {
    g.setFont(&FreeSans9pt7b);
    g.setTextColor(COL_DIM);
    g.setCursor(x, y + 60);
    g.print(sub);
  }
}

static void detailScene(Stripe& g) {
  if (selIdx < 0) return;                          // Flugzeug weg: guiRender() schaltet gleich zurück
  const TrackView& a = view[selIdx];
  const uint16_t aCol = altColor(a.alt);

  // Kopf: Callsign groß, Fluggesellschaft, ICAO-Hex
  if (seen18(g, 52)) {
    g.setFont(&FreeSansBold18pt7b);
    g.setTextColor(aCol);
    g.setCursor(24, 52);
    g.print(labelOf(a));
  }
  if (seen12(g, 88)) {
    const char* airline = airlineName(a.call);
    g.setFont(&FreeSansBold12pt7b);
    g.setTextColor(COL_TEXT);
    g.setCursor(24, 88);
    g.print(airline ? airline : "Fluggesellschaft unbekannt");
  }
  if (seen9(g, 112)) {
    g.setFont(&FreeSans9pt7b);
    g.setTextColor(COL_DIM);
    g.setCursor(24, 112);
    g.printf("ICAO-Hex: %s", a.hex);
  }
  if (g.overlaps(BACK_Y, BACK_H)) {
    g.fillRoundRect(BACK_X, BACK_Y, BACK_W, BACK_H, 8, COL_BTN);
    g.drawRoundRect(BACK_X, BACK_Y, BACK_W, BACK_H, 8, COL_RING);
    g.setFont(&FreeSansBold12pt7b);
    g.setTextColor(COL_TEXT);
    printCentered(g, BACK_X + BACK_W / 2, BACK_Y + BACK_H / 2 + 7, "Zurueck");
  }
  if (g.overlaps(124, 1)) g.drawFastHLine(24, 124, LCD_W - 48, COL_RING);

  // Werte
  char v[24], sub[24];
  fmtAltLong(v, sizeof(v), a.alt);
  { const int fl = a.alt < 0 ? 0 : a.alt / 100; snprintf(sub, sizeof(sub), "FL%03d", fl > 999 ? 999 : fl); }
  detailCell(g, 0, 0, "Hoehe", v, sub, aCol);

  fmtSpeed(v, sizeof(v), a.spd);
  detailCell(g, 1, 0, "Geschwindigkeit", v, a.spd > 0 ? "ueber Grund" : "unbekannt", COL_TEXT);

  snprintf(v, sizeof(v), "%03d Grad", (int)lroundf(a.hdg) % 360);
  detailCell(g, 0, 1, "Kurs", v, compass8(a.hdg), COL_TEXT);

  fmtDistanceDec(v, sizeof(v), vd[selIdx]);
  detailCell(g, 1, 1, "Entfernung", v, "vom Standort", COL_TEXT);

  float brg = atan2f(vx[selIdx], vy[selIdx]) * 180.0f / 3.14159265f;   // Richtung vom Standort zum Flugzeug
  if (brg < 0) brg += 360.0f;
  snprintf(v, sizeof(v), "%03d Grad", (int)lroundf(brg) % 360);
  detailCell(g, 0, 2, "Peilung", v, compass8(brg), COL_TEXT);

  snprintf(v, sizeof(v), "%.1f s", a.ageS);
  detailCell(g, 1, 2, "Alter der Position", v,
             a.ageS < 3.0f ? "aktuell" : (a.ageS < TRACK_STALE_S ? "geschaetzt" : "veraltet"), COL_TEXT);

  const float lat = HOME_LAT + vy[selIdx] / 111.0f;                        // gleiche Näherung wie geo.cpp
  const float lon = HOME_LON + vx[selIdx] / (111.0f * cosf(HOME_LAT * DEG_TO_RAD));
  snprintf(v, sizeof(v), "%.4f %c", fabsf(lat), lat >= 0 ? 'N' : 'S');
  detailCell(g, 0, 3, "Breite", v, nullptr, COL_TEXT);
  snprintf(v, sizeof(v), "%.4f %c", fabsf(lon), lon >= 0 ? 'O' : 'W');
  detailCell(g, 1, 3, "Laenge", v, nullptr, COL_TEXT);

  // Kompass mit dem Flugzeug in Flugrichtung (Norden oben)
  if (!g.overlaps(COMPASS_CY - COMPASS_R - 2, 2 * COMPASS_R + 5)) return;
  g.drawCircle(COMPASS_CX, COMPASS_CY, COMPASS_R, COL_RING);
  g.drawCircle(COMPASS_CX, COMPASS_CY, COMPASS_R / 2, COL_RING2);
  g.drawFastHLine(COMPASS_CX - COMPASS_R, COMPASS_CY, 2 * COMPASS_R, COL_RING2);
  g.drawFastVLine(COMPASS_CX, COMPASS_CY - COMPASS_R, 2 * COMPASS_R, COL_RING2);
  g.setFont(&FreeSansBold12pt7b);
  g.setTextColor(COL_ACCENT);
  g.setCursor(COMPASS_CX - 8, COMPASS_CY - COMPASS_R + 26);
  g.print("N");
  g.setTextColor(COL_DIM);
  g.setCursor(COMPASS_CX - 7, COMPASS_CY + COMPASS_R - 10);
  g.print("S");
  g.setCursor(COMPASS_CX + COMPASS_R - 24, COMPASS_CY + 7);
  g.print("O");
  g.setCursor(COMPASS_CX - COMPASS_R + 10, COMPASS_CY + 7);
  g.print("W");
  drawPlane(g, COMPASS_CX, COMPASS_CY, a.hdg, aCol, 2.4f);
}

// ---------- Öffentliche Funktionen ----------
void guiBegin(Lcd7& l) {
  lcd = &l;

  // Gespeicherte Einstellungen laden (Standard: dritte Radius-Taste, metrische Einheiten)
  Preferences prefs;
  prefs.begin("flightscanr", true);            // true = nur lesen
  const int saved = prefs.getUChar("range", 2);
  const int savedUnits = prefs.getUChar("units", UNITS_METRIC);
  prefs.end();
  rangeIdx = (saved >= 0 && saved < 4) ? saved : 2;
  unitsSet(savedUnits < UNIT_SYSTEMS ? (UnitSystem)savedUnits : UNITS_METRIC);

  lcd->fillRect(0, 0, LCD_W, LCD_H, COL_BG);
  panelDirty = true;
}
void guiNewData(const AircraftSnapshot& s) {
  snap = s;
  if (!s.error) {                      // nur echte Daten an den Tracker; bei Fehlern fliegen die Spuren weiter
    trackerUpdate(s.ac, s.count, s.lastDataMs);
  }
  panelDirty = true;
}

static void selectAircraft(int i) {
  if (i < 0 || i == selIdx) {          // erneutes Tippen hebt die Auswahl auf
    selHex[0] = 0;
    selIdx = -1;
  } else {
    strlcpy(selHex, view[i].hex, sizeof(selHex));
    selIdx = i;
  }
  panelDirty = true;
}

static bool hit(int x, int y, int bx, int by, int bw, int bh) {
  return x >= bx && x < bx + bw && y >= by && y < by + bh;
}

// Berührung auf der Einstellungsseite
static void settingsTap(int x, int y) {
  // Zurück zur Radaransicht
  if (hit(x, y, BACK_X, BACK_Y, BACK_W, BACK_H)) {
    page = PAGE_MAIN;
    panelDirty = true;                           // Leiste beim nächsten Bild komplett neu zeichnen
    return;
  }
  // Einheit wählen
  for (int i = 0; i < UNIT_SYSTEMS; i++) {
    const int bx = UNIT_X + i * (UNIT_W + UNIT_GAP);
    if (hit(x, y, bx, UNIT_Y, UNIT_W, UNIT_H)) {
      if (unitsGet() != (UnitSystem)i) {         // nur bei echter Änderung schreiben
        unitsSet((UnitSystem)i);
        Preferences prefs;
        prefs.begin("flightscanr", false);       // false = schreiben
        prefs.putUChar("units", (uint8_t)i);
        prefs.end();
        settingsDirty = true;
        Serial.printf("Einheiten: %s\n", unitsName((UnitSystem)i));
      }
      return;
    }
  }
  // Touch kalibrieren
  if (hit(x, y, CALB_X, CALB_Y, CALB_W, CALB_H)) {
    Serial.println("Touch-Kalibrierung über Einstellungen gestartet.");
    watchdogSuspend();                           // Kalibrierung dauert länger als der Watchdog-Timeout
    touchCalibrate(*lcd);
    watchdogResume();
    lcd->fillRect(0, 0, LCD_W, LCD_H, COL_BG);   // die Kalibrierung hat den Bildschirm überschrieben
    settingsDirty = true;
  }
}

void guiTap(int x, int y) {
  if (page == PAGE_SETTINGS) {
    settingsTap(x, y);
    return;
  }
  if (page == PAGE_DETAIL) {
    if (hit(x, y, BACK_X, BACK_Y, BACK_W, BACK_H)) {
      page = PAGE_MAIN;
      panelDirty = true;
    }
    return;
  }
  // Einstellungs-Button
  if (hit(x, y, SET_BTN_X, SET_BTN_Y, SET_BTN_W, SET_BTN_H)) {
    page = PAGE_SETTINGS;
    settingsDirty = true;
    return;
  }
  // Detailkarte antippen: Detailseite des gewählten Flugzeugs öffnen
  if (selIdx >= 0 && hit(x, y, PANEL_X + 8, CARD_Y, PANEL_W - 16, 92)) {
    page = PAGE_DETAIL;
    detailDirty = true;
    return;
  }
  // Radius-Tasten
  for (int i = 0; i < 4; i++) {
    const int bx = PANEL_X + 8 + i * BTN_STEP;
    if (hit(x, y, bx, BTN_Y, BTN_W, BTN_H)) {
      if (rangeIdx != i) {                       // nur bei echter Änderung schreiben
        rangeIdx = i;
        Preferences prefs;
        prefs.begin("flightscanr", false);       // false = schreiben
        prefs.putUChar("range", (uint8_t)i);
        prefs.end();
      }
      panelDirty = true;
      Serial.printf("Radius: %d %s\n", unitsRangeValue(i), unitsDistUnit());
      return;
    }
  }
  // Liste
  for (int r = 0; r < viewCount && r < ROW_COUNT; r++) {
    const int ry = ROW_Y + r * ROW_STEP;
    if (hit(x, y, PANEL_X + 8, ry, PANEL_W - 16, ROW_H)) {
      selectAircraft(order[r]);
      return;
    }
  }
  // Flugzeug im Radar
  for (int i = 0; i < viewCount; i++) {
    int px, py;
    planePos(i, px, py);
    const int dx = x - px, dy = y - py;
    if (dx * dx + dy * dy < 35 * 35) {
      selectAircraft(i);
      return;
    }
  }
}

void guiRender() {
  updateView();                                  // der Tracker läuft auch auf der Einstellungsseite weiter

  if (page == PAGE_SETTINGS) {
    if (settingsDirty) {                         // die Seite ändert sich nur bei Berührung
      lcd->render(0, 0, LCD_W, LCD_H, COL_BG, settingsScene);
      settingsDirty = false;
    }
    return;
  }

  if (page == PAGE_DETAIL) {
    if (selIdx < 0) {                            // Flugzeug nicht mehr da: zurück zum Radar
      page = PAGE_MAIN;
      panelDirty = true;
    } else {
      if (detailDirty || millis() - lastDetail > DETAIL_REFRESH_MS) {
        lcd->render(0, 0, LCD_W, LCD_H, COL_BG, detailScene);
        detailDirty = false;
        lastDetail = millis();
      }
      return;
    }
  }

  lcd->render(0, 0, RADAR_W, LCD_H, COL_BG, radarScene);

  if (panelDirty || millis() - lastPanel > 1000) {   // Leiste nur bei Bedarf neu zeichnen
    lcd->render(PANEL_X, 0, PANEL_W, LCD_H, COL_PANEL, panelScene);
    panelDirty = false;
    lastPanel = millis();
  }
}
