#include "aircraft.h"
#include <ArduinoJson.h>

// Filter: nur die Felder behalten, die wir wirklich brauchen (spart RAM).
// Wird nur einmal gebaut und danach wiederverwendet (vermeidet Heap-Fragmentierung,
// weil nicht jede Sekunde Speicher neu angefordert und freigegeben wird).
static JsonDocument& aircraftFilter() {
  static JsonDocument filter;
  static bool ready = false;
  if (!ready) {
    JsonObject f = filter["data"].add<JsonObject>();
    for (const char* k : {"hex", "call", "alt", "spd", "hdg", "lat", "lon", "age"}) {
      f[k] = true;
    }
    ready = true;
  }
  return filter;
}

int parseAircraft(const char* json, Aircraft* out, int maxCount) {
  JsonDocument doc;
  DeserializationError err =
      deserializeJson(doc, json, DeserializationOption::Filter(aircraftFilter()));
  if (err) {
    Serial.printf("JSON-Fehler: %s\n", err.c_str());
    return -1;
  }

  int count = 0;
  for (JsonObject o : doc["data"].as<JsonArray>()) {
    if (count >= maxCount) break;
    Aircraft& a = out[count++];
    strlcpy(a.hex,  o["hex"]  | "000000", sizeof(a.hex));
    strlcpy(a.call, o["call"] | "N/A",    sizeof(a.call));
    a.alt = lroundf(o["alt"].as<float>());
    // spd/hdg fehlen im JSON, wenn der Pi den Wert nicht kennt
    a.hasSpd = !o["spd"].isNull();
    a.hasHdg = !o["hdg"].isNull();
    a.spd = a.hasSpd ? (int)lroundf(o["spd"].as<float>()) : 0;
    a.hdg = a.hasHdg ? o["hdg"].as<float>() : 0.0f;
    a.age = o["age"].as<float>();          // fehlt = 0 (Simulation, Beispieldaten)
    a.lat = o["lat"] | 0.0f;
    a.lon = o["lon"] | 0.0f;
  }
  return count;
}
