# Mesh-Station

**Dual-Boot-LoRa-Relais und Nachrichtenspeicher: Meshtastic *und* MeshCore auf einem ESP32-S3 mit M5Stack Cap LoRa-1262.**

*[English version: README.md](README.md)*

Mesh-Station macht aus einem ESP32-S3-DevKitC-1 (N16R8) und einer M5Stack Cap LoRa-1262 (SX1262 + GNSS) eine
dauerhaft laufende Heimstation. Beide Firmwares liegen gleichzeitig im Flash; umgeschaltet wird per Taste,
Webseite oder Home Assistant. Im Alltag läuft Meshtastic, MeshCore steht als Option bereit.

<p align="center">
  <img src="docs/images/station-display.jpg" alt="Mesh-Station mit OLED-Display, das den Meshtastic-Status zeigt" width="380">
  <img src="docs/images/station-wiring.jpg" alt="ESP32-S3-DevKitC-1, verkabelt mit der M5Stack Cap LoRa-1262 in einer kleinen durchsichtigen Box" width="500">
</p>

## Funktionen

- **Dual-Boot** Meshtastic (Slot `app0`) und MeshCore Room Server (Slot `app1`), jede Firmware behält ihre Einstellungen
- **Weiterleiten und Nachrichten speichern** in beiden Firmwares: Meshtastic `ROUTER_LATE` + Store & Forward
  (mehrere tausend Nachrichten im PSRAM), MeshCore Room Server mit 128 Beiträgen und Weiterleiten
- **Webseiten in der Firmware** (WLAN): Nachrichten, Knotenliste, Funkstatistik, Stationsstatus;
  bei MeshCore Einstellungsformular und Konsole
- **Firmware-Update per WLAN**: jede Firmware schreibt die jeweils *andere* in ihren Slot
- **Hinweis auf neue offizielle stabile Versionen** von Meshtastic und MeshCore (beim Start und täglich)
- **Optionales Passwort** für Umschalten, Updates und MeshCore-Einstellungen, gilt für beide Firmwares
- **GPS** in beiden Firmwares, OLED-Display dauerhaft an
- **Home-Assistant-Paket**: aktive Firmware, Versionen, Update-Sensoren, Erreichbarkeit, Funkwerte,
  Mitteilung bei neuen Nachrichten, Knöpfe für   „Auf Updates prüfen“ und „Firmware wechseln“

## Hardware

| Teil | Hinweise |
|---|---|
| ESP32-S3-DevKitC-1 **N16R8** | 16 MB Flash, 8 MB Octal-PSRAM; Nachbauten mit CP2102 funktionieren |
| M5Stack **Cap LoRa-1262** | SX1262, 868–923 MHz, +22 dBm, TCXO 1,8 V; GNSS ATGM336H (115200 Baud); Antennenschalter über PI4IOE5V6408 (I2C 0x43, P0 = HIGH) |
| SSD1306-OLED 128×64, 4-polig (optional) | I2C 0x3C auf eigenem Bus |
| LoRa-Antenne | **Nie ohne angeschraubte Antenne einschalten** – das SX1262 kann sonst kaputtgehen |

### Verdrahtung (Dupont-Kabel)

