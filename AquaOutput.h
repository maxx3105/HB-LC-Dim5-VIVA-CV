// AquaOutput.h - Eigene PWM-Output-Schicht fuer HB-LC-Dim5-VIVA-CV
//
// Ersetzt die Standard-DimmerControl-Logik: die 5 echten PWM-Pins werden
// nicht mehr vom DimmerControl bedient, sondern hier zyklisch (1 Hz) aus
// den 3 Steuer-Channels + Geo-Sonnenstand + Mondphase berechnet.
//
// Kanal-Belegung (seit dem 3-Kanal-Refactor):
//   Ch1  Tageslicht-Master   DIMMER      Helligkeits-Cap fuers Tagesprofil
//   Ch2  Mondphasen-Master   DIMMER      Helligkeits-Cap fuers Nacht-Overlay
//   Ch3  Programm-Selector   HB_PROGRAM  Neutral/Suessw./Meerw./Wueste/Jungel
//
// Ch1 = 0 schaltet das Tageslicht komplett ab, egal welches Programm in Ch3
// steht. Das Mond-Overlay kommt nur bei PHASE_NIGHT dazu und wird zusaetzlich
// mit der aktuellen Mondphase moduliert.
//
// Geodaten (Lat/Lon/TZ) liegen in List0 (Aqua5PWMList0), sichtbar im
// dimmer_dev_master (Geraete-Einstellungen) der CCU. Die Umrechnung auf
// unsigned-Ranges macht die XML-conversion, siehe AquaList0.h.

#ifndef _AQUA_OUTPUT_H_
#define _AQUA_OUTPUT_H_

#include <AskSinPP.h>
#include "AquaTime.h"
#include "AquaSun.h"
#include "AquaMoon.h"
#include "AquaList0.h"
#include "AquaProfiles.h"
#include "AquaDimmerControl.h"

namespace aqua {

// Forward-Declaration des Devices - der Sketch reicht eine konkrete Instanz rein.
// Zweiter Template-Parameter: AquaDimmerControl-Instanz fuer LEVEL_REAL-Injection.
template<class DeviceType, class ControlType>
class AquaOutput : public as::Alarm {
public:
  AquaOutput(DeviceType& d, ControlType& c,
             uint8_t pinR, uint8_t pinG, uint8_t pinB,
             uint8_t pinWW, uint8_t pinKW, AquaTime& t)
    : as::Alarm(0), sdev(d), control(c),
      pR(pinR), pG(pinG), pB(pinB), pWW(pinWW), pKW(pinKW),
      time(t),
      tickInterval(seconds2ticks(1)),     // Channel-Polling im Sekundentakt
      lastFullComputeMs(0),
      lastSeenEpoch(0xFFFFFFFFUL)         // wird im init() auf aktuellen Wert gesetzt
  {
    for (uint8_t i = 0; i < 3; i++) lastLvl[i] = 0xFF;  // Ungueltig -> erster Tick = full
  }

  void init() {
    pinMode(pR,  OUTPUT); analogWrite(pR,  0);
    pinMode(pG,  OUTPUT); analogWrite(pG,  0);
    pinMode(pB,  OUTPUT); analogWrite(pB,  0);
    pinMode(pWW, OUTPUT); analogWrite(pWW, 0);
    pinMode(pKW, OUTPUT); analogWrite(pKW, 0);

    // Initialen CURRENT_TIME-Wert merken, damit beim ersten Tick nicht
    // versehentlich ein stale-EEPROM-Wert auf die RTC gespiegelt wird.
    // Nur CCU-Updates NACH dem Boot werden als "neu" erkannt.
    lastSeenEpoch = sdev.getList0().currentTime();

    set(tickInterval);
    as::sysclock.add(*this);
  }

  virtual void trigger(as::AlarmClock& clock) {
    process();
    set(tickInterval);
    clock.add(*this);
  }

private:
  // 0..200 (AskSinPP-Level) -> 0..255 (Standard-analogWrite)
  static inline uint8_t level2pwm(uint8_t lvl) {
    return (uint8_t)((uint16_t)lvl * 255 / 200);
  }

