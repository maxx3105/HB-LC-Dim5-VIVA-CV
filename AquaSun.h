// AquaSun.h — Sonnenauf-/untergang aus Geodaten
//
// Klassischer "Almanac for Computers, 1990"-Algorithmus, ca. ±1 min genau.
// Reicht fuer Aquarium-Tageskurve voellig aus.
//
// Achtung: zieht libm (sin/cos/tan/asin/acos/atan) ins Binary. Wenn das den
// Flash-Rahmen sprengt, ist ein Lookup-Table-Modell der Fallback.

#ifndef _AQUA_SUN_H_
#define _AQUA_SUN_H_

#include <math.h>
#include <stdint.h>

namespace aqua {

// Zenit-Konventionen (Standard-Buch: NOAA / Wikipedia)
#define AQUA_ZENITH_OFFICIAL  90.833f   // Sonnenrand am Horizont, Refraktion
#define AQUA_ZENITH_CIVIL     96.0f     // bürgerliche Dämmerung
#define AQUA_ZENITH_NAUTICAL  102.0f
#define AQUA_ZENITH_ASTRO     108.0f

inline float aqua_deg2rad(float d) { return d * 0.017453292519943295f; }
inline float aqua_rad2deg(float r) { return r * 57.29577951308232f; }

// Sonnenauf-/untergangszeit als UTC-Stunde (0..24).
// doy   : Day of Year 1..366
// lat   : Breitengrad in Grad (positiv N, negativ S)
// lon   : Laengengrad in Grad (positiv E, negativ W)
// zenith: AQUA_ZENITH_OFFICIAL etc.
// rising: true = Sonnenaufgang, false = Sonnenuntergang
// Rueckgabe < 0 wenn Sonne an diesem Tag nicht auf-/untergeht (Polarnacht/-tag).
inline float calcSunUTC(int doy, float lat, float lon, float zenith, bool rising) {
  float lngHour = lon / 15.0f;

  float t = rising
            ? (float)doy + ((6.0f  - lngHour) / 24.0f)
            : (float)doy + ((18.0f - lngHour) / 24.0f);

  // mean anomaly
  float M = (0.9856f * t) - 3.289f;

  // true longitude
  float L = M
          + (1.916f * sinf(aqua_deg2rad(M)))
          + (0.020f * sinf(2.0f * aqua_deg2rad(M)))
          + 282.634f;
  while (L < 0.0f)    L += 360.0f;
  while (L >= 360.0f) L -= 360.0f;

  // right ascension
  float RA = aqua_rad2deg(atanf(0.91764f * tanf(aqua_deg2rad(L))));
  while (RA < 0.0f)    RA += 360.0f;
  while (RA >= 360.0f) RA -= 360.0f;

  // RA in same quadrant as L
  float Lq  = floorf(L  / 90.0f) * 90.0f;
  float RAq = floorf(RA / 90.0f) * 90.0f;
  RA = RA + (Lq - RAq);
  RA /= 15.0f;

  // declination
  float sinDec = 0.39782f * sinf(aqua_deg2rad(L));
  float cosDec = cosf(asinf(sinDec));

  // local hour angle
  float cosH = (cosf(aqua_deg2rad(zenith)) - (sinDec * sinf(aqua_deg2rad(lat))))
             / (cosDec * cosf(aqua_deg2rad(lat)));
  if (cosH >  1.0f) return -1.0f;  // Polarnacht
  if (cosH < -1.0f) return -1.0f;  // Polartag

  float H = rising
            ? 360.0f - aqua_rad2deg(acosf(cosH))
            :         aqua_rad2deg(acosf(cosH));
  H /= 15.0f;

  float T  = H + RA - (0.06571f * t) - 6.622f;
  float UT = T - lngHour;
  while (UT < 0.0f)   UT += 24.0f;
  while (UT >= 24.0f) UT -= 24.0f;
  return UT;
}

// Convenience: Minuten seit lokaler Mitternacht (0..1439), oder -1 bei Polarphase.
inline int16_t calcSunLocalMin(int doy, float lat, float lon,
                               bool rising, int16_t tz_minutes) {
  float ut = calcSunUTC(doy, lat, lon, AQUA_ZENITH_OFFICIAL, rising);
  if (ut < 0.0f) return -1;
  int32_t m = (int32_t)(ut * 60.0f) + tz_minutes;
  while (m < 0)        m += 1440;
  while (m >= 1440)    m -= 1440;
  return (int16_t)m;
}

// ===== Tagesphasen =====
//
// Tag wird in drei Phasen zerlegt:
//   MORNING : sunrise .. sunrise + AQUA_DAWN_MIN     (Morgenroete)
//   NOON    : dazwischen                              (Tageslicht)
//   EVENING : sunset - AQUA_DUSK_MIN .. sunset        (Abendroete)
// Davor/danach: NIGHT.

#define AQUA_DAWN_MIN  90   // Dauer Morgenroete in Minuten
#define AQUA_DUSK_MIN  90   // Dauer Abendroete in Minuten

enum DayPhase {
  PHASE_NIGHT   = 0,
  PHASE_MORNING = 1,
  PHASE_NOON    = 2,
  PHASE_EVENING = 3
};

// Liefert aktuelle Phase + Fortschritt 0..1 innerhalb der Phase.
// minute_now : Minuten seit Mitternacht (lokal)
// sunrise/sunset : Minuten seit Mitternacht oder -1 bei Polarphase
inline DayPhase dayPhase(int16_t minute_now, int16_t sunrise, int16_t sunset, float& progress) {
  progress = 0.0f;
  if (sunrise < 0 || sunset < 0)      return PHASE_NIGHT;
  if (minute_now < sunrise || minute_now > sunset) return PHASE_NIGHT;

  int16_t morningEnd  = sunrise + AQUA_DAWN_MIN;
  int16_t eveningStart = sunset  - AQUA_DUSK_MIN;
  // Sehr kurzer Tag: Morning/Evening kuerzer machen, kein Noon
  if (eveningStart < morningEnd) {
    int16_t mid = (sunrise + sunset) / 2;
    morningEnd   = mid;
    eveningStart = mid;
  }

  if (minute_now < morningEnd) {
    progress = (float)(minute_now - sunrise) / (float)(morningEnd - sunrise);
    return PHASE_MORNING;
  }
  if (minute_now > eveningStart) {
    progress = (float)(minute_now - eveningStart) / (float)(sunset - eveningStart);
    return PHASE_EVENING;
  }
  progress = (float)(minute_now - morningEnd) / (float)(eveningStart - morningEnd);
  return PHASE_NOON;
}

} // namespace aqua

#endif