Cap-Bus, 14-polig, Pin 1 ist auf der Cap markiert. Die GPIO-Nummern sind identisch mit dem Cardputer ADV, die
M5Stack-Doku passt also direkt ([Pinout](https://docs.m5stack.com/en/cap/Cap_LoRa-1262)).

| Cap-Pin | Signal | DevKitC-1 | | Cap-Pin | Signal | DevKitC-1 |
|---|---|---|---|---|---|---|
| 1 | LoRa_RST | **GPIO3** | | 2 | 5V_IN | *frei lassen* |
| 3 | LoRa_IRQ (DIO1) | **GPIO4** | | 4 | GND | **GND** |
| 5 | LoRa_BUSY | **GPIO6** | | 6 | 5V_OUT | **5V** (Versorgung der Cap!) |
| 7 | LoRa_SCK | **GPIO40** | | 8 | SDA | **GPIO8** |
| 9 | LoRa_MOSI | **GPIO14** | | 10 | SCL | **GPIO9** |
| 11 | LoRa_MISO | **GPIO39** | | 12 | GPS_RX | **GPIO13** (ESP sendet) |
| 13 | LoRa_NSS | **GPIO5** | | 14 | GPS_TX | **GPIO15** (ESP empfängt) |

OLED: **SDA = GPIO1, SCL = GPIO2**, VCC = 3V3, GND.

- **5 V gehören an Cap-Pin 6**, nicht an Pin 2. Die Beschriftung `5V_IN`/`5V_OUT` gilt aus Sicht des Cardputers.
  An Pin 2 antwortet nur der I2C-Baustein, Funkchip und GPS bleiben ohne Strom (Meshtastic: Critical Fault 3
  `NO_RADIO`, MeshCore: `radio init failed: -2`).
- SDA/SCL **müssen** angeschlossen sein, sonst bleibt der Antennenschalter aus. Wird der Expander nicht gefunden:
  je 4,7 kΩ von SDA und SCL nach 3V3.
- GPIO35/36/37 sind beim N16R8 vom Octal-PSRAM belegt und werden hier nicht benutzt.
- Die RGB-LED auf dem Board ist **GPIO48** (Nachbauten und Original v1.0). Beim Original v1.1 ist es GPIO38: dann
  `DUALBOOT_LED_PIN`, `NEOPIXEL_DATA` und `P_LORA_TX_NEOPIXEL_LED` auf 38 setzen.
- USB: den Port **UART/COM** (CP2102) benutzen – für Konsole, Flashen und die serielle Meshtastic-Verbindung.

## Schnellstart

1. **Flashen** mit dem **[Webflasher](https://andibcool.github.io/mesh-station/)** (Chrome oder Edge am Computer,
   Board am Anschluss UART/COM; bei der Erstinstallation *löschen* wählen). Oder mit den Dateien aus dem neuesten [Release](../../releases) und
   [esptool](https://github.com/espressif/esptool) (löscht alles):
   ```
   esptool --chip esp32s3 --port <PORT> --baud 921600 write_flash --erase-all \
     0x0 meshtastic-<version>-meshstation-factory-usb.bin \
     0x610000 meshcore-<version>-roomserver-meshstation-update.bin
   ```
   Unter Windows mit eigenem Build: `.\flash-dualboot.ps1 -Erase` (sucht den Port selbst).
2. **WLAN**: Zuerst startet Meshtastic. WLAN (2,4 GHz) in der Meshtastic-App per Bluetooth eintragen, oder per USB mit
   `wlan-einrichten.ps1` (Windows) bzw. `meshtastic --set network.wifi_enabled true --set network.wifi_ssid ... --set network.wifi_psk ...`.
   Meshtastic gibt die WLAN-Daten automatisch an MeshCore weiter.
3. `http://mesh-station.local/` oder `http://<IP der Station>/` öffnen (der Name gilt für beide Firmwares).
4. Falls nötig die **Region** in der Meshtastic-App setzen (`EU_868` wird beim ersten Start gesetzt, wenn keine eingestellt ist).
5. Einmal zu MeshCore wechseln und auf der MeshCore-Webseite unter *Einstellungen* das **Admin-Passwort**
   (Standard `password`) und das Raum-Passwort (Standard `hello`) ändern.

Beim ersten Start richtet sich Meshtastic einmalig als Relais ein: Rolle `ROUTER_LATE`, Rebroadcast `ALL`,
Store-&-Forward-Server mit Heartbeat. Was du danach in der App änderst, bleibt.

## Bedienung

### Firmware wechseln

- **Webseite**: Meshtastic-Seite, Reiter *Station* → „Auf MeshCore umschalten“; MeshCore-Seite → „Zurück zu Meshtastic“.
- **HTTP**: `curl -X POST http://<IP>/dualboot` (auf beiden Firmwares; mit Passwort zusätzlich
  `-H "X-Station-Password: <Passwort>"`).
- **Taste**: Nach dem Einschalten leuchtet die RGB-LED 2 s blau. In dieser Zeit BOOT 1 s halten → LED wird violett,
  das Board startet die andere Firmware. Dreimal rot: der andere Slot ist leer. BOOT nicht schon beim Einstecken
  halten (Download-Modus).
- **MeshCore-Admin-CLI**: Befehl `dualboot` (App oder USB-Konsole).
- **Home Assistant**: Skript „Firmware wechseln“.

Die Station startet immer die zuletzt laufende Firmware, auch nach einem Stromausfall.

**Schutz beim Wechsel**: Nach einem Wechsel oder Update läuft die neue Firmware eine Minute auf Probe. Stürzt sie in
dieser Zeit ab, wird zurückgesetzt oder verliert den Strom, startet wieder die andere Firmware. Hängt sie, springt die
Station nach 3 Minuten selbst zurück. Die Webseite zeigt dann einen Hinweis. Nach einem Wechsel also eine Minute warten,
bevor du den Stecker ziehst. Im anderen Slot muss eine funktionierende Firmware liegen, und Fehler, die erst später
auftreten, werden nicht erkannt.

### Webseiten

Die Sprache richtet sich nach dem Browser (Deutsch oder Englisch), umschalten geht oben mit dem Knopf **DE/EN**.
Screenshots mit Beispieldaten:

| Meshtastic – Reiter Station | MeshCore – Room Server |
|---|---|
| ![Meshtastic-Webseite, Reiter Station](docs/images/web-meshtastic.jpg) | ![MeshCore-Webseite](docs/images/web-meshcore.jpg) |

- **Meshtastic**: Nachrichten (Kanal und Direkt), Knotenliste, Funk- und Mesh-Statistik, Store & Forward,
  Reiter *Station* mit Firmware-Wechsel und MeshCore-Update. Die Seite steckt in der Firmware
  (`webui/index.html` → `meshstation_webui.h`). Einstellungen macht man in der Meshtastic-App per WLAN
  (TCP, Port 4403). Meshtastic erlaubt nur eine TCP-Verbindung gleichzeitig – die App konkurriert also z. B. mit
  der Meshtastic-Integration von Home Assistant. Mit WLAN ist Bluetooth bei Meshtastic aus.
- **MeshCore** (Room Server): Status, Funkstatistik, Raum-Beiträge (lesen und schreiben), Clients, GPS,
  Einstellungsformular (Name, Passwörter, Funk, Sendeleistung, Advert-Intervalle und -Position, Weiterleiten, GPS)
  und eine Konsole für MeshCore-Befehle. Über die Webseite gesperrt (nur per USB): `erase`, `start ota`, `set/get prv.key`.

<img src="docs/images/web-password.jpg" alt="Optionales Passwort auf der Webseite setzen" width="600">

**Passwort (optional)**: auf einer der beiden Webseiten unter *Passwort für die Webseiten* setzen (6 bis 32 Zeichen).
Es schützt in beiden Firmwares Umschalten, Neustart, Firmware- und Datei-Upload sowie MeshCore-Einstellungen und
-Konsole. Nachrichten und Status bleiben lesbar, Beiträge schreiben geht weiter, und die Verbindung der Meshtastic-App
(Port 4403 und `/api/v1`) ist **nicht** geschützt. Das Passwort geht unverschlüsselt über http, die Seiten sind also
weiterhin nur fürs Heimnetz gedacht: nicht ins Internet freigeben. Vergessen? `webpw clear` auf der USB-Konsole von
MeshCore oder als MeshCore-Admin in der App senden.

### Firmware-Update per WLAN

Jede Firmware schreibt die jeweils *andere* in ihren Slot, die laufende bleibt unberührt.

| Datei aus dem Release | Hochladen auf |
|---|---|
| `meshcore-*-update.bin` | Meshtastic-Seite → *Station* → „MeshCore aktualisieren (per WLAN)“ |
| `meshtastic-*-update.bin` | MeshCore-Seite → „Meshtastic aktualisieren (per WLAN)“ (nicht die `factory`-Datei) |

Beide aktualisieren: auf Meshtastic MeshCore hochladen und danach umschalten lassen, dann auf MeshCore Meshtastic hochladen.
Vor dem Schreiben wird geprüft, ob es ein ESP32-S3-App-Image der richtigen Firmware ist. Bricht der Upload ab, wird
der Slotanfang gelöscht; diese Firmware ist dann leer, bis sie erneut hochgeladen ist. Einstellungen bleiben erhalten.
Kommandozeile: `curl -H "Expect:" -F "file=@firmware.bin" "http://<IP>/dualboot/ota?switch=1"` (mit Passwort zusätzlich `-H "X-Station-Password: ..."`), Info: `GET /dualboot/info`.

**Die eingebauten Update-Wege der Original-Firmwares nicht benutzen**: MeshCores `start ota` würde Meshtastic
ungeprüft überschreiben, und das Firmware-Update der Meshtastic-Apps braucht einen Meshtastic-OTA-Loader in `app1`,
wo MeshCore liegt.

### Neue offizielle Versionen

Beide Firmwares fragen beim Start und alle 24 h bei GitHub nach der neuesten **stabilen** Version von Meshtastic
(`releases/latest`, keine Vorabversionen) und MeshCore (`room-server-v*`). Das Ergebnis steht oben auf beiden
Webseiten (Abschnitt „Neue offizielle Versionen“, Knopf „Jetzt prüfen“) und in `GET /dualboot/info` (`updates`);
`POST /dualboot/checkupdates` prüft sofort. Installiert wird nichts automatisch – eine neue Upstream-Version muss
erst mit den Patches gebaut werden.

### Home Assistant

`homeassistant/mesh_station.yaml` ist ein [Paket](https://www.home-assistant.io/docs/configuration/packages/):

- Sensoren für aktive Firmware, installierte und neueste Versionen, letzte Prüfung, Erreichbarkeit (Abfrage alle 2 min)
- Knoten online, Kanalbelegung, eigene Sendezeit, gespeicherte Nachrichten, WLAN-Signal (aus `GET /dualboot/info`)
- letzte empfangene Textnachricht (`GET /dualboot/message`) mit Mitteilung bei jeder neuen
- Update-Sensoren mit Mitteilung, dazu eine Mitteilung, wenn die Station 10 min nicht erreichbar ist
- Skripte „Auf Updates prüfen“ und „Firmware wechseln“

`mesh_station.yaml` für `packages: !include_dir_named ...`, `mesh_station_merge_named.yaml` für
`!include_dir_merge_named ...`. Der Paket-Ordner gilt relativ zur `configuration.yaml`. `192.168.178.101` durch die
Adresse deiner Station ersetzen. Hat die Station ein Passwort, es bei `X-Station-Password` eintragen. Die Entitäten einem Bereich zuweisen, dann erscheinen sie als Kachel auf der
Standard-Übersicht; alternativ `homeassistant/dashboard_karte.yaml` als manuelle Karte.

<img src="docs/images/ha-area.jpg" alt="Home-Assistant-Bereich mit den Mesh-Station-Sensoren und Knöpfen" width="400">

### Standort und Privatsphäre

Auf dem öffentlichen Standardkanal erlaubt Meshtastic keine genaue Position; die Positionsgenauigkeit des Kanals in
der App einstellen (z. B. etwa 3 km). Geräte, die direkt per WLAN verbunden sind (Webseite, Home Assistant, App),
sehen weiterhin die genaue GPS-Position. Bei MeshCore die Position in den Adverts abschalten, wenn sie nicht geteilt
werden soll.

## Voreinstellungen der Station

**Meshtastic (`app0`)**

| Einstellung | Wert |
|---|---|
| Rolle | `ROUTER_LATE` – leitet jedes Paket weiter, nach den anderen Knoten |
| Rebroadcast | `ALL` |
| Region | `EU_868`, falls keine gesetzt war |
| Store & Forward | Server und Heartbeat an, ¾ des PSRAM, liefert bis zu 100 Nachrichten der letzten 24 h |
| Display | immer an |

Verpasste Nachrichten: Direktnachricht `SF` an die Station. Store & Forward antwortet auch auf dem Standardkanal
(`SF_SERVE_DEFAULT_CHANNEL`, `sf-default-channel.patch`). Die Nachrichten liegen im PSRAM und gehen bei Stromausfall verloren.

**MeshCore (`app1`)**: Room Server „Mesh-Station“, 128 Beiträge, Weiterleiten an (`room-server-repeat.patch`),
Display immer an, kein Tiefschlaf bei langem BOOT-Druck, GPS wird einmalig eingeschaltet, wenn ein Modul erkannt
wird; nach 60 s gültigem Fix wird die Position als Stationsposition gespeichert. Die Beiträge liegen im RAM.

### Flash-Aufteilung (`partitions_dualboot.csv`)

| Partition | Offset | Größe | Inhalt |
|---|---|---|---|
| app0 | 0x10000 | 6 MB | Meshtastic |
| app1 | 0x610000 | 6 MB | MeshCore |
| mcfs | 0xC10000 | 1 MB | MeshCore-Daten (SPIFFS) |
| spiffs | 0xD10000 | 2,9 MB | Meshtastic-Daten (LittleFS) |

Gemeinsame Einstellungen (WLAN, Update-Prüfung) liegen im NVS-Namensraum `meshstation`.

## Selbst bauen

Voraussetzungen: [PlatformIO](https://platformio.org/), git, Python 3. Die Befehle stehen in der
[englischen README](README.md#building-from-source); kurz:

1. Meshtastic-Firmware auf Stand `85b787764` klonen (mit Submodulen), den Ordner
   `meshtastic/variants/esp32s3/diy/esp32s3_devkitc_m5cap1262` hineinkopieren, die Patches aus `meshtastic/patches/`
   anwenden, `pio run -e esp32s3-devkitc-m5cap1262`.
2. MeshCore auf Stand `0ec90837` klonen, `meshcore/variants/esp32s3_devkitc_m5cap1262` hineinkopieren, die Patches
   aus `meshcore/patches/` anwenden (`room-server-repeat`, `meshstation-hooks`, `dualboot-cli`),
   `pio run -e DevKitC_Cap1262_room_server`.

Die Klone heißen `firmware/` und `MeshCore-firmware/` neben den Dateien dieses Repositorys (für `flash-dualboot.ps1`).
MeshCore **nicht** mit `pio run -t upload` flashen: Das schreibt MeshCore in Slot `app0` und überschreibt Meshtastic.

- Nach Änderungen an `webui/index.html`: `python webui/embed_webui.py`, dann Meshtastic bauen.
- `shared/` enthält die maßgeblichen `DualBoot.h`, `MeshStationUpdate.h`, `MeshStationAuth.h` und die Partitionstabelle; nach Änderungen
  in beide Variantenordner kopieren.
- Weitere MeshCore-Builds: `DevKitC_Cap1262_repeater`, `DevKitC_Cap1262_companion_radio_ble`,
  `DevKitC_Cap1262_companion_radio_usb` (Webseite und WLAN nur beim Room Server).
- Der Webflasher (`webflasher/`) wird von `.github/workflows/webflasher.yml` bei jedem veröffentlichten Release auf
  GitHub Pages gestellt, mit den Release-Dateien `meshtastic-*-factory-usb.bin` und `meshcore-*-update.bin`.
- Windows: Lange Pfade und Leerzeichen machen Probleme – kurzen `PLATFORMIO_CORE_DIR` (z. B. `D:\pio`) und einen
  Projektpfad ohne Leerzeichen (oder eine Junction) verwenden, aus PowerShell bauen.

## Lizenz

GPL-3.0; Dateien, die auf MeshCore aufbauen, zusätzlich MIT. Details, auch zum Quellcode der Release-Dateien,
in [LICENSING.md](LICENSING.md).

Mesh-Station ist ein unabhängiges Hobbyprojekt und gehört nicht zu Meshtastic LLC, dem MeshCore-Projekt oder M5Stack.
