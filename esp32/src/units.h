#pragma once
#include <stddef.h>
#include <stdint.h>

// Einheiten-Umschaltung für die Anzeige.
// Intern rechnet das ganze Programm immer in km, Fuß (ft) und Knoten (kn).
// Erst beim Anzeigen wird mit diesen Funktionen in die gewählte Einheit umgerechnet.

enum UnitSystem : uint8_t {
  UNITS_METRIC   = 0,   // km, m, km/h
  UNITS_AVIATION = 1,   // NM (Seemeilen), ft, kn   (Hoehe in der Liste als Flugflaeche FL)
  UNITS_IMPERIAL = 2    // mi (Meilen), ft, mph
};
constexpr int UNIT_SYSTEMS = 3;

void        unitsSet(UnitSystem u);
UnitSystem  unitsGet();
const char* unitsName(UnitSystem u);      // z. B. "Metrisch"
const char* unitsSummary(UnitSystem u);   // z. B. "km, m, km/h"

// Die vier Radius-Tasten: runde Werte in der gewählten Einheit (z. B. 25/50/100/150 km
// oder 20/40/60/80 NM). idx = 0..3.
int         unitsRangeValue(int idx);     // Zahl auf der Taste
float       unitsRangeKm(int idx);        // derselbe Radius in km (für das Zeichnen)
const char* unitsDistUnit();              // "km", "NM" oder "mi"

// Texte für die Anzeige. buf braucht mindestens 16 Zeichen.
void fmtDistance(char* buf, size_t n, float km);   // "74 km" / "40 NM" / "46 mi"
void fmtDistanceDec(char* buf, size_t n, float km); // wie fmtDistance, mit einer Nachkommastelle: "74.3 km"
void fmtAltShort(char* buf, size_t n, int ft);     // Liste: "FL350" (Luftfahrt) / "10670 m" / "35000 ft"
void fmtAltLong(char* buf, size_t n, int ft);      // Detailkarte: "35000 ft" / "10670 m"
void fmtSpeed(char* buf, size_t n, int kn);        // "450 kn" / "833 km/h" / "518 mph", "-" wenn unbekannt