  void process() {
    // 3-Channel-Architektur:
    //   Ch1 = Tageslicht-Master (Slider 0..100% = Helligkeits-Cap fuer Tagesprofil)
    //   Ch2 = Mondphasen-Master (Slider 0..100% = Helligkeits-Cap fuer Mond-Overlay)
    //   Ch3 = Programm-Selector (Option 0..4: Neutral/Suessw./Meerw./Wueste/Jungel)
    uint8_t lvl[3];
    bool changed = false;
    for (uint8_t i = 0; i < 3; i++) {
      lvl[i] = sdev.channel(i + 1).status();
      if (lvl[i] != lastLvl[i]) { lastLvl[i] = lvl[i]; changed = true; }
    }

    // Event-getrieben: teure Sun/Moon/Float-Berechnung nur wenn sich ein
    // Channel-Status geaendert hat ODER der letzte Full-Compute >=30 s her ist
    // (fuer die langsame Sonnenkurve). Sonst skip.
    uint32_t now_ms = millis();
    if (!changed && (now_ms - lastFullComputeMs) < 30000UL) {
      return;
    }
    lastFullComputeMs = now_ms;

    // Geodaten + Offsets aus List0 lesen. Jedes Mal frisch holen, damit eine
    // CCU-Aenderung sofort wirkt (statt erst nach einem Reset).
    as::Aqua5PWMList0 geo = sdev.getList0();

    // Sun/Moon-Offset aus den Geraete-Einstellungen (List0).
    int16_t sunOffMin  = geo.sunOffsetMin();    // -100..+100 min
    int16_t moonOffDay = geo.moonOffsetDays();  //  -10..+10 d

    // Ch1 = Tageslicht-Master, Ch2 = Mondphasen-Master, Ch3 = Programm-Selector
    uint8_t daylightLvl = lvl[0];   // Ch1 0..200
    uint8_t moonLvl     = lvl[1];   // Ch2 0..200
    // Ch3-Status mapped auf programIdx 0..4:
    //   device 0..19 -> 0 NEUTRAL, 20..59 -> 1 SUESS, 60..99 -> 2 MEER,
    //   100..139 -> 3 WUESTE, 140..200 -> 4 JUNGEL
    // (anchor-Werte 0,40,80,120,160 aus XML option_integer-Conversion)
    uint8_t programIdx = (lvl[2] + 20) / 40;
    if (programIdx > 4) programIdx = 4;

    // ---- Zeit-Resync FALLBACK ueber den Listenparameter ----
    // Der regulaere Weg ist die autarke 0x3F-Abfrage bei der Zentrale
    // (AquaTimeSync.h) - dafuer braucht es weder Datenpunkt noch
    // CCU-Programm. Dieser Pfad bleibt nur als Notnagel bestehen, solange
    // nicht verifiziert ist, dass der rfd auch einem Geraet mit eigener ID
    // (0xFC65) auf 0x3F antwortet. Wer CURRENT_TIME von Hand oder per
    // putParamset setzt, ueberschreibt die RTC weiterhin.
    // Schutz vor stale-Werten nach Reboot: init() hat lastSeenEpoch auf den
    // aktuellen EEPROM-Stand gesetzt, also reagieren wir nur auf
    // Schreibvorgaenge AB JETZT.
    uint32_t epoch = geo.currentTime();
    if (epoch != lastSeenEpoch && epoch > 1700000000UL) {
      // Sanity: > 2023-11-14 (vermeidet zufaellige Sub-Wert-Zaehler-Updates)
      time.setEpoch(epoch);
      lastSeenEpoch = epoch;
      DPRINT(F("viva time-resync: epoch=")); DDECLN(epoch);
    }

    int16_t tz = geo.timezoneMinutes();
    if (tz < -720 || tz > 720) tz = 60;   // Sanity: bei EEPROM-Muell Default MEZ
    time.setTimezoneMinutes(tz);
    float lat = geo.latitude();
    float lon = geo.longitude();
    uint16_t doy = time.dayOfYearLocal();
    int16_t sr = calcSunLocalMin(doy, lat, lon, true,  tz);
    int16_t ss = calcSunLocalMin(doy, lat, lon, false, tz);

    // "Wahrgenommene" Uhrzeit mit Sun-Encoder-Offset
    // (positiver Offset = Sonne erscheint spaeter -> wir tun so als waere es frueher)
    int32_t shifted = (int32_t)time.minutesSinceMidnightLocal() - sunOffMin;
    while (shifted < 0)     shifted += 1440;
    while (shifted >= 1440) shifted -= 1440;
    int16_t now_min = (int16_t)shifted;

    float progress = 0.0f;
    DayPhase phase = dayPhase(now_min, sr, ss, progress);

    uint8_t r = 0, g = 0, b = 0, ww = 0, kw = 0;

    // --- Tagesprofil ---
    // Tageslicht-Master Ch1 entscheidet ueber Helligkeit, Ch3 ueber Farbprofil.
    // Ch1=0 -> Tageslicht komplett aus (egal welches Programm gewaehlt ist).
    if (daylightLvl > 0) {
      float master = (float)daylightLvl / 200.0f;
      switch (programIdx) {
        case 0: profileNeutral     (phase, progress, master, r, g, b, ww, kw); break;
        case 1: profileSuesswasser (phase, progress, master, r, g, b, ww, kw); break;
        case 2: profileMeerwasser  (phase, progress, master, r, g, b, ww, kw); break;
        case 3: profileWueste      (phase, progress, master, r, g, b, ww, kw); break;
        case 4: profileJungel      (phase, progress, master, r, g, b, ww, kw); break;
      }
    }

    // --- Mondlicht-Ueberlagerung ---
    // Aktiv nur bei Nacht. Helligkeit aus Mondphase + Encoder-Offset.
    if (phase == PHASE_NIGHT && moonLvl > 0) {
      uint32_t utc = (uint32_t)time.nowUTC();
      utc += (int32_t)moonOffDay * 86400L;
      float bright = moonBrightness(utc);
      float moonMaster = ((float)moonLvl / 200.0f) * bright;
      // Mondlicht-Farbe: kaltes Blau mit Hauch KW
      uint8_t mB  = (uint8_t)(120.0f * moonMaster);
      uint8_t mKW = (uint8_t)( 40.0f * moonMaster);
      if (mB  > b ) b  = mB;
      if (mKW > kw) kw = mKW;
    }

    analogWrite(pR,  r);
    analogWrite(pG,  g);
    analogWrite(pB,  b);
    analogWrite(pWW, ww);
    analogWrite(pKW, kw);

    // ---- LEVEL_REAL pro Channel an CCU melden ----
    // Strategie: Slider (LEVEL) bleibt User-Setpoint; LEVEL_REAL zeigt das
    // tatsaechliche aktuelle Profil-Output. So sieht man im WebUI ob das
    // Profil wirklich aktiv ist und mit welcher Tagesphasen-Modulation.
    //
    // Phase-Faktor: 0 nachts, linear 0..1 morgens, 1 mittags, 1..0 abends.
    float phase_factor = 0.0f;
    switch (phase) {
      case PHASE_NIGHT:   phase_factor = 0.0f; break;
      case PHASE_MORNING: phase_factor = progress; break;
      case PHASE_NOON:    phase_factor = 1.0f; break;
      case PHASE_EVENING: phase_factor = 1.0f - progress; break;
    }

    // Ch1 Tageslicht: effektive Helligkeit = Slider × Phase-Faktor.
    // Ch2 Mond: aktiv nur bei NIGHT, Wert = Slider × Mondphasen-Helligkeit.
    // Ch3 Programm: LEVEL_REAL = LEVEL (Selector-Wert, keine Modulation).
    uint8_t eff[3] = {0, 0, 0};
    eff[0] = (uint8_t)((float)daylightLvl * phase_factor);
    if (phase == PHASE_NIGHT && moonLvl > 0) {
      uint32_t utc = (uint32_t)time.nowUTC();
      utc += (int32_t)moonOffDay * 86400L;
      float bright = moonBrightness(utc);
      eff[1] = (uint8_t)((float)moonLvl * bright);
    }
    eff[2] = lvl[2];  // Programm-Selector pass-through

    for (uint8_t i = 1; i <= 3; i++) {
      control.setEffectiveLevel(i, eff[i - 1]);
    }

    // Diagnose: bei Full-Compute eine kurze Zeile mit dem Berechnungs-Stand.
    DPRINT(F("viva tzH="));  DDEC(geo.timezoneHours());
    DPRINT(F(" tzMin="));    DDEC(tz);
    DPRINT(F(" latD="));     DDEC(geo.latitudeDeci());
    DPRINT(F(" lonD="));     DDEC(geo.longitudeDeci());
    DPRINT(F(" epoch="));    DDEC(geo.currentTime());
    // Raw EEPROM bytes fuer Diagnose der CCU<->Sketch-Konvertierung.
    // Layout: 20|21 = LAT i16BE deci, 22|23 = LON i16BE deci, 24|25 = TZ i16BE hours,
    //         28|29|2A|2B = CURRENT_TIME u32BE Unix-Epoch.
    DPRINT(F(" sunOff="));  DDEC(sunOffMin);
    DPRINT(F(" moonOff=")); DDEC(moonOffDay);
    DPRINT(F(" raw[20-2B]="));
    DHEX(geo.readRegister(0x20)); DPRINT(F(","));
    DHEX(geo.readRegister(0x21)); DPRINT(F(","));
    DHEX(geo.readRegister(0x22)); DPRINT(F(","));
    DHEX(geo.readRegister(0x23)); DPRINT(F(","));
    DHEX(geo.readRegister(0x24)); DPRINT(F(","));
    DHEX(geo.readRegister(0x25)); DPRINT(F(","));
    DHEX(geo.readRegister(0x26)); DPRINT(F(","));
    DHEX(geo.readRegister(0x27)); DPRINT(F(" / "));
    DHEX(geo.readRegister(0x28)); DPRINT(F(","));
    DHEX(geo.readRegister(0x29)); DPRINT(F(","));
    DHEX(geo.readRegister(0x2A)); DPRINT(F(","));
    DHEX(geo.readRegister(0x2B));
    DPRINT(F(" doy="));      DDEC(doy);
    DPRINT(F(" sr="));       DDEC(sr);
    DPRINT(F(" ss="));       DDEC(ss);
    DPRINT(F(" now="));      DDEC(now_min);
    DPRINT(F(" ph="));       DDEC((int)phase);
    DPRINT(F(" prog="));     DDEC((int)programIdx);
    DPRINT(F(" day="));      DDEC((int)daylightLvl);
    DPRINT(F(" moon="));     DDEC((int)moonLvl);
    DPRINT(F(" rgbkw="));    DDEC(r);DPRINT(F(","));DDEC(g);DPRINT(F(","));DDEC(b);DPRINT(F(","));DDECLN(kw);
  }

  DeviceType&  sdev;
  ControlType& control;
  uint8_t      pR, pG, pB, pWW, pKW;
  AquaTime&   time;
  uint32_t    tickInterval;
  uint8_t     lastLvl[3];          // letzter gelesener Channel-Status (Ch1..Ch3)
  uint32_t    lastFullComputeMs;   // millis() vom letzten Full-Compute
  uint32_t    lastSeenEpoch;       // letzter gelesener CURRENT_TIME-Wert (fuer Change-Detection)
};

} // namespace aqua

#endif
