// AquaTime.h — RTC-Wrapper fuer HB-LC-Dim5-VIVA-CV
//
// Nutzt die im stm32duino-Maple-Core enthaltene RTClock-Lib.
// LSE (32.768-kHz-Quarz) wird bevorzugt, weil genau; LSI (~40 kHz interner
// Oszillator) als Fallback. Y2-Quarz ist auf vielen Bluepill-Klonen NICHT
// bestueckt - dann laeuft die RTC nur halb-genau (mehrere Minuten Drift/Tag),
// reicht aber zwischen den Resync-Intervallen (siehe AquaTimeSync.h).
//
// Die Zeit wird intern als UTC gehalten. Lokal-Konvertierung erfolgt ueber
// einen Offset in Minuten (z.B. 60 fuer MEZ, 120 fuer MESZ).

#ifndef _AQUA_TIME_H_
#define _AQUA_TIME_H_

#include <RTClock.h>

namespace aqua {

class AquaTime {
public:
  AquaTime() : rtc(RTCSEL_LSE), tz_minutes(60) {}

  // Im setup() einmal aufrufen.
  void init() {
    // RTClock-Konstruktor mit RTCSEL_LSE versucht den 32-kHz-Quarz;
    // wenn der nicht schwingt, schaltet libmaple intern auf LSI um.
  }

  // UTC setzen (z.B. nach CCU-Resync).
  void setUTC(uint16_t year, uint8_t month, uint8_t day,
              uint8_t hour, uint8_t minute, uint8_t second) {
    tm_t t;
    t.year   = (uint8_t)(year - 1970);
    t.month  = month;
    t.day    = day;
    t.hour   = hour;
    t.minute = minute;
    t.second = second;
    t.weekday = 0;  // wird von makeTime() ignoriert
    t.pm = 0;
    rtc.setTime(t);
  }

  // UTC aus Unix-Epoch (Sekunden seit 1970-01-01) setzen.
  // Aufrufer: TimeSyncDevice::process() nach einer 0x3F-Antwort der Zentrale
  // (Regelfall), sowie der AquaOutput-Tick beim Fallback ueber den
  // CURRENT_TIME-Listenparameter.
  void setEpoch(uint32_t epoch) {
    tm_t t;
    rtc.breakTime((time_t)epoch, t);
    rtc.setTime(t);
  }

  time_t  nowUTC()        { return rtc.getTime(); }
  void    getUTC(tm_t& t) { rtc.getTime(t); }

  // Lokal-Zeit mit gesetztem Offset
  void    getLocal(tm_t& t) {
    time_t local = rtc.getTime() + (int32_t)tz_minutes * 60L;
    rtc.breakTime(local, t);
  }

  // Heuristik: Wurde die RTC schon mal gesetzt? Default-Wert nach Cold-Reset
  // ohne VBAT ist ueblicherweise epoch 0 -> Jahr 1970. Alles >= 2024 ist
  // ein gesetzter Wert.
  bool isValid() {
    tm_t t;
    rtc.getTime(t);
    return (uint16_t)(1970 + t.year) >= 2024;
  }

  // Day of Year (1..366) anhand der LOKALEN Zeit.
  uint16_t dayOfYearLocal() {
    tm_t t;
    getLocal(t);
    static const uint16_t cum[] = {0,31,59,90,120,151,181,212,243,273,304,334};
    uint16_t doy = cum[t.month - 1] + t.day;
    // Schaltjahr-Korrektur nach Februar
    uint16_t year = 1970 + t.year;
    bool leap = (year % 4 == 0) && ((year % 100 != 0) || (year % 400 == 0));
    if (leap && t.month > 2) doy++;
    return doy;
  }

  // Minuten seit lokal Mitternacht (0..1439).
  uint16_t minutesSinceMidnightLocal() {
    tm_t t;
    getLocal(t);
    return (uint16_t)t.hour * 60 + t.minute;
  }

  // Timezone-Offset in Minuten (positiv = oestlich von UTC).
  // 60 = MEZ, 120 = MESZ. Spaeter via List0 konfigurierbar.
  void   setTimezoneMinutes(int16_t m) { tz_minutes = m; }
  int16_t timezoneMinutes() const      { return tz_minutes; }

private:
  RTClock  rtc;
  int16_t  tz_minutes;
};

} // namespace aqua

#endif
