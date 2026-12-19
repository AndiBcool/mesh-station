# M5Stack Cap LoRa-1262 am ESP32-S3-DevKitC-1 (N16R8)

Meshtastic + MeshCore + GPS. Die GPIO-Nummern sind **1:1 die des Cardputer ADV**, damit die
M5Stack-Doku und die offizielle Cardputer-Firmware als Referenz direkt passen.

Quelle Pinout: https://docs.m5stack.com/en/cap/Cap_LoRa-1262

## Hardware der Cap

| Teil | Details |
|---|---|
| LoRa | SX1262 (Stamp LoRa-1262 Mini), 868–923 MHz, +22 dBm, TCXO 1.8 V, DIO2 = RF-Switch |
| GNSS | ATGM336H-6N (AT6668), GPS/BDS/GAL/GLO/QZSS, NMEA, **115200 Baud** |
| Antennenschalter | FM8625H, geschaltet über **PI4IOE5V6408 (I2C 0x43), Ausgang P0 = HIGH** |
| Versorgung | 5 V an **Cap-Pin 6 (`5V_OUT`)**: Die Namen gelten aus Sicht des Cardputers, der dort 5 V *ausgibt*. Die Cap macht sich ihre 3,3 V selbst |

**Wichtig:** Nie ohne aufgeschraubte LoRa-Antenne einschalten, sonst kann das SX1262 kaputt gehen.

## Verdrahtung (Dupont-Kabel)

Cap-Bus, 14-polig, Pin 1 ist auf der Cap markiert.

| Cap-Pin | Signal | DevKitC-1 Pin | | Cap-Pin | Signal | DevKitC-1 Pin |
|---|---|---|---|---|---|---|
| 1 | LoRa_RST | **GPIO3** | | 2 | 5V_IN | *frei lassen* |
| 3 | LoRa_IRQ (DIO1) | **GPIO4** | | 4 | GND | **GND** |
| 5 | LoRa_BUSY | **GPIO6** | | 6 | 5V_OUT | **5V** (Versorgung der Cap!) |
| 7 | LoRa_SCK | **GPIO40** | | 8 | SDA | **GPIO8** |
| 9 | LoRa_MOSI | **GPIO14** | | 10 | SCL | **GPIO9** |
| 11 | LoRa_MISO | **GPIO39** | | 12 | GPS_RX | **GPIO13** (ESP sendet) |
| 13 | LoRa_NSS | **GPIO5** | | 14 | GPS_TX | **GPIO15** (ESP empfängt) |

**Achtung 5V (Fehler bis 17.12.2026):** Die Beschriftung `5V_IN`/`5V_OUT` gilt aus Sicht des Cardputers.
Die 5 V vom DevKitC gehören an **Cap-Pin 6**, nicht an Pin 2. An Pin 2 antwortet nur der I2C-Baustein (0x43),
Funkchip und GPS bleiben ohne Strom. Meshtastic zeigt dann Critical Fault 3 (`NO_RADIO`), MeshCore `radio init failed: -2`.
Gemessen mit `probe/` (Prüf-Sketch): An Pin 6 antworten SX1262 und GPS, und der TCXO läuft mit 1,8 V und mit 3,0 V.

Das sind 13 Kabel. Alle Pins liegen auf den Stiftleisten des DevKitC-1:
linke Leiste 3, 4, 5, 6, 8, 9, 13, 14, 15 und 5V/GND, rechte Leiste 39, 40.

Hinweise:
- SDA/SCL **müssen** angeschlossen sein, sonst bleibt der Antennenschalter aus und es wird nichts gesendet/empfangen.
  Falls der Expander nicht gefunden wird: je 4,7 kΩ von SDA und SCL nach 3V3 (die Cap hat evtl. keine Pull-ups bestückt).
- GPIO35/36/37 sind beim N16R8 vom Octal-PSRAM belegt, deshalb nicht verwenden (werden hier nicht benutzt).
- GPIO3 ist ein Strapping-Pin, aber nur relevant, wenn JTAG-eFuses gebrannt sind. Normalerweise unproblematisch.
- Die Onboard-RGB-LED ist **GPIO48** (Nachbau-Boards N16R8/CP2102 und Original v1.0). Beim Original v1.1 ist es GPIO38: dann `DUALBOOT_LED_PIN`, `NEOPIXEL_DATA` und `P_LORA_TX_NEOPIXEL_LED` auf 38 setzen.
- Ein 4-Pin-SSD1306-OLED (0x3C) hängt an einem eigenen I2C-Bus: **SDA = GPIO1, SCL = GPIO2**, dazu 3V3 und GND (siehe unten).
- USB: Den Port **"UART"/"COM"** (CP2102) benutzen. Dort laufen Konsole, Flashen und die Meshtastic-Serial-Verbindung.

