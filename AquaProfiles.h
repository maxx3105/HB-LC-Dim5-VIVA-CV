// AquaProfiles.h — Tageslicht-Profile fuer HB-LC-Aqua5PWM-CV
//
// Vier Profile, jedes durch drei Farbpunkte definiert (Sunrise / Noon / Sunset).
// Innerhalb der Phasen wird linear interpoliert:
//   MORNING:  Sunrise → Noon
//   NOON:     konstant Noon
//   EVENING:  Noon → Sunset
//   NIGHT:    alles aus
//
// Werte sind Erfahrungswerte und koennen jederzeit getuned werden. WW (PA9)
// wird derzeit nicht ausgegeben (USART1_TX-Konflikt).

#ifndef _AQUA_PROFILES_H_
#define _AQUA_PROFILES_H_

#include <stdint.h>
#include "AquaSun.h"

namespace aqua {

struct ColorPoint { uint8_t r, g, b, kw; };

// Lineare Interpolation, Ergebnis in [0..255], multipliziert mit master 0..1
static inline uint8_t lerp_u8(uint8_t a, uint8_t b, float t, float master) {
  float v = ((float)a + ((float)b - (float)a) * t) * master;
  if (v < 0.0f)   v = 0.0f;
  if (v > 255.0f) v = 255.0f;
  return (uint8_t)v;
}

// Generische Profil-Funktion - alle Profile nutzen diese, nur die ColorPoints
// unterscheiden sich.
inline void applyProfile(DayPhase phase, float progress, float master,
                         const ColorPoint& sunrise,
                         const ColorPoint& noon,
                         const ColorPoint& sunset,
                         uint8_t& r, uint8_t& g, uint8_t& b, uint8_t& kw) {
  if (master <= 0.0f || phase == PHASE_NIGHT) { r = g = b = kw = 0; return; }

  const ColorPoint *from = nullptr, *to = nullptr;
  float t = 0.0f;
  switch (phase) {
    case PHASE_MORNING: from = &sunrise; to = &noon;   t = progress; break;
    case PHASE_NOON:    from = &noon;    to = &noon;   t = 0.5f;     break;
    case PHASE_EVENING: from = &noon;    to = &sunset; t = progress; break;
    default:            r = g = b = kw = 0; return;
  }
  r  = lerp_u8(from->r,  to->r,  t, master);
  g  = lerp_u8(from->g,  to->g,  t, master);
  b  = lerp_u8(from->b,  to->b,  t, master);
  kw = lerp_u8(from->kw, to->kw, t, master);
}

// ===== Profil-Definitionen (Farb-Tabellen) =====

// Program 0 - Neutral (Default)
// Reines Weisslicht mit Sonnenstand-Modulation, kein Farbprofil.
// Sunrise/Sunset: schwach warm (KW etwas reduziert, Hauch R)
// Noon: volles Weisslicht
static const ColorPoint kNeutralSunrise = {  40,  20,   0,  80 };
static const ColorPoint kNeutralNoon    = {   0,   0,   0, 255 };
static const ColorPoint kNeutralSunset  = {  40,  20,   0,  80 };

// Program 1 - Suesswasser-Aquarium
// "Tageslicht 6500K" - Mittagsweiss mit etwas Rot/Gruen (Pflanzen), warme Phasen
static const ColorPoint kSuessSunrise = { 220,  60,   0,  20 };
static const ColorPoint kSuessNoon    = { 120, 140, 100, 255 };
static const ColorPoint kSuessSunset  = { 220,  60,   0,  20 };

// Ch2 - Meerwasser-Aquarium (Riff)
// Klares Blau dominiert ganztags, KW nur als Akzent. Sehr "tief"
static const ColorPoint kMeerSunrise  = {   0,  20, 180,   0 };
static const ColorPoint kMeerNoon     = {   0,  40, 255, 120 };
static const ColorPoint kMeerSunset   = {   0,  20, 180,   0 };

// Ch3 - Wueste-Terrarium
// Sehr helles, warmes Mittagslicht. Knallige Sunrise/Sunset-Roettung
static const ColorPoint kWuesteSunrise = { 255,  30,   0,   0 };
static const ColorPoint kWuesteNoon    = { 220, 180,  60, 255 };
static const ColorPoint kWuesteSunset  = { 255,  30,   0,   0 };

// Ch4 - Jungel-Terrarium
// Gruen dominiert, geringere Maximalhelligkeit, gedaempftes Licht
static const ColorPoint kJungelSunrise = {  80, 160,  20,   0 };
static const ColorPoint kJungelNoon    = {  30, 255,  60, 100 };
static const ColorPoint kJungelSunset  = {  80, 160,  20,   0 };

// Convenience-Wrapper fuer den Switch in AquaOutput
inline void profileNeutral(DayPhase ph, float pr, float ma,
                           uint8_t& r, uint8_t& g, uint8_t& b, uint8_t& kw) {
  applyProfile(ph, pr, ma, kNeutralSunrise, kNeutralNoon, kNeutralSunset, r, g, b, kw);
}
inline void profileSuesswasser(DayPhase ph, float pr, float ma,
                               uint8_t& r, uint8_t& g, uint8_t& b, uint8_t& kw) {
  applyProfile(ph, pr, ma, kSuessSunrise,  kSuessNoon,  kSuessSunset,  r, g, b, kw);
}
inline void profileMeerwasser(DayPhase ph, float pr, float ma,
                              uint8_t& r, uint8_t& g, uint8_t& b, uint8_t& kw) {
  applyProfile(ph, pr, ma, kMeerSunrise,   kMeerNoon,   kMeerSunset,   r, g, b, kw);
}
inline void profileWueste(DayPhase ph, float pr, float ma,
                          uint8_t& r, uint8_t& g, uint8_t& b, uint8_t& kw) {
  applyProfile(ph, pr, ma, kWuesteSunrise, kWuesteNoon, kWuesteSunset, r, g, b, kw);
}
inline void profileJungel(DayPhase ph, float pr, float ma,
                          uint8_t& r, uint8_t& g, uint8_t& b, uint8_t& kw) {
  applyProfile(ph, pr, ma, kJungelSunrise, kJungelNoon, kJungelSunset, r, g, b, kw);
}

} // namespace aqua

#endif
