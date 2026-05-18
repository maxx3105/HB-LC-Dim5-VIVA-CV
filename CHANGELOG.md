# HB-LC-Dim5-VIVA-CV — Changelog

## v1.0 (2026-05-18) — erster funktionsfähiger Release

**Gerät:** Vivarium-Controller für Aquarium/Terrarium (vormals HB-LC-Aqua5PWM-CV).
**Modell-ID:** 0xFC65 (BidCos-RF)
**Firmware:** 0x10 in DeviceInfo
**XML:** `<device version="1">`

### Funktionsumfang

- **5 Profile-Channels** (Süßwasser / Meerwasser / Wüste / Jungel / Mondlicht), Max-Vote-Auswahl, slider-cap als Master-Helligkeit.
- **4 Tageslicht-Profile** (`AquaProfiles.h`) mit ColorPoints sunrise/noon/sunset, lineare Interpolation über Dawn-Morning-Noon-Evening-Dusk-Phasen.
- **Mondlicht-Overlay** bei PHASE_NIGHT — Helligkeit moduliert über synodische Mondphase (29.530588 Tage).
- **Astronomische Sun-Berechnung** via Almanac-1990 (`AquaSun.h`), korrekt für jede Lat/Lon-Position weltweit (inkl. Südhalbkugel-Aquaristik).
- **RTC** auf STM32 LSE (32.768 kHz-Quarz, ~1.7 s Drift/Tag).
- **CCU-Zeit-Resync** über ReGaHss-Skript, einmal täglich, via XmlRpc `putParamset` auf das `dimmer_dev_master` (Adresse: `<SERIAL>` ohne `:0`).
- **LEVEL_REAL-Feedback** zeigt tatsächliche aktuelle Helligkeit pro Channel (Slider × Phase-Faktor) statt Slider-Echo.
- **Boot-time Factory-Reset** via Config-Button: Halten beim Power-On + Loslassen am Setup-Ende → `sdev.reset()`. Double-Check verhindert Reset-Loop bei klemmendem NC-Button.
- **IWDG-Watchdog** ~8 s Timeout, `iwdg_feed()` in `loop()`.

### Geräte-Einstellungen (dimmer_dev_master / List0)

| Parameter | Bereich | Default | EEPROM-Idx |
|---|---|---|---|
| LATITUDE | -90.0..+90.0 ° | 48.2 (Wien) | 0x20-0x21 |
| LONGITUDE | -180.0..+180.0 ° | 16.4 (Wien) | 0x22-0x23 |
| TIMEZONE_HOURS | -12.0..+14.0 h | 1.0 (MEZ) | 0x24-0x25 |
| SUN_OFFSET_MIN | -100.0..+100.0 min | 0.0 | 0x26 |
| MOON_OFFSET_DAYS | -10.0..+10.0 d | 0.0 | 0x27 |
| CURRENT_TIME | UTC Unix-Epoch | 0 | 0x28-0x2B |

### Bekannte Quirks (im Memory dokumentiert)

- HM-Conversion-Formel: `device = (param + offset) × factor` (offset wird **addiert**, nicht subtrahiert) — siehe `feedback_hm_conversion_offset.md`.
- ReGaHss `system.Date("%s")` liefert UTC-Epoch, `%Y-%m-%d %H:%M:%S` liefert CCU-Lokalzeit ohne TZ-Suffix — siehe `feedback_hm_ccu_date_format.md`.
- XmlRpc `putParamset` auf dev_master: Adresse OHNE `:0` (sonst Channel-0 MAINTENANCE-Master, der leer ist) — siehe `feedback_hm_xmlrpc_address_format.md`.
- STM32 PA9 = USART1_TX wenn `USE_HW_SERIAL` aktiv → WW-PWM-Pin nicht beschreiben — siehe `feedback_stm32_pa9_usart_pwm.md`.

### Hardware-Notes

- **MCP1703A 3.3V-Regler** auf der Bluepill akzeptiert max 16V Input. Aquarien-Setup mit 24V-Netzteil → Regler überhitzt → Brown-out-Reset alle 1-2 min. Lösung: Buck-Converter 24V→5V vor den MCP1703A schalten (z.B. Mini-360, LM2596, MP1584).
- **Config-Button NO (Schließer)** verlöten, NICHT NC (Öffner) — sonst dauerhaft LOW → Boot-Reset bei jedem Power-On.

### Hardware-PWM-Pins

| Channel | Pin | Bemerkung |
|---|---|---|
| R | PB1 | OK |
| G | PA3 | OK |
| B | PA2 | OK |
| WW | PA9 | **deaktiviert** (USART1_TX-Konflikt) |
| KW | PA8 | OK |

---

**Hinweis:** Dieser Folder `HB-LC-Dim5-VIVA-CV-v1.0/` ist ein **eingefrorener Snapshot** der v1.0-Release.
Die Weiterentwicklung (v1.1+) erfolgt im Hauptordner `HB-LC-Dim5-VIVA-CV/`.
