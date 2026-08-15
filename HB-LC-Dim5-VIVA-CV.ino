//- -----------------------------------------------------------------------------------------------------------------------
// HB-LC-Dim5-VIVA-CV  -  Vivarium-LED-Controller (Aquarium/Terrarium) mit Tageslicht/Mondzyklus
// Basis: HB-LC-Dim5PWM-CV (pa-pa / stan23, AskSin++)
// ci-test=yes board=bluepill aes=no
//- -----------------------------------------------------------------------------------------------------------------------

#define STORAGEDRIVER at24cX<0x50,128,32>
#define TICKS_PER_SECOND 500UL
// USE_HW_SERIAL aktiv: ermoeglicht DPRINT-Debug auf USART1 (PA9/PA10) UND
// triggert in AskSin++/Device.h die UUID-basierte DeviceID/Serial-Ableitung
// aus der STM32-Hardware-UUID (0x1FFFF7E8). Ohne dieses Define waere die
// Adresse {0,0,0} und das Geraet nicht anlernbar.
// WICHTIG: PA9 wird gleichzeitig als WW-PWM-Pin genutzt (DIMMER4_PIN). Diese
// Konstellation gilt laut alter Erfahrung als kritisch (USART1_TX vs. PWM),
// laeuft in der aktuellen STM32duino-Maple-Version aber stabil.
#define USE_HW_SERIAL


// TFT abschaltbar fuer STM32F103C8 (64Kb)
// auskommentieren, wenn das Display nicht initialisiert werden soll
//#define USE_TFT

#include <SPI.h>
#include <Wire.h>
#include <EEPROM.h>
#include <OneWireSTM.h>
#include <AskSinPP.h>
#include <Register.h>
#include <libmaple/iwdg.h>

#include <Dimmer.h>
#include <Sensors.h>
#include <sensors/Ds18b20.h>

#include "AquaTime.h"
#include "AquaSun.h"
#include "AquaMoon.h"
#include "AquaList0.h"
#include "AquaTimeSync.h"
#include "AquaDimmerControl.h"
#include "AquaOutput.h"

#ifdef USE_TFT
#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>
#endif

// Geodaten kommen aus List0 (siehe AquaList0.h) und sind im maint_ch_master
// (Wartungskanal) in der CCU-WebUI editierbar - genauso wie der HmIP-FROLL
// seine "Wohnort - Laengengrad/Breitengrad"-Parameter rendert.

// ===== Pin-Belegung (Hardware bleibt unveraendert ggue. HB-LC-Dim5PWM-CV) =====
#define LED_PIN           LED_BUILTIN
#define CONFIG_BUTTON_PIN PB12

#define CC1101_CS         PA4
#define CC1101_GDO0       PB0

#define ONE_WIRE_PIN      PB5


#define DIMMER1_PIN       PB1    // R
#define DIMMER2_PIN       PA3    // G
#define DIMMER3_PIN       PA2    // B
#define DIMMER4_PIN       PA9    // WW
#define DIMMER5_PIN       PA8    // KW

// Encoder-Pins (PB15/13/14, PB10/9/8) sind hardwareseitig auf dem Board
// vorgesehen, werden aber von der aktuellen Firmware nicht genutzt
// (Sun-/Moon-Offset kommen via CCU-WebUI in den Geraete-Einstellungen).

// ===== ST7735 1.8" TFT (geteilter SPI1-Bus mit CC1101, eigener CS/DC/RST) =====
#define TFT_CS            PA1
#define TFT_DC            PA0
#define TFT_RST           PA10

// Dummy-Pin fuer DimmerControl-PWM-Init aller 5 Channels (echte LED-Pins
// werden von AquaOutput direkt geschrieben).
#define DUMMY_PIN         PA11

#define PEERS_PER_CHANNEL 8

using namespace as;

