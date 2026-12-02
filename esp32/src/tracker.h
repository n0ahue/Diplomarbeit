#pragma once
#include <stdint.h>
#include "aircraft.h"

// Tracker: hält pro Flugzeug eine "Spur" (Track) und liefert der Anzeige
// eine ruckelfreie Position.
//  - Zwischen zwei echten Positionen fliegt das Flugzeug mit der letzten gültigen
//    Geschwindigkeit und dem letzten gültigen Kurs weiter (Dead Reckoning).
//  - Kommt eine neue echte Position, springt das Symbol nicht, sondern die
//    Abweichung wird weich über ca. TRACK_SMOOTH_S Sekunden abgebaut.
//  - Ohne neue Position länger als TRACK_COAST_S verschwindet das Flugzeug.

constexpr float TRACK_COAST_S  = 45.0f;  // so lange (seit letzter echter Position) wird fortgeschrieben
constexpr float TRACK_STALE_S  = 10.0f;  // ab hier gilt die Position als unsicher (Anzeige gedimmt)
constexpr float TRACK_SMOOTH_S = 1.0f;   // Zeitkonstante der weichen Korrektur
constexpr float TRACK_SNAP_KM  = 5.0f;   // größere Abweichung: sofort springen statt gleiten

// Anzeigezustand eines Flugzeugs (Position in km relativ zum Antennenstandort)
struct TrackView {
  char  hex[7];
  char  call[9];
  int   alt;      // ft
  int   spd;      // kn (0 = unbekannt)
  float hdg;      // geglätteter Kurs in Grad
  float x, y;     // km nach Osten / Norden
  float dist;     // km vom Standort
  float ageS;     // Sekunden seit der letzten echten Position
};

// Neue echte Daten vom Pi übernehmen. rxMs = millis() beim Empfang.
void trackerUpdate(const Aircraft* ac, int n, uint32_t rxMs);

// Anzeigezustand zum Zeitpunkt nowMs berechnen. timeScale = 1 (Simulation: Zeitraffer).
// Rückgabe: Anzahl der Flugzeuge in "out".
int trackerGet(TrackView* out, int maxN, uint32_t nowMs, float timeScale);