## Meshtastic

Dateien: `meshtastic/variants/esp32s3/diy/esp32s3_devkitc_m5cap1262/` (platformio.ini, variant.h, variant.cpp)

```bash
git clone --recurse-submodules https://github.com/meshtastic/firmware.git
cp -r meshtastic/variants/esp32s3/diy/esp32s3_devkitc_m5cap1262 firmware/variants/esp32s3/diy/
cd firmware
pio run -e esp32s3-devkitc-m5cap1262 -t upload      # Erstinstallation: einmal "-t erase" davor
```

Danach in der Meshtastic-App: Region **EU_868** setzen, GPS ist automatisch aktiv (115200 Baud fest eingestellt).
`variant.cpp` setzt beim Start P0 des PI4IOE5V6408 auf HIGH (gleiche Logik wie die offizielle Cardputer-ADV-Variante)
und loggt `Cap LoRa-1262: Antennenschalter aktiviert`.

## MeshCore

Dateien: `meshcore/variants/esp32s3_devkitc_m5cap1262/` (platformio.ini, target.h, target.cpp, DevKitCapBoard.h)

```bash
git clone https://github.com/meshcore-dev/MeshCore.git
cp -r meshcore/variants/esp32s3_devkitc_m5cap1262 MeshCore/variants/
cd MeshCore
pio run -e DevKitC_Cap1262_companion_radio_ble -t upload
```

Verfügbare Builds:

| Env | Zweck |
|---|---|
| `DevKitC_Cap1262_companion_radio_ble` | Companion für die MeshCore-App per Bluetooth (PIN 123456) |
| `DevKitC_Cap1262_companion_radio_usb` | Companion per USB-Kabel |
| `DevKitC_Cap1262_repeater` | Repeater (Admin-Passwort in platformio.ini ändern!) |
| `DevKitC_Cap1262_room_server` | Room Server |

GPS läuft über `Serial1` (RX=GPIO15, TX=GPIO13, 115200) und den MeshCore-NMEA-Treiber; die Position wird
in Adverts/Telemetrie übernommen. Die Antennenschalter-Init steckt in `DevKitCapBoard::begin()`.
Die Onboard-RGB-LED blitzt beim Senden.

## Stand

- Pinout, Radio-Parameter und Antennenschalter-Logik stammen aus der M5Stack-Doku und der offiziellen
  Meshtastic-Variante `m5stack_cardputer_adv` (Meshtastic develop, Dez. 2026).
- MeshCore hat (Stand heute) keine Cardputer-ADV-Variante; die Dateien orientieren sich an `heltec_v3` / `xiao_s3_wio`.
- **Noch nicht kompiliert**: In der Cloud-Umgebung ist die PlatformIO-Registry gesperrt. Erster Build bitte lokal.

## Dual-Boot Meshtastic + MeshCore (Stand 17.12.2026, beide Builds erfolgreich)

Beide Firmwares liegen gleichzeitig im 16-MB-Flash (`partitions_dualboot.csv`):

| Partition | Offset | Größe | Inhalt |
|---|---|---|---|
| app0 | 0x10000 | 6 MB | Meshtastic |
| app1 | 0x610000 | 6 MB | MeshCore |
| mcfs | 0xC10000 | 1 MB | MeshCore-Daten (SPIFFS) |
| spiffs | 0xD10000 | 2,9 MB | Meshtastic-Daten (LittleFS) |

**Umschalten:** Nach dem Einschalten leuchtet die RGB-LED 2 s blau. BOOT-Taste in dieser Zeit 1 s halten,
LED wird violett, das Board startet in die andere Firmware. Blinkt sie 3x rot, ist im anderen Slot nichts drin.
BOOT nicht schon beim Einstecken halten (sonst Download-Modus).

**Umschalten ohne Taste:**
- Meshtastic → MeshCore: Weboberfläche, Reiter *Station* → „Auf MeshCore umschalten“, oder
  `curl -X POST http://<IP>/dualboot` (z. B. als `rest_command` in Home Assistant).
  Patch: `meshtastic/patches/meshstation-web.patch`. Nur im Heimnetz, ohne Passwort (wie `/restart`).