// ===== Geraete-Metadaten =====
const struct DeviceInfo PROGMEM devinfo = {
    {0x00,0x00,0x00},       // Device ID (wird aus STM32-UUID abgeleitet)
    "0000000000",           // Device Serial (dito)
    {0xFC,0x65},            // Device Model: HB-LC-Dim5-VIVA-CV (Modell-ID
                            //   vom Vorgaenger HB-LC-Aqua5PWM-CV uebernommen)
    0x10,                   // Firmware Version (high nibble = major, low = minor)
                            //   0x10 = v1.0 (initial release 2026-05-19)
    as::DeviceType::Dimmer, // Device Type
    {0x01,0x00}             // Info Bytes
};

// ===== AskSin++ Setup =====
// 3 Kanaele:
//   Ch1 = Tageslicht-Master (Dimmer 0..100% fuer Tagesprofil-Helligkeit)
//   Ch2 = Mondphasen-Master (Dimmer 0..100% fuer Mond-Overlay)
//   Ch3 = Programm-Selector (Option: Neutral/Suessw./Meerw./Wueste/Jungel)
typedef LibSPI<CC1101_CS> RadioSPI;
typedef AskSin<StatusLed<LED_BUILTIN>,NoBattery,Radio<RadioSPI,CC1101_GDO0> > HalType;
typedef DimmerChannel<HalType,PEERS_PER_CHANNEL,Aqua5PWMList0> ChannelType;
typedef DimmerDevice<HalType,ChannelType,3,1,Aqua5PWMList0> DimmerBase;
// TimeSyncDevice haengt den 0x3F-Handler (Zeitabfrage bei der Zentrale) vor
// die Standard-process()-Kette. Alles andere - Channels, DimmerControl-
// Anbindung (channelCount/virtualCount/dimmerChannel) - erbt unveraendert.
typedef aqua::TimeSyncDevice<DimmerBase> DimmerType;

HalType hal;
DimmerType sdev(devinfo,0x20);
// AquaDimmerControl ersetzt DimmerControl: ueberschreibt updatePhysical()
// damit LEVEL_REAL nicht stumpf der Slider-Wert ist, sondern die tatsaechliche
// Profil-Helligkeit nach Tagesphasen-Modulation (siehe AquaDimmerControl.h).
typedef aqua::AquaDimmerControl<HalType,DimmerType,PWM16<> > ControlType;
ControlType control(sdev);
ConfigButton<DimmerType> cfgBtn(sdev);

// Interne Buttons fuer die 3 Channels (peer-link Targets via Config-Button)
InternalButton<DimmerType> btn1(sdev, 1);
InternalButton<DimmerType> btn2(sdev, 2);
InternalButton<DimmerType> btn3(sdev, 3);

// ===== Temperatursensor (unveraendert) =====
class TempSens : public Alarm {
  Ds18b20  temp;
  OneWire  ow;
  bool     measure;
public:
  TempSens () : Alarm(0), ow(ONE_WIRE_PIN), measure(false) {}
  virtual ~TempSens () {}

  void init () {
    Ds18b20::init(ow, &temp, 1);
    if( temp.present()==true ) {
      set(seconds2ticks(15));
      sysclock.add(*this);
    }
  }

  virtual void trigger (AlarmClock& clock) {
    if( measure == false ) {
      temp.convert();
      set(millis2ticks(800));
    }
    else {
      temp.read();
      DPRINT("Temp: ");DDECLN(temp.temperature());
      control.setTemperature(temp.temperature());
      set(seconds2ticks(60));
    }
    measure = !measure;
    clock.add(*this);
  }
};
TempSens tempsensor;

// ===== RTC + Sonnen-Berechnung + PWM-Output =====
aqua::AquaTime aquaTime;
aqua::AquaOutput<DimmerType,ControlType> aquaOutput(sdev, control,
    DIMMER1_PIN, DIMMER2_PIN, DIMMER3_PIN, DIMMER4_PIN, DIMMER5_PIN, aquaTime);

// ===== Zeit-Sync: das Geraet fragt die Uhrzeit selbst bei der CCU ab =====
// Erstversuch 30 s nach Boot, Retry alle 5 min, nach Erfolg 1x taeglich.
// Details + die zwei Protokoll-Fallen stehen in AquaTimeSync.h.
aqua::TimeSyncAlarm<DimmerType> timeSync(sdev);

