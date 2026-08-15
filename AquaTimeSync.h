// AquaTimeSync.h - Autarke Zeit-Synchronisation ueber BidCoS-Typ 0x3F
//
// Das Geraet holt sich Datum/Uhrzeit SELBST bei der Zentrale ab - kein
// Datenpunkt, kein CCU-Programm, kein putParamset. 0x3F liegt auf der
// Protokoll-Ebene und steht in KEINEM Geraete-XML (genau wie ACK/CONFIG).
//
//   Request  (wir -> CCU):  0B xx A2 3F <wir> <ccu>
//   Antwort  (CCU -> wir):  0F xx 80 3F <ccu> <wir> 02 04 31 BD 25 67
//                                                    |  |  \_________/
//                                        Kennung 0x02 |   Sekunden seit
//                                     Nutzlastlaenge 0x04  2000-01-01 UTC, BE
//
// Verifiziert am HM-TC-IT-WM-W-EU gegen OpenCCU (Log 11.06.2026).
//
// ZWEI FALLEN, beide empirisch und beide teuer:
//   1. BIDI ist zwingend. Mit Flags 0x82 kam gar keine Antwort, mit 0xA2
//      sofort - der rfd beantwortet 0x3F nur mit "Antwort erwartet".
//   2. NICHT ueber device.send() senden. Dessen blockierendes waitAck
//      konsumiert die 0x3F-Antwort, bevor process() sie sieht. Direkt
//      radio().write() nutzen (FreqTest-Pattern), dann kommt die Antwort
//      normal ueber pollRadio herein.
//
// UNTERSCHIED ZUM HM-TC-IT-WM-W-EU: dessen RTC fuehrt MEZ, deshalb rechnet
// er +3600 auf den Empfangswert. AquaTime haelt die Zeit intern als UTC und
// legt den Timezone-Offset erst in getLocal() drauf - hier wird also NICHT
// verschoben, nur die Epoche von 2000 auf 1970 umgerechnet.
//
// ⚠ OFFEN: verifiziert ist 0x3F bisher nur mit einer HM-Original-ID (0x00AD).
// Ob der rfd auch einem Geraet mit eigener ID (0xFC65) antwortet, muss der
// Hardware-Test zeigen. Es gibt bewusst KEINEN Fallback mehr - bleibt die
// Antwort aus, laeuft die Sonnenkurve auf dem RTC-/Default-Datum weiter
// (siehe setup() im Sketch).

#ifndef _AQUA_TIME_SYNC_H_
#define _AQUA_TIME_SYNC_H_

#include <AskSinPP.h>
#include "AquaTime.h"

namespace aqua {

// Sekunden zwischen Unix-Epoche (1970-01-01) und HomeMatic-Epoche (2000-01-01).
// 30 Jahre a 365 Tage + 7 Schalttage = 10957 Tage.
static const uint32_t kEpoch2000 = 946684800UL;

// Plausibilitaetsfenster fuer einen empfangenen Zeitstempel (Unix-UTC):
// 2023-11-14 .. 2100-01-01. Schuetzt vor Muell-Frames.
static const uint32_t kEpochMin = 1700000000UL;
static const uint32_t kEpochMax = 4102444800UL;

// =====================================================================
// 0x3F-Request an die Zentrale.
// LEN=0x0B (12 Bytes), Flags RPTEN|BIDI|WKMEUP = 0xA2, Payload leer.
// =====================================================================
class TimeRequestMsg : public as::Message {
public:
  void init(uint8_t msgcnt) {
    as::Message::init(0x0B, msgcnt, AS_MESSAGE_TIMESTAMP,
                      as::Message::RPTEN | as::Message::BIDI | as::Message::WKMEUP,
                      0x00, 0x00);
  }
};

// =====================================================================
// Device-Mixin: erweitert ein beliebiges AskSin++-Device um den
// 0x3F-Handler und die Sende-Routine.
//
// Der Adress-Filter (msg.to() == eigene HMID) MUSS vor dem eigenen
// Handler stehen - pollRadio() filtert nur Frames VON uns selbst, nicht
// die an fremde Ziele. Ohne den Check wuerden wir auf Zeit-Antworten
// reagieren, die einem anderen Geraet im Funkraum gelten.
// =====================================================================
template <class BaseDevice>
class TimeSyncDevice : public BaseDevice {
public:
  TimeSyncDevice(const as::DeviceInfo& info, uint16_t addr)
    : BaseDevice(info, addr), clk(0), synced(false) {}
  virtual ~TimeSyncDevice() {}

  // Ziel-Uhr registrieren. Im setup() VOR dem ersten Sync aufrufen.
  void timeSink(AquaTime& t) { clk = &t; }

  // true, sobald mindestens eine gueltige 0x3F-Antwort verarbeitet wurde.
  bool timeSynced() const { return synced; }

