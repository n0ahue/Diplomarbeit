#include "units.h"
#include <math.h>
#include <stdio.h>

static UnitSystem current = UNITS_METRIC;

constexpr float KM_PER_NM  = 1.852f;
constexpr float KM_PER_MI  = 1.609344f;
constexpr float M_PER_FT   = 0.3048f;
constexpr float KMH_PER_KN = 1.852f;
constexpr float MPH_PER_KN = 1.150779f;

// Radius-Tasten je Einheitensystem (so gewählt, dass die Ringbeschriftung ganze Zahlen ergibt)
static const int RANGE_VALUES[UNIT_SYSTEMS][4] = {
  {25, 50, 100, 150},   // km
  {20, 40,  60,  80},   // NM  (= 37 / 74 / 111 / 148 km)
  {20, 40,  80, 100},   // mi  (= 32 / 64 / 129 / 161 km)
};
static const float KM_PER_UNIT[UNIT_SYSTEMS] = {1.0f, KM_PER_NM, KM_PER_MI};
static const char* DIST_UNIT[UNIT_SYSTEMS]   = {"km", "NM", "mi"};

void unitsSet(UnitSystem u) { current = (u < UNIT_SYSTEMS) ? u : UNITS_METRIC; }
UnitSystem unitsGet() { return current; }

const char* unitsName(UnitSystem u) {
  switch (u) {
    case UNITS_AVIATION: return "Luftfahrt";
    case UNITS_IMPERIAL: return "Imperial";
    default:             return "Metrisch";
  }
}

const char* unitsSummary(UnitSystem u) {
  switch (u) {
    case UNITS_AVIATION: return "NM, ft, kn";
    case UNITS_IMPERIAL: return "mi, ft, mph";
    default:             return "km, m, km/h";
  }
}

static int clampIdx(int idx) { return idx < 0 ? 0 : (idx > 3 ? 3 : idx); }

int   unitsRangeValue(int idx) { return RANGE_VALUES[current][clampIdx(idx)]; }
float unitsRangeKm(int idx)    { return RANGE_VALUES[current][clampIdx(idx)] * KM_PER_UNIT[current]; }
const char* unitsDistUnit()    { return DIST_UNIT[current]; }

void fmtDistance(char* buf, size_t n, float km) {
  snprintf(buf, n, "%d %s", (int)lroundf(km / KM_PER_UNIT[current]), DIST_UNIT[current]);
}

void fmtDistanceDec(char* buf, size_t n, float km) {
  snprintf(buf, n, "%.1f %s", km / KM_PER_UNIT[current], DIST_UNIT[current]);
}

void fmtAltLong(char* buf, size_t n, int ft) {
  if (current == UNITS_METRIC) {
    const int m10 = (int)lroundf(ft * M_PER_FT / 10.0f) * 10;   // auf 10 m gerundet
    snprintf(buf, n, "%d m", m10);
  } else {
    snprintf(buf, n, "%d ft", ft);
  }
}

void fmtAltShort(char* buf, size_t n, int ft) {
  if (current == UNITS_AVIATION) {
    int fl = ft / 100;
    if (fl < 0) fl = 0;
    if (fl > 999) fl = 999;
    snprintf(buf, n, "FL%03d", fl);
  } else {
    fmtAltLong(buf, n, ft);
  }
}

void fmtSpeed(char* buf, size_t n, int kn) {
  if (kn <= 0) { snprintf(buf, n, "-"); return; }
  switch (current) {
    case UNITS_METRIC:   snprintf(buf, n, "%d km/h", (int)lroundf(kn * KMH_PER_KN)); break;
    case UNITS_IMPERIAL: snprintf(buf, n, "%d mph",  (int)lroundf(kn * MPH_PER_KN)); break;
    default:             snprintf(buf, n, "%d kn", kn); break;
  }
}
