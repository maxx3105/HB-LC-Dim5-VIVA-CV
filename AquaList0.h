// AquaList0.h - Eigene List0 fuer HB-LC-Dim5-VIVA-CV
//
// Erweitert die Standard-DimmerList0 um Geodaten:
//   LATITUDE       Zehntelgrad   (z.B. 48.2° -> 482, -33.8° -> -338)
//   LONGITUDE      Zehntelgrad   (z.B. 16.4° -> 164)
//   TIMEZONE_HOURS ganze Stunden (z.B. MEZ = 1, UTC-3 = -3)
//
// Aufloesung 1 Nachkommastelle (factor=10 in der XML) - matched die HM-CCU-
// WebUI die Floats per Default auf 1 Nachkommastelle rendert. 1/10 Grad =
// 11 km Aufloesung am Aequator - vollkommen ausreichend fuer Sunrise/Sunset.
//
// EEPROM-Layout: BIG-ENDIAN unsigned uint16 mit Offset, damit die CCU beim
// Zuruecklesen keine signed-Werte sehen muss (CCU liest size=2 als unsigned).
// XML <conversion offset=...> rechnet auf Sketch-Seite zurueck:
//   LAT-raw = deci + 900    (range 0..1800,   param -90..+90)
//   LON-raw = deci + 1800   (range 0..3600,   param -180..+180)
//   TZ-raw  = hours + 12    (range 0..26,     param -12..+14)
//
// Sichtbar im dimmer_dev_master (Geraete-Einstellungen Hauptseite) der CCU.

#ifndef _AQUA_LIST0_H_
#define _AQUA_LIST0_H_

#include <Register.h>
#include <Dimmer.h>

namespace as {

DEFREGISTER(Aqua5PWMReg0, MASTERID_REGS,
    DREG_CONFBUTTONTIME, DREG_LOCALRESETDISABLE, DREG_SPEEDMULTIPLIER,
    0x20, 0x21,    // LATITUDE         (high, low) - signed int16 big-endian
    0x22, 0x23,    // LONGITUDE        (high, low) - signed int16 big-endian
    0x24, 0x25,    // TIMEZONE_HOURS   (high, low) - signed int16 big-endian
    0x26,          // SUN_OFFSET_MIN              - byte, factor=1  offset=100
    0x27,          // MOON_OFFSET_DAYS            - byte, factor=10 offset=10
    0x28, 0x29, 0x2A, 0x2B)    // CURRENT_TIME (4 bytes BE) - Unix UTC epoch

class Aqua5PWMList0 : public RegList0<Aqua5PWMReg0> {
public:
  Aqua5PWMList0(uint16_t addr) : RegList0<Aqua5PWMReg0>(addr) {}

  // Default-Werte bei first init - decken sich mit den XML-Defaults.
  void defaults() {
    clear();
    confButtonTime(255);
    localResetDisable(0);
    speedMultiplier(5);
    latitudeDeci(482);     // 48.2° Wien
    longitudeDeci(164);    // 16.4°
    timezoneHours(1);      // UTC+1 MEZ
    sunOffsetMin(0);       // 0 = keine Verschiebung
    moonOffsetDays(0);     // 0 = keine Verschiebung
    currentTime(0);        // 0 = "noch nie gesetzt", AquaOutput ignoriert initial
  }

  // Helper: 2 bytes big-endian -> unsigned uint16
  uint16_t readUint16BE(uint8_t regHi, uint8_t regLo) const {
    return ((uint16_t)readRegister(regHi) << 8) | readRegister(regLo);
  }
  bool writeUint16BE(uint8_t regHi, uint8_t regLo, uint16_t raw) const {
    return writeRegister(regHi, (uint8_t)((raw >> 8) & 0xFF))
        && writeRegister(regLo, (uint8_t)(raw & 0xFF));
  }

  // ---- Latitude (1/10 Grad, unsigned big-endian + Offset 900) ----
  int16_t latitudeDeci() const {
    uint16_t raw = readUint16BE(0x20, 0x21);
    return (int16_t)((int32_t)raw - 900);
  }
  bool latitudeDeci(int16_t v) const {
    uint16_t raw = (uint16_t)((int32_t)v + 900);
    return writeUint16BE(0x20, 0x21, raw);
  }
  float latitude() const {
    int16_t d = latitudeDeci();
    // Sanity-Fallback bei kaputtem EEPROM (-90..+90° → -900..+900 deci)
    if (d < -900 || d > 900) return 48.2f;
    return d * 0.1f;
  }