- MeshCore → Meshtastic: Webseite unter derselben Adresse (`http://<IP>/`, Knopf „Zurück zu Meshtastic“), oder
  in der MeshCore-App als **Admin** am Raum „Mesh-Station“ anmelden, Befehl `dualboot`
  senden (oder per USB-Konsole). Die Station antwortet und wechselt nach 5 s. Patch: `meshcore/patches/dualboot-cli.patch`.

**Update per WLAN (ohne USB):** Jede Firmware schreibt die jeweils *andere* in ihren Slot, die laufende bleibt unberührt.
- Meshtastic-Seite, Reiter *Station* → „MeshCore aktualisieren“: `MeshCore-firmware/.pio/build/DevKitC_Cap1262_room_server/firmware.bin`
- MeshCore-Seite → „Meshtastic aktualisieren“: `firmware/.pio/build/esp32s3-devkitc-m5cap1262/firmware-esp32s3-devkitc-m5cap1262-<Version>.bin`
  (nicht die `factory.bin`)
- Beide aktualisieren: auf Meshtastic MeshCore hochladen mit „danach wechseln“, dann auf MeshCore Meshtastic hochladen.
- Geprüft wird vor dem Schreiben: ESP32-S3-App-Image und richtige Firmware (Meshtastic-Images heißen `firmware`).
  Bricht der Upload ab, wird der Slotanfang gelöscht, die andere Firmware ist dann leer, bis sie erneut hochgeladen ist.
  Einstellungen (NVS, LittleFS) bleiben erhalten.
- Per Kommandozeile: `curl -F "file=@firmware.bin" "http://<IP>/dualboot/ota?switch=1"`, Info: `GET /dualboot/info`.
- Code: `DualBoot.h` (gemeinsam), `ContentHandler.cpp` (Meshtastic-Patch), `MeshStation.h` (MeshCore).

**MeshCore im WLAN (nur Room Server, `-D MESHSTATION_WEB=1`):** `variants/.../MeshStation.h` plus
`meshcore/patches/meshstation-hooks.patch`. Die WLAN-Daten legt Meshtastic bei jedem Start im NVS (`meshstation`: `wssid`/`wpsk`)
für MeshCore ab, MeshCore muss also einmal nach Meshtastic gestartet werden. Webseite mit Status, Funkstatistik, Raum-Beiträgen,
Beitrag schreiben, Advert, Neustart und Umschalten. Uhrzeit per NTP oder GPS. Das Display wechselt alle 5 s zwischen Station, Funk, Raum und GPS.

**GPS unter MeshCore:** Der GPS-Code ist über `sensor_base` schon in der Firmware, in MeshCore aber ab Werk aus. MeshStation.h schaltet
ihn beim ersten Start mit erkanntem GPS einmal ein (NVS-Merker `meshstation/mcgps`; `gps off` per CLI bleibt danach bestehen).
Nach 60 s durchgehend gültigem Fix wird die Position einmal als feste Stationsposition gespeichert (wie `gps setloc`, nur wenn noch keine gesetzt ist)
und ein Advert gesendet. Adverts enthalten damit die Position (Modus `prefs`); ohne Position: `gps advert none`.
Webseite: Abschnitt „GPS & Position“ und Knopf „GPS-Position übernehmen“ (`POST /api/gps/setloc`).

**MeshCore-Einstellungen per Webseite:** Formular für Name, Besitzer-Info, Admin- und Raum-Passwort, Funkwerte,
Sendeleistung, Advert-Intervalle und -Position, Koordinaten, Weiterleiten und GPS, dazu eine Konsole für jeden MeshCore-Befehl.
Beides nutzt die normalen CLI-Befehle (`POST /api/cli`, Feld `cmd`; `GET /api/config` liefert die Werte ohne Passwörter).
Über die Webseite gesperrt (nur per USB): `erase`, `start ota`, `set/get prv.key`.

**Meshtastic `/json/report`** liefert zusätzlich `mesh` (Paketzähler, Rauschen, Knoten online) und `store_forward`
(`meshtastic/patches/meshstation-web.patch`).