// ===== TFT-Display =====
#ifdef USE_TFT
Adafruit_ST7735 tft = Adafruit_ST7735(TFT_CS, TFT_DC, TFT_RST);
#endif

// Farb-Konstanten (RGB565)
#define COL_BG       0x0000
#define COL_FG       0xFFFF
#define COL_DIM      0x52AA
#define COL_SUN      0xFD20
#define COL_MOON     0xC618
#define COL_R        0xF800
#define COL_G        0x07E0
#define COL_B        0x001F
#define COL_WW       0xFE60
#define COL_KW       0xC7FF

#ifdef USE_TFT
class DisplayUpdater : public Alarm {
public:
  DisplayUpdater() : Alarm(seconds2ticks(1)) {}
  virtual ~DisplayUpdater() {}

  virtual void trigger(AlarmClock& clock) {
    redraw();
    set(seconds2ticks(1));
    clock.add(*this);
  }

  // Vollstaendiger Neuaufbau (beim Start)
  void layout() {
    tft.fillScreen(COL_BG);
    tft.setTextColor(COL_FG, COL_BG);
    tft.setTextSize(1);
    tft.setCursor(2, 2);
    tft.print("Dim5-VIVA");
    tft.setTextColor(COL_DIM, COL_BG);
    tft.setCursor(80, 2);
    tft.print("FC65");
  }

  // Hilfsfunktion: zweistellig drucken (vermeidet snprintf -> spart Flash)
  static void print2(Adafruit_ST7735& d, uint8_t v) {
    if (v < 10) d.print('0');
    d.print(v);
  }

  // Live-Werte
  void redraw() {
    // Aktuelle Levels der 3 Kanaele auslesen (Ch1 Tageslicht, Ch2 Mond, Ch3 Programm)
    uint8_t levels[3];
    for (uint8_t i = 0; i < 3; i++) {
      levels[i] = sdev.channel(i + 1).status();   // 0..200
    }
    // Sun/Moon Offsets aus den Geraete-Einstellungen (List0)
    int16_t sunOff  = sdev.getList0().sunOffsetMin();    // -100..+100 min
    int16_t moonOff = sdev.getList0().moonOffsetDays();  //  -10..+10 d

    // ---- Header rechts: Uhrzeit ----
    tm_t now;
    aquaTime.getLocal(now);
    tft.setTextColor(COL_FG, COL_BG);
    tft.setCursor(124, 2);
    print2(tft, now.hour); tft.print(':'); print2(tft, now.minute);

    tft.fillRect(0, 14, tft.width(), 1, COL_DIM);

    // ---- Sonnenblock ----
    tft.setTextColor(COL_SUN, COL_BG);
    tft.setCursor(2, 20);
    tft.print("Sonne ");
    tft.setTextColor(COL_FG, COL_BG);
    tft.print(sunOff >= 0 ? "+" : "");
    tft.print(sunOff);
    tft.print(" min   ");

    // ---- Mondblock ----
    tft.setTextColor(COL_MOON, COL_BG);
    tft.setCursor(2, 32);
    tft.print("Mond  ");
    tft.setTextColor(COL_FG, COL_BG);
    tft.print(moonOff >= 0 ? "+" : "");
    tft.print(moonOff);
    tft.print(" d     ");

    // ---- Sonnenauf/-untergang (aus Geodaten in List0) ----
    Aqua5PWMList0 geo = sdev.getList0();
    float lat  = geo.latitude();
    float lon  = geo.longitude();
    uint16_t doy = aquaTime.dayOfYearLocal();
    int16_t sr = aqua::calcSunLocalMin(doy, lat, lon, true,  aquaTime.timezoneMinutes());
    int16_t ss = aqua::calcSunLocalMin(doy, lat, lon, false, aquaTime.timezoneMinutes());
    tft.setTextColor(COL_SUN, COL_BG);
    tft.setCursor(2, 46);
    tft.print("SR ");
    tft.setTextColor(COL_FG, COL_BG);
    if (sr >= 0) { print2(tft, sr / 60); tft.print(':'); print2(tft, sr % 60); } else tft.print("--:--");
    tft.setTextColor(COL_SUN, COL_BG);
    tft.print(" SS ");
    tft.setTextColor(COL_FG, COL_BG);
    if (ss >= 0) { print2(tft, ss / 60); tft.print(':'); print2(tft, ss % 60); } else tft.print("--:--");

    // ---- Kanal-Balken (Tageslicht / Mond / Programm) ----
    const uint16_t cols[3] = {COL_SUN, COL_MOON, COL_FG};
    const char*    labels[3] = {"Tag","Mnd","Prg"};
    uint8_t y0 = 62;
    uint8_t bh = 44;      // Hoehe eines Balkens (etwas reduziert wegen SR/SS-Zeile)
    uint8_t bw = 30;      // Breite eines Balkens (breiter weil nur 3)
    uint8_t gap = 8;
    uint8_t x = 8;
    for (uint8_t i = 0; i < 3; i++) {
      uint8_t h = (uint8_t)((uint16_t)levels[i] * bh / 200);   // 0..bh px
      // Balken-Hintergrund loeschen
      tft.fillRect(x, y0, bw, bh, COL_BG);
      tft.drawRect(x, y0, bw, bh, COL_DIM);
      // Balken (mindestens 1 Pixel, vermeidet uint8_t-Underflow bei h=0)
      if (h > 0) {
        tft.fillRect(x + 1, y0 + bh - h + 1, bw - 2, h - 1, cols[i]);
      }
      // Label
      tft.setTextColor(cols[i], COL_BG);
      tft.setCursor(x + bw/2 - 3, y0 + bh + 2);
      tft.print(labels[i]);
      x += bw + gap;
    }
  }
};
DisplayUpdater display;
#endif

