// AquaMoon.h — Mondphasen-Berechnung (ortsunabhaengig)
//
// Synodischer Monat = 29.530588 Tage zwischen zwei Neumonden.
// Referenz-Neumond: 2000-01-06 18:14 UTC = Unix 947182440 s = 10963.21 Tage seit 1970.

#ifndef _AQUA_MOON_H_
#define _AQUA_MOON_H_

#include <math.h>
#include <stdint.h>

namespace aqua {

#define AQUA_SYNODIC_DAYS  29.530588f
#define AQUA_REF_UNIX      947182440UL   // 2000-01-06 18:14 UTC

// Alter des Mondes in Tagen seit letztem Neumond (0..29.530588)
inline float moonAgeDays(uint32_t utc_unix) {
  // Schutz gegen utc_unix < ref (Pre-2000): in dem Fall einfach 0
  if (utc_unix < AQUA_REF_UNIX) return 0.0f;
  float days_since_ref = (float)(utc_unix - AQUA_REF_UNIX) / 86400.0f;
  float age = fmodf(days_since_ref, AQUA_SYNODIC_DAYS);
  if (age < 0.0f) age += AQUA_SYNODIC_DAYS;
  return age;
}

// Mondhelligkeit 0..1 (rohe Schaetzung als (1 - cos)/2 -> sin-Quadrat-Form,
// 0 = Neumond, 1 = Vollmond, glatt am Sonnen-/Mondzyklus).
inline float moonBrightness(uint32_t utc_unix) {
  float age = moonAgeDays(utc_unix);
  float angle = (age / AQUA_SYNODIC_DAYS) * 6.28318530717958647692f;  // 2*pi
  return (1.0f - cosf(angle)) * 0.5f;
}

// 8 Phasen-Index 0..7:
// 0 = NEW_MOON
// 1 = WAXING_CRESCENT
// 2 = FIRST_QUARTER
// 3 = WAXING_GIBBOUS
// 4 = FULL_MOON
// 5 = WANING_GIBBOUS
// 6 = LAST_QUARTER
// 7 = WANING_CRESCENT
inline uint8_t moonPhaseIndex(uint32_t utc_unix) {
  float age = moonAgeDays(utc_unix);
  // Acht gleich grosse Phasen ueber den synodischen Monat
  return (uint8_t)(age * 8.0f / AQUA_SYNODIC_DAYS) & 0x07;
}

} // namespace aqua

#endif