**Flashen:** `.\flash-dualboot.ps1 -Port COMx -Erase` (Erstinstallation). Ohne `-Erase` bleiben Einstellungen erhalten.
MeshCore-Variante wählen mit `-MeshCoreEnv DevKitC_Cap1262_repeater` usw. Nicht `pio run -t upload` für MeshCore
benutzen, das würde MeshCore in Slot app0 schreiben und Meshtastic überschreiben.

**Hinweis auf neue offizielle Versionen:** Beide Firmwares fragen beim Start (nach dem WLAN) und danach täglich bei
GitHub nach der neuesten *stabilen* Version von Meshtastic (Releases ohne „prerelease“) und MeshCore (`room-server-v…`).
Code: `shared/MeshStationUpdate.h`, Ergebnis im NVS `meshstation` (beide Firmwares lesen es). Anzeige oben auf beiden
Webseiten und unter „Neue offizielle Versionen“, sofort prüfen mit `POST /dualboot/checkupdates`, Daten in `GET /dualboot/info`
(`updates`). Installiert wird nichts automatisch: Eine neue Version muss erst mit den Patches gebaut werden.
Home Assistant: `homeassistant/mesh_station.yaml` als Paket einbinden (Sensoren, Update-Mitteilung, Knöpfe);
bei `packages: !include_dir_merge_named …` stattdessen `mesh_station_merge_named.yaml`. Der Ordner ist relativ zur
`configuration.yaml` (bei HA im Container: der auf `/config` gemountete Ordner). Fertige Karte: `homeassistant/dashboard_karte.yaml`.

**Eingebaute Update-Wege der Original-Firmwares nicht benutzen:** Der MeshCore-Befehl `start ota` (eigenes WLAN mit
Upload-Seite) schreibt in den anderen Slot und würde Meshtastic ungeprüft überschreiben. Das Firmware-Update der
Meshtastic-Apps (WLAN/Bluetooth) braucht einen eigenen Meshtastic-OTA-Loader in app1, dort liegt aber MeshCore, das Update
schlägt also fehl. Stattdessen das eigene **Update per WLAN** der Mesh-Station-Webseiten nutzen (siehe oben) oder USB.

**OLED:** 4-Pin-SSD1306 (0x3C) auf eigenem I2C-Bus (Wire1): **SDA = GPIO1, SCL = GPIO2**, VCC = 3V3, GND = GND.
Die Cap bleibt allein auf GPIO8/9. Meshtastic erkennt das OLED automatisch (`I2C_SDA1`/`I2C_SCL1`),
MeshCore nutzt dafür `DevKitOledDisplay` (Kopie des SSD1306-Treibers auf Wire1) in allen vier Builds.
Ohne OLED läuft alles normal.

**Bauen unter Windows:** PlatformIO-Ordner `D:\pio` (Pfadlängen-Limit), aus PowerShell bauen (nicht Git Bash),
über die Junction `D:\meshst` (der Projektpfad enthält ein Leerzeichen):
`$env:PLATFORMIO_CORE_DIR='D:\pio'; cd D:\meshst\firmware; python -m platformio run -e esp32s3-devkitc-m5cap1262`

## Mesh-Station: Weiterleiter + Nachrichtenspeicher (Stand 17.12.2026)

Die Station läuft dauerhaft am Netzteil, ist immer empfangsbereit und leitet Pakete weiter –
in beiden Firmwares.

**Meshtastic (app0)** – wird beim ersten Start nach `-Erase` automatisch eingerichtet
(`variant.cpp`, `meshStationProvisionOnce()`), danach einmal Neustart:

| Einstellung | Wert |
|---|---|
| Rolle | `ROUTER_LATE`: leitet jedes Paket weiter, aber erst nach den anderen Knoten |
| Rebroadcast | `ALL` |
| Region | `EU_868` (nur wenn noch keine gesetzt war) |
| Store & Forward | Server an, Heartbeat an, Speicher = 3/4 des PSRAM (mehrere tausend Nachrichten), liefert max. 100 Nachrichten der letzten 24 h nach |

Das passiert nur einmal (Merker im NVS, Namensraum `meshstation`). Was du danach in der App änderst, bleibt.
Nach einem Komplett-Löschen (`-Erase`) wird wieder eingerichtet. Wer lieber `ROUTER` will: in der App umstellen.

