# HB-LC-Dim5-VIVA-CV — CCU-Setup

Notizen für die CCU-seitige Einrichtung des Vivarium-Controllers.

## Geräte-Parameter (Geräteeinstellungen-Hauptseite)

| Parameter | Bereich | Default | Bemerkung |
|---|---|---|---|
| `LATITUDE` | -90.0 .. +90.0 ° | 48.2 (Wien) | Breitengrad des simulierten Lebensraums |
| `LONGITUDE` | -180.0 .. +180.0 ° | 16.4 (Wien) | Längengrad |
| `TIMEZONE_HOURS` | -12 .. +14 h | 1 (MEZ) | Timezone-Offset zu UTC, ganze Stunden |
| `CURRENT_TIME` | uint32 Unix-Epoch (UTC) | 0 | **Fallback**, im Normalbetrieb nicht anfassen — siehe unten |

Negative Werte funktionieren (Südhalbkugel-Fische). Auflösung 1 Nachkommastelle, ~11 km Genauigkeit am Äquator — vollkommen ausreichend für Sonnenstand-Berechnung.

## Zeit-Synchronisation

**Hier ist nichts einzurichten.** Das Gerät holt sich Datum und Uhrzeit selbst bei der Zentrale ab — so wie es die eQ-3-Originale auch tun. Kein Programm, kein Datenpunkt, keine Verknüpfung.

### Wie es funktioniert

Die RTC des STM32 driftet (LSE-Quarz ~1,7 s/Tag, LSI-Fallback einige Minuten/Tag). Zur Korrektur schickt das Gerät einen BidCoS-Request vom Typ `0x3F` an die gepairte Zentrale, die mit dem aktuellen Zeitstempel antwortet:

```
Request  (Gerät → CCU):  0B xx A2 3F <wir> <ccu>
Antwort  (CCU → Gerät):  0F xx 80 3F <ccu> <wir> 02 04 31 BD 25 67
                                                  │  │  └─────────┴─ Sekunden seit
                                                  │  │               2000-01-01 UTC, big-endian
                                                  │  └─ Nutzlastlänge 0x04
                                                  └──── Kennung 0x02
```

`0x3F` liegt auf der Protokollebene und steht in keinem Geräte-XML — genau wie ACK oder CONFIG.

**Kadenz:** Erstversuch 30 s nach dem Boot (die CCU soll ihren Posteingang abgearbeitet haben), bei ausbleibender Antwort Retry alle 5 Minuten, nach dem ersten Erfolg noch einmal täglich zur Driftkorrektur. Ist das Gerät nicht angelernt, wird gar nicht erst gesendet.

### Kontrolle im Serial-Monitor

```
viva time: 0x3F request -> CCU
viva time resp len=0x0F cmd=0x02 sub=0x04 data: 31 BD 25 67
viva time synced: utc-epoch=1781164263
```

Bleibt die zweite Zeile aus, antwortet die Zentrale nicht — dann greift der Fallback unten.

### ⚠️ Fallback: `CURRENT_TIME` in Liste 0

Der `0x3F`-Sync ist gegen OpenCCU verifiziert, allerdings mit einer eQ-3-**Original**-Geräte-ID. Ob der `rfd` auch einem Gerät mit **eigener** ID (`0xFC65`) antwortet, ist noch nicht am lebenden Gerät geprüft. Falls nicht, lässt sich die RTC weiterhin über den Listenparameter `CURRENT_TIME` (UTC-Unix-Epoch) stellen — per `putParamset` auf das **Gerät** (Adresse ohne `:0`, das trifft den `dimmer_dev_master`; mit `:0` landet man im leeren Maintenance-Kanal).

Das ist bewusst nur der Notnagel: sobald `0x3F` auf der Hardware bestätigt ist, fliegt der Parameter raus.

### Diagnose

Die Diagnose-Zeile aus dem Sketch zeigt nach dem Sync die korrekte Lokal-Zeit:
```
viva tzH=1 tzMin=60 latD=482 lonD=164 epoch=... raw[20-2B]=...  doy=152 sr=240 ss=1188 now=783 ...
                                                                                       ^^^^^^^
                                                                       Minuten seit Mitternacht (lokal)
```

`now=783` = 13:03 lokal. Wenn das mit der echten Uhrzeit übereinstimmt, läuft die RTC sauber.

## Anlern-Workflow

1. Sketch flashen
2. CCU → Geräte anlernen
3. Config-Button am Gerät 1× kurz drücken → CCU erkennt es als `HB-LC-Dim5-VIVA-CV`
4. Geräte-Einstellungen aufrufen → Lat/Lon/TZ überprüfen, ggf. anpassen für eure Fisch-Herkunftsregion
5. Sun/Moon-Offsets (für Fischherkunfts-Justierung): in denselben Geräte-Einstellungen
6. Fertig — die Uhrzeit stellt sich 30 s später von selbst (siehe oben)

### Kanäle

| Ch | Typ | Funktion |
|---|---|---|
| Ch1 | `DIMMER` | **Tageslicht** — 0..100 % Helligkeits-Master für das gewählte Tagesprofil |
| Ch2 | `DIMMER` | **Mondphasen** — 0..100 % Helligkeits-Master für das Mond-Overlay bei Nacht |
| Ch3 | `HB_PROGRAM` | **Programm** — Dropdown: Neutral / Süßwasser / Meerwasser / Wüste / Jungel |

Logik:
- Ch1 = 0 % → Tageslicht aus, Ch3-Auswahl egal
- Ch1 > 0 % + Ch3 = Süßwasser → Süßwasser-Profil mit Ch1-Helligkeit
- Ch2 > 0 % + Nacht → Mond-Overlay zusätzlich, moduliert mit der aktuellen Mondphase

## Boot-Time Factory-Reset

Falls Pairing-Probleme: Config-Button beim Power-On gedrückt halten → Sketch erkennt das und macht am Ende des Setups einen `sdev.reset()` (EEPROM-Magic löschen + nvic_sys_reset). Beim nächsten Boot ist das Gerät wieder unpaired/firstinit.

Wenn der Button losgelassen wird, bevor das Setup durchgelaufen ist, wird der Reset übersprungen — Schutz gegen Reset-Schleifen.