  // ---- Longitude (1/10 Grad, unsigned big-endian + Offset 1800) ----
  int16_t longitudeDeci() const {
    uint16_t raw = readUint16BE(0x22, 0x23);
    return (int16_t)((int32_t)raw - 1800);
  }
  bool longitudeDeci(int16_t v) const {
    uint16_t raw = (uint16_t)((int32_t)v + 1800);
    return writeUint16BE(0x22, 0x23, raw);
  }
  float longitude() const {
    int16_t d = longitudeDeci();
    if (d < -1800 || d > 1800) return 16.4f;
    return d * 0.1f;
  }

  // ---- Timezone-Offset (Stunden, unsigned big-endian + Offset 12) ----
  // Beispiele: 1 = MEZ (UTC+1), -3 = UTC-3 (Brasilien), 10 = UTC+10 (Ost-Australien)
  int16_t timezoneHours() const {
    uint16_t raw = readUint16BE(0x24, 0x25);
    return (int16_t)((int32_t)raw - 12);
  }
  bool timezoneHours(int16_t v) const {
    uint16_t raw = (uint16_t)((int32_t)v + 12);
    return writeUint16BE(0x24, 0x25, raw);
  }

  // ---- Sun-Offset (Minuten, byte mit Offset 100, range -100..+100) ----
  int16_t sunOffsetMin() const {
    int16_t v = (int16_t)readRegister(0x26) - 100;
    if (v < -100 || v > 100) return 0;   // Sanity bei stale-EEPROM
    return v;
  }
  bool sunOffsetMin(int16_t v) const {
    if (v < -100) v = -100;
    if (v >  100) v =  100;
    return writeRegister(0x26, (uint8_t)((int16_t)v + 100));
  }

  // ---- Moon-Offset (Tage, byte mit Faktor 10 + Offset 10, range -10..+10) ----
  int16_t moonOffsetDays() const {
    int16_t v = (int16_t)readRegister(0x27) / 10 - 10;
    if (v < -10 || v > 10) return 0;
    return v;
  }
  bool moonOffsetDays(int16_t v) const {
    if (v < -10) v = -10;
    if (v >  10) v =  10;
    return writeRegister(0x27, (uint8_t)((int16_t)(v + 10) * 10));
  }

  // ---- Current Time (Unix UTC epoch, uint32 big-endian) ----
  // FALLBACK-Pfad. Das Geraet holt sich die Zeit selbst per BidCoS 0x3F
  // bei der Zentrale (AquaTimeSync.h) - dieser Parameter ist
  // nur noch der Notnagel, falls der rfd einem 0xFCxx-Geraet nicht
  // antwortet. AquaOutput erkennt einen Wertewechsel und ruft
  // AquaTime::setEpoch() auf. Wert ist TZ-unabhaengiges UTC.
  uint32_t currentTime() const {
    return ((uint32_t)readRegister(0x28) << 24)
         | ((uint32_t)readRegister(0x29) << 16)
         | ((uint32_t)readRegister(0x2A) <<  8)
         |  (uint32_t)readRegister(0x2B);
  }
  bool currentTime(uint32_t v) const {
    return writeRegister(0x28, (uint8_t)((v >> 24) & 0xFF))
        && writeRegister(0x29, (uint8_t)((v >> 16) & 0xFF))
        && writeRegister(0x2A, (uint8_t)((v >>  8) & 0xFF))
        && writeRegister(0x2B, (uint8_t)( v        & 0xFF));
  }
  // Kompatibilitaets-API fuer Code, der mit Minuten rechnet (AquaTime, AquaSun).
  int16_t timezoneMinutes() const {
    return timezoneHours() * 60;
  }
  bool timezoneMinutes(int16_t v) const {
    // auf ganze Stunden runden, mit Vorzeichen
    int16_t h = (v >= 0) ? (v + 30) / 60 : (v - 30) / 60;
    if (h < -12) h = -12;
    if (h >  14) h =  14;
    return timezoneHours(h);
  }
};

} // namespace as

#endif