Hinweise:
- Router-Rollen schalten Bluetooth und Display nach einiger Zeit ab (Light Sleep). Das Funkmodul bleibt dabei
  **immer** auf Empfang und weckt den ESP32 bei jedem Paket – weiterleiten und speichern geht also weiter.
  Für die App: kurz BOOT drücken (weckt auf) oder per USB-Serial verbinden.
- Display: `display.screen_on_secs` = 2147483 (Höchstwert, ~24 Tage). In der Router-Rolle ist der Standard 1 s,
  und 0 heißt bei OLEDs "Standard", nicht "immer".
- Verpasste Nachrichten abrufen: Direktnachricht `SF` an die Station, sie schickt die Nachrichten der letzten 24 h.
  Automatisch beim Einschalten passiert nichts. Original-Meshtastic lehnt das auf dem Standardkanal ab, und
  PKI-Direktnachrichten zählen in 2.8 immer als Kanal 0. Deshalb `-D SF_SERVE_DEFAULT_CHANNEL=1` plus
  `meshtastic/patches/sf-default-channel.patch` (nach `git pull` neu einspielen). Der Verlauf liegt im PSRAM und ist nach Neustart leer. Alles, was die Station hört, landet zusätzlich dauerhaft im Home-Assistant-Mesh-Chat.
- Die S&F-Nachrichten liegen im PSRAM und gehen bei Stromausfall verloren.

**MeshCore (app1)** – Standard-Build ist jetzt `DevKitC_Cap1262_room_server` (Name "Mesh-Station"):

- Room Server = Nachrichtenspeicher: 128 Beiträge (statt 32), Clients bekommen verpasste Beiträge beim Einloggen.
- Weiterleiten ist ab Werk **an** (`ROOM_SERVER_REPEAT=1`). Dafür braucht der MeshCore-Klon den kleinen Patch
  `meshcore/patches/room-server-repeat.patch` (im Klon bereits eingespielt; nach `git pull` erneut:
  `git apply ..\meshcore\patches\room-server-repeat.patch`). Prüfen/umschalten per Admin-CLI: `get repeat` / `set repeat on`.
- **Admin-Passwort** (`password`) und Raum-Passwort (`hello`) nach dem Flashen in der App ändern!
- GPS ist im Room Server ab Werk aus: per Admin-CLI `gps on`, oder Standort fest mit `set lat` / `set lon`.
- Die Beiträge liegen im RAM und gehen bei Stromausfall verloren.
- Display: bleibt immer an (`AUTO_OFF_MILLIS=0`, braucht `meshcore/patches/meshstation-hooks.patch`, nach `git pull` neu einspielen).
- Ausschalten ist abgeschaltet: BOOT lange halten schickt die Station **nicht** mehr in den Tiefschlaf
  (`DevKitCapBoard::powerOff()`), sie bleibt immer an.

Die Station läuft in der Firmware weiter, in der sie zuletzt war, auch nach einem Stromausfall.

## WLAN (Meshtastic)

- Eintragen per USB, ohne Handy: Kabel in den **UART**-Port, Station in Meshtastic, dann
  `powershell -NoExit -ExecutionPolicy Bypass -File .\wlan-einrichten.ps1` (fragt Name und Passwort, nur 2,4 GHz).
  Das Meshtastic-Kommandozeilenprogramm liegt in `tools\meshtastic-cli\` (eigene Python-Umgebung).
- Mit WLAN ist Bluetooth aus, und die Station geht nie in den Schlafmodus.
- **Eigene Weboberfläche:** `http://<IP der Station>/` (z. B. http://192.168.178.101/) mit Nachrichten
  (lesen/senden, Kanal und Direktnachrichten), Knotenliste und Stationsstatus.
  Quelle: `webui/index.html` (eine Datei, keine externen Abhängigkeiten). **Die Seite steckt in der Firmware**
  und kommt mit jedem Update mit: nach jeder Änderung `python webui/embed_webui.py` (erzeugt
  `meshtastic/variants/.../meshstation_webui.h` und `webui/index.html.gz`), dann Meshtastic bauen.
  Eine per `/upload` abgelegte Datei bleibt unter `/static/index.html` erreichbar (zum Ausprobieren ohne Flashen).
  Lokal testen: Seite mit `?host=<IP>` öffnen. Nur ein Browser-Tab gleichzeitig, die Station hat nur eine Web-Schnittstelle.
- **Meshtastic-Einstellungen ohne USB:** Meshtastic-App über WLAN verbinden („+“ → Netzwerk/IP → Adresse der Station).