// ===== Setup =====
void setup () {
  // ===== Boot-time Factory-Reset =====
  // Wenn der Config-Button beim Power-On/Reset bereits gedrueckt ist, fuehren
  // wir nach dem regulaeren Setup einen sdev.reset() durch. Das hilft wenn
  // das Geraet in einer Retry-Storm-Schleife haengt (CCU hat es geloescht,
  // Watchdog reset alle paar Sekunden -> Button regulaer nicht zu druecken).
  // User-Workflow: Button gedrueckt halten, dann Reset/Power-On.
  pinMode(CONFIG_BUTTON_PIN, INPUT_PULLUP);
  delay(20);
  bool bootResetRequested = (digitalRead(CONFIG_BUTTON_PIN) == LOW);

  delay(5000);
  DINIT(57600,ASKSIN_PLUS_PLUS_IDENTIFIER);
  if (bootResetRequested) {
    DPRINTLN(F("[boot] CONFIG button held -> factory-reset after init"));
  }
  Wire.begin();

  // RTC starten. Wenn noch nicht gesetzt (Cold-Start ohne VBAT-Backup oder
  // ohne LSE-Quarz auf der Bluepill), legen wir ein Default-Datum ab, damit
  // die Sonnen-Berechnung sinnvolle Werte liefert, bis CCU einen Resync schickt.
  aquaTime.init();
  // TZ-Default direkt aus List0 holen. Bei first init ist das EEPROM noch
  // nicht initialisiert; fallback auf 60 (MEZ).
  {
    int16_t tz = sdev.getList0().timezoneMinutes();
    if (tz < -720 || tz > 720) tz = 60;
    aquaTime.setTimezoneMinutes(tz);
  }
  if (!aquaTime.isValid()) {
    aquaTime.setUTC(2026, 6, 1, 11, 0, 0);   // 01.06.2026 13:00 MESZ (~12:00 MEZ)
  }

 #ifdef USE_TFT
  // TFT initialisieren - VOR control.init(), damit der SPI-Bus eingerichtet ist.
  pinMode(TFT_RST, OUTPUT);
  digitalWrite(TFT_RST, HIGH);
  pinMode(TFT_CS,  OUTPUT);
  digitalWrite(TFT_CS,  HIGH);
  pinMode(TFT_DC,  OUTPUT);
  digitalWrite(TFT_DC,  HIGH);
  digitalWrite(TFT_RST, LOW);
  delay(20);
  digitalWrite(TFT_RST, HIGH);
  delay(150);

  DPRINTLN(F("[setup] tft init..."));
  tft.initR(INITR_BLACKTAB);
  tft.setRotation(1);            // Querformat 160x128
  tft.fillScreen(COL_BG);
  display.layout();
  DPRINTLN(F("[setup] tft ok"));
#endif

  // DimmerControl bekommt fuer alle 3 Channels den Dummy-Pin - die Channel-Levels
  // bleiben so reine "Schalter"-Werte, die echten PWM-Pins werden von AquaOutput
  // angesteuert (Programm-Logik mit Sonnenstand/Mondphase, siehe AquaOutput.h).
  bool first = control.init(hal, DUMMY_PIN, DUMMY_PIN, DUMMY_PIN);

  aquaOutput.init();

  buttonISR(cfgBtn, CONFIG_BUTTON_PIN);

  if (first == true) {
    DimmerList3 l3(0);

    sdev.channel(1).peer(btn1.peer());
    l3 = sdev.channel(1).getList3(btn1.peer());
    l3.lg().actionType(AS_CM_ACTIONTYPE_INACTIVE);

    sdev.channel(2).peer(btn2.peer());
    l3 = sdev.channel(2).getList3(btn2.peer());
    l3.lg().actionType(AS_CM_ACTIONTYPE_INACTIVE);

    sdev.channel(3).peer(btn3.peer());
    l3 = sdev.channel(3).getList3(btn3.peer());
    l3.lg().actionType(AS_CM_ACTIONTYPE_INACTIVE);
  }

  tempsensor.init();
  sdev.initDone();
  sdev.led().invert(true);

  // Zeit-Sync scharfschalten. timeSink() MUSS vor dem ersten Alarm-Trigger
  // stehen, sonst laeuft die 0x3F-Antwort ins Leere. Erstversuch nach 30 s -
  // bis dahin faehrt die Sonnenkurve auf dem RTC-/Default-Datum von oben.
  sdev.timeSink(aquaTime);
  sysclock.add(timeSync);

#ifdef USE_TFT
  // Display-Update-Loop starten (1 Hz)
  display.set(seconds2ticks(1));
  sysclock.add(display);
#endif

  DDEVINFO(sdev);
  DPRINTLN(F("[setup] done"));

  // Wenn der Config-Button beim Boot gedrueckt war, JETZT nochmal nachpruefen
  // ob er immer noch gehalten wird. Falls ja: Factory-Reset ausloesen
  // (sdev.reset() loescht das EEPROM-Magic + nvic_sys_reset).
  // Diese zweite Pruefung verhindert eine Reset-Schleife: sobald der User
  // den Button losgelassen hat, gibt es keinen Reset mehr.
  if (bootResetRequested) {
    pinMode(CONFIG_BUTTON_PIN, INPUT_PULLUP);
    delay(50);
    bool stillHeld = (digitalRead(CONFIG_BUTTON_PIN) == LOW);
    if (stillHeld) {
      DPRINTLN(F("[boot] confirmed -> sdev.reset() now"));
      delay(50);  // UART-FIFO leeren bevor wir abreissen
      sdev.reset();
    } else {
      DPRINTLN(F("[boot] button released during setup - skip reset"));
    }
  }

  // Independent Watchdog: ERST jetzt aktivieren (nach komplettem Setup),
  // damit ein langes first-init (defaults() ins AT24C-EEPROM) nicht in eine
  // Reset-Schleife laeuft. iwdg_feed() in loop() muss min. alle 8s erfolgen.
  iwdg_init(IWDG_PRE_256, 1250);
}

// ===== Hauptschleife =====
void loop () {
  iwdg_feed();   // Watchdog beruhigen - bei Hang ohne loop()-Durchlauf >8s -> Reset

  bool worked = hal.runready();
  bool poll   = sdev.pollRadio();
  if (worked == false && poll == false) {
//    hal.activity.savePower<Idle<true> >(hal);
  }
}
