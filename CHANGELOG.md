# HB-LC-Dim5-VIVA-CV — Changelog

## v1.0 (2026-05-19) — initialer Release

**Gerät:** Vivarium-Controller für Aquarium/Terrarium auf STM32 Bluepill.
**Modell-ID:** `0xFC65` (BidCos-RF)
**Firmware-Version:** `0x10`
**XML device-version:** `2`

### Channel-Layout

| Ch | Funktion | Type |
|---|---|---|
| Ch1 | **Tageslicht-Master** — Helligkeit-Cap für das gewählte Tagesprofil | `DIMMER` |
| Ch2 | **Mondphasen-Master** — Helligkeit-Cap für das Mond-Overlay bei Nacht | `DIMMER` |
| Ch3 | **Programm-Selector** — Dropdown Neutral / Süßwasser / Meerwasser / Wüste / Jungel | `HB_PROGRAM` |

### Features

- **5 Tageslicht-Profile** (Neutral / Süßwasser / Meerwasser / Wüste / Jungel) mit eigenen ColorPoints für Sunrise / Noon / Sunset, lineare Interpolation über Dawn-Morning-Noon-Evening-Dusk-Phasen.
- **Mondlicht-Overlay** bei `PHASE_NIGHT` — Helligkeit moduliert über synodische Mondphase (29.530588 Tage).
- **Astronomische Sun-Berechnung** via Almanac-1990 (`AquaSun.h`), korrekt für jede Lat/Lon-Position weltweit (inkl. Südhalbkugel).
- **RTC** auf STM32 LSE (32.768 kHz-Quarz, ~1.7 s Drift/Tag), LSI-Fallback ohne bestückten Y2.
- **Autarker Zeit-Resync** über BidCoS-Typ `0x3F` (`AquaTimeSync.h`) — das Gerät fragt Datum/Uhrzeit selbst bei der Zentrale ab, ohne Datenpunkt und ohne CCU-Programm. Kadenz: 30 s nach Boot → Retry alle 5 min → nach Erfolg 1× täglich. Ohne gepairte Zentrale wird nicht gesendet.
- **LEVEL_REAL-Feedback** zeigt tatsächliche aktuelle Helligkeit pro Channel (Slider × Phase-Faktor) statt Slider-Echo.
- **Custom Channel-Typ `HB_PROGRAM`** statt der hartcodierten eQ-3-RGBW_AUTOMATIC-Liste — eigener WebUI-Renderer (siehe [JP-HB-Devices-addon](https://github.com/maxx3105/JP-HB-Devices-addon)).
- **5 PWM-Kanäle** (R/G/B/WW/KW) für volle Lichtsteuerung — getrennte Warmweiß- und Kaltweiß-Steuerung pro Tagesphase.
- **Boot-time Factory-Reset** via Config-Button-Halten beim Power-On.
- **IWDG-Watchdog** mit ~8 s Timeout.

### Geräte-Einstellungen (List 0 / dimmer_dev_master)

| Parameter | Bereich | Default | EEPROM-Idx |
|---|---|---|---|
| LATITUDE | -90.0..+90.0 ° | 48.2 (Wien) | 0x20-0x21 |
| LONGITUDE | -180.0..+180.0 ° | 16.4 (Wien) | 0x22-0x23 |
| TIMEZONE_HOURS | -12.0..+14.0 h | 1.0 (MEZ) | 0x24-0x25 |
| SUN_OFFSET_MIN | -100.0..+100.0 min | 0.0 | 0x26 |
| MOON_OFFSET_DAYS | -10.0..+10.0 d | 0.0 | 0x27 |
| CURRENT_TIME | UTC Unix-Epoch | 0 | 0x28-0x2B |

`CURRENT_TIME` ist nur der **Fallback**, falls die `0x3F`-Abfrage unbeantwortet bleibt — im Normalbetrieb nicht anfassen.

### Hardware-PWM-Pins

| Channel | Pin | Bemerkung |
|---|---|---|
| R | PB1 | TIM3 |
| G | PA3 | TIM2 |
| B | PA2 | TIM2 |
| WW | PA9 | TIM1 — geteilt mit USART1_TX, in der aktuellen STM32duino-Maple-Version unkritisch |
| KW | PA8 | TIM1 |

### Hardware-Hinweise

- **MCP1703A 3.3V-Regler** auf der Bluepill akzeptiert max 16V Input. Bei 24V-Aquariumnetzteil → Buck-Converter (Mini-360, LM2596, MP1584) vorschalten.
- **Config-Button NO (Schließer)** verlöten, NICHT NC (Öffner).
- **DS18B20** an `ONE_WIRE_PIN` für Temperatur-Schutz (OVERTEMP_LEVEL / REDUCE_LEVEL via Master-Konfig).