  // Einen 0x3F-Request an die gepairte Zentrale schicken.
  // Ohne gepairte CCU (MasterID ungueltig) passiert nichts - ein Request
  // an die Broadcast-Adresse wuerde ohnehin niemand beantworten.
  void requestTime() {
    as::HMID master = this->getMasterID();
    if (master.valid() == false) {
      DPRINTLN(F("viva time: not paired - skip"));
      return;
    }
    as::HMID self;
    this->getDeviceID(self);
    req.init(this->nextcount());
    req.to(master);
    req.from(self);
    // Direkt-Versand statt device.send(): siehe Falle 2 im Kopfkommentar.
    // Kein Retry hier - der TimeSyncAlarm fragt bei ausbleibender Antwort
    // alle 5 min erneut.
    this->radio().write(req, req.burstRequired());
    DPRINTLN(F("viva time: 0x3F request -> CCU"));
  }

  virtual bool process(as::Message& msg) {
    as::HMID self;
    this->getDeviceID(self);

    if (msg.to() == self && msg.type() == AS_MESSAGE_TIMESTAMP) {
      DPRINT(F("viva time resp len=0x")); DHEX(msg.length());
      DPRINT(F(" cmd=0x"));  DHEX(msg.command());
      DPRINT(F(" sub=0x"));  DHEX(msg.subcommand());
      DPRINT(F(" data:"));
      for (uint8_t i = 0; i < msg.datasize(); i++) {
        DPRINT(F(" ")); DHEX(msg.data()[i]);
      }
      DPRINTLN(F(""));

      // Kennung 0x02 + Nutzlastlaenge 0x04 + 4 Byte Sekunden seit 2000 UTC.
      if (msg.command() == 0x02 && msg.subcommand() == 0x04 && msg.datasize() >= 4) {
        uint32_t secs2000 = ((uint32_t)msg.data()[0] << 24)
                          | ((uint32_t)msg.data()[1] << 16)
                          | ((uint32_t)msg.data()[2] <<  8)
                          |  (uint32_t)msg.data()[3];
        uint32_t epoch = secs2000 + kEpoch2000;
        if (epoch >= kEpochMin && epoch < kEpochMax && clk != 0) {
          clk->setEpoch(epoch);      // AquaTime fuehrt UTC - kein TZ-Aufschlag
          synced = true;
          DPRINT(F("viva time synced: utc-epoch=")); DDECLN(epoch);
        }
        else {
          DPRINTLN(F("viva time: implausible - ignored"));
        }
      }
      return true;
    }

    return BaseDevice::process(msg);
  }

private:
  TimeRequestMsg req;
  AquaTime*      clk;
  bool           synced;
};

// =====================================================================
// Sende-Kadenz: Erstversuch 30 s nach Boot (die CCU soll ihren Posteingang
// abgearbeitet haben), bei ausbleibender Antwort Retry alle 5 min, nach
// Erfolg 1x taeglich zur Driftkorrektur.
//
// WICHTIG - warum hier gezaehlt statt direkt seconds2ticks(86400) gesetzt
// wird: Alarm::tick ist ein 24-Bit-Bitfeld (max 16.777.215 Ticks). Der
// Sketch laeuft mit TICKS_PER_SECOND=500, damit ist bei ~9,3 h Schluss.
// Ein seconds2ticks(86400) = 43.200.000 wuerde still ueberlaufen und der
// "taegliche" Sync alle ~5,4 h feuern. Deshalb wird immer im 5-Minuten-
// Raster re-armt (150.000 Ticks, unkritisch) und ueber `slots` gezaehlt.
// =====================================================================
template <class DeviceType>
class TimeSyncAlarm : public as::Alarm {
public:
  enum {
    kFirstSec = 30,     // Erstversuch nach Boot
    kBaseSec  = 300,    // Raster: 5 min
    kSlotsDay = 288     // 288 x 5 min = 24 h
  };

  TimeSyncAlarm(DeviceType& d) : as::Alarm(seconds2ticks(kFirstSec)), sdev(d), slots(0) {}
  virtual ~TimeSyncAlarm() {}

  virtual void trigger(as::AlarmClock& clock) {
    if (slots > 0) {
      slots--;
    }
    else {
      sdev.requestTime();
      // timeSynced() spiegelt hier noch das Ergebnis des VORIGEN Requests -
      // die Antwort auf den gerade abgesetzten kommt erst ein paar ms
      // spaeter ueber pollRadio herein. Folge: nach dem allerersten
      // erfolgreichen Sync wird 5 min spaeter noch genau einmal
      // nachgefragt, danach laeuft der Tagesrhythmus. Bewusst so belassen -
      // die Doppelabfrage bestaetigt den Sync und kostet ein Frame.
      slots = sdev.timeSynced() ? (uint16_t)(kSlotsDay - 1) : (uint16_t)0;
    }
    set(seconds2ticks((uint32_t)kBaseSec));
    clock.add(*this);
  }

private:
  DeviceType& sdev;
  uint16_t    slots;
};

} // namespace aqua

#endif
