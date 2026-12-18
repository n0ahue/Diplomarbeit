#pragma once
#include <Arduino.h>

// Einmal in setup() aufrufen (verbindet bei Bedarf das WLAN).
void dataSourceInit();

// Liefert die JSON-Antwort der Pi-API in den Puffer "buf".
// Rückgabe: true bei Erfolg.
// Aktuell: WLAN-Test per HTTP-GET. Später: W5500-Ethernet statt WLAN.
bool fetchAircraftJson(char* buf, size_t len);

// true, wenn der letzte Abruf fehlschlug, obwohl der Pi erreichbar war und
// selbst einen Fehler meldete (HTTP 503, z. B. "readsb laeuft nicht").
// Das ist kein Netzwerkproblem: Reconnect oder Neustart des ESP32 helfen nicht.
bool dataSourcePiReportedError();

// Baut die Verbindung neu auf (WLAN trennen und neu verbinden).
// Wird vom Netzwerk-Task aufgerufen, wenn der Abruf dauerhaft fehlschlägt.
void dataSourceReset();
