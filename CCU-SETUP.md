# HB-LC-Dim5-VIVA-CV — CCU-Setup

Notizen für die CCU-seitige Einrichtung des Vivarium-Controllers.

## Geräte-Parameter (Geräteeinstellungen-Hauptseite)

| Parameter | Bereich | Default | Bemerkung |
|---|---|---|---|
| `LATITUDE` | -90.0 .. +90.0 ° | 48.2 (Wien) | Breitengrad des simulierten Lebensraums |
| `LONGITUDE` | -180.0 .. +180.0 ° | 16.4 (Wien) | Längengrad |
| `TIMEZONE_HOURS` | -12 .. +14 h | 1 (MEZ) | Timezone-Offset zu UTC, ganze Stunden |
| `CURRENT_TIME` | uint32 Unix-Epoch (UTC) | 0 | Wird vom CCU-Skript täglich gesetzt — siehe unten |

Negative Werte funktionieren (Südhalbkugel-Fische). Auflösung 1 Nachkommastelle, ~11 km Genauigkeit am Äquator — vollkommen ausreichend für Sonnenstand-Berechnung.

## Zeit-Resync via CCU-Programm

Die RTC des STM32 (LSI-Oszillator) driftet wenige Minuten pro Tag. Damit der Sonnenstand langfristig stimmt, sollte die CCU einmal täglich die aktuelle UTC-Zeit an das Gerät schicken.

### Setup-Schritte

1. **Geräte-Adresse rausfinden**: WebUI → Einstellungen → Geräte → Vivarium-Controller → Seriennummer notieren (z.B. `0000123456` → `JEQ0123456` als Geräte-Address-String).
2. **Programm anlegen**: WebUI → Programme und Verknüpfungen → "Neu" → Name "Vivarium Zeit-Sync"
3. **Trigger**: Zeitmodul → "Zur Uhrzeit" → täglich, z.B. 03:00:00
4. **Aktion**: "Skript" → Code unten einfügen (mit angepasster Serial)
5. **Speichern**

### Skript-Code (ReGaHss)

```rega
! Vivarium-Controller Zeit-Sync
! Schickt die aktuelle UTC-Zeit als Unix-Epoch an den Sketch.
! Geraet erkennt den Wertewechsel und aktualisiert die RTC.

string sDevice = "JEQ0123456";  ! <- HIER eigene Serial eintragen
integer iEpoch = system.Date("%s").ToInteger();

! XML-Body in temp-file schreiben (vermeidet Quoting-Hoelle).
! WICHTIG: Adresse ist NUR sDevice (ohne ":0")! Das spricht den
! device-master (dimmer_dev_master) an, wo CURRENT_TIME liegt.
! Mit ":0" wuerde Channel-0 MAINTENANCE getroffen - der ist leer!
string sBody = "<?xml version=\"1.0\"?><methodCall>"
             # "<methodName>putParamset</methodName><params>"
             # "<param><value><string>" # sDevice # "</string></value></param>"
             # "<param><value><string>MASTER</string></value></param>"
             # "<param><value><struct><member>"
             #   "<name>CURRENT_TIME</name>"
             #   "<value><i4>" # iEpoch # "</i4></value>"
             # "</member></struct></value></param>"
             # "</params></methodCall>";

system.Exec("echo '" # sBody # "' > /tmp/viva_req.xml");
system.Exec("curl -s -X POST -H 'Content-Type: text/xml' --data-binary @/tmp/viva_req.xml http://127.0.0.1:2001/ > /tmp/viva_resp.xml 2>&1");

WriteLine("VIVA time-sync: epoch=" # iEpoch # " (CCU-lokal: " # system.Date("%Y-%m-%d %H:%M:%S") # ")");
```

**Hinweis zum Format:** `system.Date("%s")` liefert den UTC-Unix-Epoch (POSIX-Standard), aber `system.Date("%Y-%m-%d %H:%M:%S")` zeigt die CCU-LOKAL-Zeit (mit DST falls aktiv) ohne Timezone-Suffix. Der Epoch ist trotzdem korrekt UTC — das Gerät rechnet ihn mit seinem `TIMEZONE_HOURS` auf seine "Aquarium-Lokal-Zeit" um.

**Wichtig:** Der Port `2001` ist der BidCos-RF-XmlRpc-Endpoint auf der CCU3. Auf CCU2 ist es ebenfalls 2001. Bei HmIP-only Devices wäre es 2010 — hier irrelevant.

### Manueller Test (vor dem Daily-Programm einrichten)

Im WebUI → Programme → "Skript-Test" Tab das Skript einmal direkt ausführen und im Skript-Log nach `VIVA time-sync: epoch=...` schauen. Parallel im Serial-Monitor des Geräts sollte erscheinen:
```
viva time-resync: epoch=1716000000
```

Wenn beide Logs den gleichen Epoch-Wert zeigen → RTC synchronisiert.

### Diagnose

Die Diagnose-Zeile aus dem Sketch zeigt nach dem Sync die korrekte Lokal-Zeit:
```
viva tzH=1 tzMin=60 latD=482 lonD=164 raw[20-25]=...  doy=152 sr=240 ss=1188 now=783 ...
                                                                          ^^^^^^^
                                                          Minuten seit Mitternacht (lokal)
```

`now=783` = 13:03 lokal. Wenn das mit der echten Uhrzeit übereinstimmt, läuft die RTC sauber.

## Anlern-Workflow

1. Sketch flashen
2. CCU → Geräte anlernen
3. Config-Button am Gerät 1× kurz drücken → CCU erkennt es als `HB-LC-Dim5-VIVA-CV`
4. Geräte-Einstellungen aufrufen → Lat/Lon/TZ überprüfen, ggf. anpassen für eure Fisch-Herkunftsregion
5. Daily-Sync-Programm einrichten (siehe oben)
6. Channels v1.1:
   - **Ch1 (Tageslicht)** — Dimmer 0..100% = Helligkeit-Master für das gewählte Tagesprofil
   - **Ch2 (Mondphasen)** — Dimmer 0..100% = Helligkeit-Master für das Mond-Overlay bei Nacht
   - **Ch3 (Programm)** — Dropdown: Neutral / Süßwasser / Meerwasser / Wüste / Jungel
7. Logik:
   - Ch1=0% → Tageslicht aus, Ch3-Auswahl egal
   - Ch1>0% + Ch3=Süßwasser → Süßwasser-Profil mit Ch1-Helligkeit
   - Ch2>0% + Nacht → Mond-Overlay zusätzlich, moduliert mit aktueller Mondphase
8. Sun/Moon-Offsets (für Fischherkunfts-Justierung): in den Geräte-Einstellungen direkt

## Boot-Time Factory-Reset

Falls Pairing-Probleme: Config-Button beim Power-On gedrückt halten → Sketch erkennt das und macht am Ende des Setups einen `sdev.reset()` (EEPROM-Magic löschen + nvic_sys_reset). Beim nächsten Boot ist das Gerät wieder unpaired/firstinit.

Wenn der Button losgelassen wird, bevor das Setup durchgelaufen ist, wird der Reset übersprungen — Schutz gegen Reset-Schleifen.
