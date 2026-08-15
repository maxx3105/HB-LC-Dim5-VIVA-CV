# HB-LC-Dim5-VIVA-CV

[![License: CC BY-NC-SA 4.0](https://img.shields.io/badge/License-CC%20BY--NC--SA%204.0-lightgrey.svg)](https://creativecommons.org/licenses/by-nc-sa/4.0/)

AskSin++-basierter **Vivarium-Controller** für Aquarium/Terrarium-Tageslicht- und Mondzyklus-Simulation mit 5 PWM-Kanälen (R/G/B/WW/KW) auf STM32 Bluepill (Modell `0xFC65`).

Das zugehörige CCU-Addon ist [JP-HB-Devices-addon](https://github.com/maxx3105/JP-HB-Devices-addon) — dort liegen Geräte-XML, Bild und der `HB_PROGRAM`-Renderer.

> Das frühere `HB-AddOn` wird seit 31.07.2026 nicht mehr weiterentwickelt. Wer es noch installiert hat, muss es **vor** der Installation des JP-Addons deinstallieren — beide patchen dieselben CCU-Dateien.

Basiert auf [AskSin++](https://github.com/pa-pa/AskSinPP) und nutzt den HB-LC-Dim5PWM-CV-Sketch von [pa-pa / stan23](https://github.com/pa-pa/STM32Dimmer) als Hardware-Grundlage.

---

## Features

- **Astronomische Sonnenstand-Berechnung** für beliebige Lat/Lon-Position (Almanac-1990)
- **Synodische Mondphase** als Helligkeits-Modulator für Nacht-Overlay
- **5 vordefinierte Biotop-Profile:** Neutral, Süßwasser, Meerwasser, Wüste, Jungel — jeweils mit eigenen ColorPoints für Sunrise/Noon/Sunset
- **CCU-Sicht** als 3-Kanal-Gerät:
  - Ch1 `DIMMER` – Tageslicht-Master (Helligkeits-Cap fürs Tagesprofil)
  - Ch2 `DIMMER` – Mondphasen-Master (Helligkeits-Cap fürs Mond-Overlay)
  - Ch3 `HB_PROGRAM` – Programm-Selector (Dropdown der 5 Profile)
- **Autarke Zeit-Synchronisation** — das Gerät fragt Datum/Uhrzeit selbst bei der Zentrale ab (BidCoS-Typ `0x3F`). Kein Datenpunkt, kein CCU-Programm, keine Verknüpfung.
- **RTC** auf LSE-Quarz (~1.7 s Drift/Tag) sofern Y2 bestückt ist, sonst LSI-Fallback (mehrere Minuten Drift/Tag) — beides fängt der tägliche Resync ab
- **LEVEL_REAL-Feedback** zeigt die effektive Helligkeit nach Tagesphasen-Modulation
- **Temperatur-Schutz** (DS18B20 + OVERTEMP/REDUCE-Logik via Master-Konfig)

---

## Hardware

### Mikrocontroller

STM32F103C8T6 BluePill (kompatibel zur Pin-Belegung der bestehenden HB-LC-Dim5PWM-CV-Hardware von [pa-pa/STM32Dimmer](https://github.com/pa-pa/STM32Dimmer)).

### Funkmodul

CC1101 868 MHz auf SPI1.

### PWM-Pins

| Pin | Funktion |
|---|---|
| `PB1` | R (Rot) |
| `PA3` | G (Grün) |
| `PA2` | B (Blau) |
| `PA9` | WW (Warmweiß) |
| `PA8` | KW (Kaltweiß) |

### Peripherie

| Pin | Funktion |
|---|---|
| `PA4` | CC1101 CS |
| `PB0` | CC1101 GDO0 |
| `PB12` | Config-Button |
| `ONE_WIRE_PIN` | DS18B20 Temperatursensor |
| `LED_BUILTIN` | Status-LED |
| optional `PA5/PA6/PA7` | ST7735 TFT (SPI1, falls `USE_TFT` definiert) |

### Stromversorgung

24V-Aquariennetzteil → Buck-Converter (Mini-360 / LM2596 / MP1584) → 5V → Bluepill-MCP1703A → 3.3V.

---

## Verwendung in der CCU

1. **Addon installieren:** [JP-HB-Devices-addon-Release](https://github.com/maxx3105/JP-HB-Devices-addon/releases/latest) auf der CCU einspielen
2. **Anlernmodus** an der CCU starten
3. **Config-Button** am Gerät kurz drücken → Gerät wird gefunden
4. Es erscheint als `HB-LC-Dim5-VIVA-CV` mit 3 Steuer-Kanälen + 1 Maintenance-Kanal
5. **Geo-Setup:** Geräte-Konfiguration → LATITUDE/LONGITUDE/TIMEZONE_HOURS für deinen Standort eintragen

Mehr ist nicht nötig — die Uhrzeit holt sich das Gerät ab dann selbst (30 s nach dem Boot, danach täglich). Details in [CCU-SETUP.md](CCU-SETUP.md).

### Tagesablauf einstellen

- Ch1-Slider hochziehen → Tageslicht aktiv mit gewähltem Profil
- Ch3-Dropdown → Profil wechseln
- Ch2-Slider hochziehen → Mondlicht-Overlay bei Nacht aktivieren

---

## Build

Arduino IDE oder `arduino-cli` mit Board `stm32duino:STM32F1:genericSTM32F103C` (Maple-Kern).

Benötigte Bibliotheken:
- [AskSin++](https://github.com/pa-pa/AskSinPP) ≥ 5.0.3
- `EnableInterrupt`
- `OneWireSTM`
- optional `Adafruit_ST7735` (TFT-Anzeige)

---

## Status

Funktional fertig. Auf Hardware verifiziert:
- 5 Profile mit ColorPoint-Interpolation über den Tag ✓
- Sonnen-/Mondstand korrekt für beliebige Geokoordinaten ✓
- CCU-Bedienung über 3 Kanäle inkl. Programm-Dropdown ✓
- LEVEL_REAL zeigt Tagesphasen-modulierte Helligkeit ✓
- DS18B20-Übertemperatur-Schutz ✓
- WW/KW-getrennte Steuerung pro Tagesphase ✓

Noch offen:
- ⚠️ Der **`0x3F`-Zeitsync** ist kompiliert, aber noch nicht am lebenden Gerät gegengeprüft. Das Protokoll ist gegen OpenCCU verifiziert — allerdings mit einer eQ-3-Original-Geräte-ID. Ob der `rfd` auch einem Gerät mit eigener ID (`0xFC65`) antwortet, muss der erste Hardware-Lauf zeigen. Bis dahin bleibt `CURRENT_TIME` als Fallback in Liste 0 erhalten.
- Flash steht bei **94 %** (61.980 / 65.536 Bytes) — die TFT-Anzeige (`USE_TFT`) passt damit nicht zusätzlich hinein.

---

## Lizenz

[Creative Commons BY-NC-SA 4.0](https://creativecommons.org/licenses/by-nc-sa/4.0/)
