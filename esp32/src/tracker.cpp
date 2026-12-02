#include "tracker.h"
#include "geo.h"
#include <math.h>
#include <string.h>

namespace {

struct Track {
  bool     used = false;
  char     hex[7];
  char     call[9];
  int      alt = 0;
  bool     hasSpd = false, hasHdg = false;
  float    spd = 0, hdg = 0;       // zuletzt gültige Werte
  float    fx = 0, fy = 0;         // letzte echte Position (km)
  uint32_t fixMs = 0;              // Zeitpunkt dieser Position
  float    ex = 0, ey = 0;         // Korrektur (km), klingt ab
  uint32_t corrMs = 0;             // Zeitpunkt, zu dem die Korrektur galt
  float    hdgShown = 0;           // geglätteter Anzeigekurs
  uint32_t hdgMs = 0;
};

Track tr[MAX_AC];

float secondsSince(uint32_t nowMs, uint32_t thenMs) {
  return (int32_t)(nowMs - thenMs) / 1000.0f;      // überlaufsicher
}

float wrap180(float a) {
  while (a > 180.0f)  a -= 360.0f;
  while (a < -180.0f) a += 360.0f;
  return a;
}

// Position, wie sie nach den letzten echten Daten jetzt sein müsste (ohne Korrektur)
void deadReckon(const Track& t, uint32_t nowMs, float timeScale, float& x, float& y) {
  float dt = secondsSince(nowMs, t.fixMs);
  if (dt < 0) dt = 0;
  if (dt > TRACK_COAST_S) dt = TRACK_COAST_S;
  x = t.fx;
  y = t.fy;
  if (t.hasSpd && t.hasHdg) {                       // ohne Geschwindigkeit/Kurs: stehen lassen
    const float d = t.spd * 0.000514444f * dt * timeScale;   // kn -> km
    const float h = t.hdg * DEG_TO_RAD;
    x += sinf(h) * d;
    y += cosf(h) * d;
  }
}

// angezeigte Position = Fortschreibung + abklingende Korrektur
void shownPos(const Track& t, uint32_t nowMs, float timeScale, float& x, float& y) {
  deadReckon(t, nowMs, timeScale, x, y);
  float dt = secondsSince(nowMs, t.corrMs);
  if (dt < 0) dt = 0;
  const float k = expf(-dt / TRACK_SMOOTH_S);
  x += t.ex * k;
  y += t.ey * k;
}

Track* findTrack(const char* hex) {
  for (auto& t : tr) if (t.used && strcmp(t.hex, hex) == 0) return &t;
  return nullptr;
}

Track* freeSlot() {
  for (auto& t : tr) if (!t.used) return &t;
  return nullptr;
}

}  // namespace

void trackerUpdate(const Aircraft* ac, int n, uint32_t rxMs) {
  for (int i = 0; i < n; i++) {
    const Aircraft& a = ac[i];
    if (a.age > TRACK_COAST_S) continue;             // schon zu alt

    const uint32_t fixMs = rxMs - (uint32_t)(a.age * 1000.0f);
    float nx, ny;
    offsetsKm(a.lat, a.lon, nx, ny);

    Track* t = findTrack(a.hex);
    bool isNew = false;
    if (!t) {
      t = freeSlot();
      if (!t) continue;                              // kein Platz mehr
      *t = Track();
      t->used = true;
      strlcpy(t->hex, a.hex, sizeof(t->hex));
      isNew = true;
    }

    strlcpy(t->call, a.call, sizeof(t->call));
    t->alt = a.alt;
    if (a.hasSpd) { t->spd = (float)a.spd; t->hasSpd = true; }
    if (a.hasHdg) {
      t->hdg = a.hdg;
      if (!t->hasHdg) { t->hdgShown = a.hdg; t->hdgMs = rxMs; }
      t->hasHdg = true;
    }

    // Ältere Position als die bekannte (falsche Reihenfolge): Position nicht übernehmen
    if (!isNew && secondsSince(fixMs, t->fixMs) < -0.5f) continue;

    // Aktuell angezeigte Position merken, damit das Symbol nicht springt
    float oldX = 0, oldY = 0;
    if (!isNew) shownPos(*t, rxMs, 1.0f, oldX, oldY);

    t->fx = nx;
    t->fy = ny;
    t->fixMs = fixMs;

    if (isNew) {
      t->ex = t->ey = 0;
    } else {
      float newX, newY;
      deadReckon(*t, rxMs, 1.0f, newX, newY);
      t->ex = oldX - newX;
      t->ey = oldY - newY;
      if (sqrtf(t->ex * t->ex + t->ey * t->ey) > TRACK_SNAP_KM) t->ex = t->ey = 0;
    }
    t->corrMs = rxMs;
  }
}

int trackerGet(TrackView* out, int maxN, uint32_t nowMs, float timeScale) {
  int n = 0;
  for (auto& t : tr) {
    if (!t.used) continue;
    const float age = secondsSince(nowMs, t.fixMs);
    if (age > TRACK_COAST_S) { t.used = false; continue; }   // zu lange ohne Daten: entfernen
    if (n >= maxN) break;

    float x, y;
    shownPos(t, nowMs, timeScale, x, y);

    // Kurs weich nachziehen (kürzester Weg um den Kreis)
    if (t.hasHdg) {
      float dt = secondsSince(nowMs, t.hdgMs);
      if (dt < 0) dt = 0;
      const float k = 1.0f - expf(-dt / 0.4f);
      t.hdgShown += wrap180(t.hdg - t.hdgShown) * k;
      t.hdgMs = nowMs;
    }

    TrackView& v = out[n++];
    strlcpy(v.hex, t.hex, sizeof(v.hex));
    strlcpy(v.call, t.call, sizeof(v.call));
    v.alt  = t.alt;
    v.spd  = t.hasSpd ? (int)lroundf(t.spd) : 0;
    v.hdg  = t.hasHdg ? t.hdgShown : 0.0f;
    v.x    = x;
    v.y    = y;
    v.dist = sqrtf(x * x + y * y);
    v.ageS = age;
  }
  return n;
}
