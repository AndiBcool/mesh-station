# Mesh-Station

**Dual-boot LoRa relay and message store: Meshtastic *and* MeshCore on one ESP32-S3 with an M5Stack Cap LoRa-1262.**

*[Deutsche Version: README.de.md](README.de.md)*

Mesh-Station turns an ESP32-S3-DevKitC-1 (N16R8) and an M5Stack Cap LoRa-1262 (SX1262 + GNSS) into an
always-on home station. Both firmwares live in the flash at the same time; you switch between them with a
button, a web page or Home Assistant. Day to day it runs Meshtastic, MeshCore is there as an option.

<p align="center">
  <img src="docs/images/station-display.jpg" alt="Mesh-Station with OLED display showing the Meshtastic status screen" width="380">
  <img src="docs/images/station-wiring.jpg" alt="ESP32-S3-DevKitC-1 wired to the M5Stack Cap LoRa-1262 in a small clear case" width="500">
</p>

## Features

- **Dual boot** Meshtastic (slot `app0`) and MeshCore Room Server (slot `app1`), both keep their own settings
- **Relay and message store** in both firmwares: Meshtastic `ROUTER_LATE` + Store & Forward (several thousand
  messages in PSRAM), MeshCore Room Server with 128 posts and repeat enabled
- **Web pages built into the firmware** (Wi-Fi): messages, node list, radio statistics, station status;
  MeshCore settings form and console
- **Firmware update over Wi-Fi**: each firmware writes the *other* one into its slot
- **Notification about new official stable releases** of Meshtastic and MeshCore (checked at boot and daily)
- **Optional password** for switching, updates and the MeshCore settings, valid for both firmwares
- **GPS** in both firmwares, OLED display always on
- **Home Assistant package**: active firmware, versions, update sensors, reachability, radio figures, notification
  about new messages, buttons to check for updates and to switch firmware

## Hardware

| Part | Notes |
|---|---|
| ESP32-S3-DevKitC-1 **N16R8** | 16 MB flash, 8 MB octal PSRAM; clones with CP2102 work |
| M5Stack **Cap LoRa-1262** | SX1262, 868–923 MHz, +22 dBm, TCXO 1.8 V; ATGM336H GNSS (115200 baud); antenna switch via PI4IOE5V6408 (I2C 0x43, P0 = HIGH) |
| SSD1306 OLED 128×64, 4 pin (optional) | I2C 0x3C on its own bus |
| LoRa antenna | **Never power on without the antenna attached** – the SX1262 can be damaged |

### Wiring (Dupont wires)

Cap bus, 14 pins, pin 1 is marked on the Cap. The GPIO numbers are identical to the Cardputer ADV, so the
M5Stack documentation applies directly ([pinout](https://docs.m5stack.com/en/cap/Cap_LoRa-1262)).

| Cap pin | Signal | DevKitC-1 | | Cap pin | Signal | DevKitC-1 |
|---|---|---|---|---|---|---|
| 1 | LoRa_RST | **GPIO3** | | 2 | 5V_IN | *leave open* |
| 3 | LoRa_IRQ (DIO1) | **GPIO4** | | 4 | GND | **GND** |
| 5 | LoRa_BUSY | **GPIO6** | | 6 | 5V_OUT | **5V** (powers the Cap!) |
| 7 | LoRa_SCK | **GPIO40** | | 8 | SDA | **GPIO8** |
| 9 | LoRa_MOSI | **GPIO14** | | 10 | SCL | **GPIO9** |
| 11 | LoRa_MISO | **GPIO39** | | 12 | GPS_RX | **GPIO13** (ESP transmits) |
| 13 | LoRa_NSS | **GPIO5** | | 14 | GPS_TX | **GPIO15** (ESP receives) |

OLED: **SDA = GPIO1, SCL = GPIO2**, VCC = 3V3, GND.

- **5 V goes to Cap pin 6**, not pin 2. The labels `5V_IN`/`5V_OUT` are named from the Cardputer's point of view.
  On pin 2 only the I2C expander answers; radio and GPS stay unpowered (Meshtastic: critical fault 3 `NO_RADIO`,
  MeshCore: `radio init failed: -2`).
- SDA/SCL **must** be connected, otherwise the antenna switch stays off. If the expander is not found, add
  4.7 kΩ pull-ups from SDA and SCL to 3V3.
- GPIO35/36/37 are used by the octal PSRAM on the N16R8 and are not used here.
- The on-board RGB LED is **GPIO48** (clones and original v1.0). On the original v1.1 it is GPIO38: set
  `DUALBOOT_LED_PIN`, `NEOPIXEL_DATA` and `P_LORA_TX_NEOPIXEL_LED` to 38.
- Use the USB port labelled **UART/COM** (CP2102) for console, flashing and the Meshtastic serial connection.

## Quick start

1. **Flash** with the **[web flasher](https://andibcool.github.io/mesh-station/)** (Chrome or Edge on a desktop
   computer, board on the UART/COM port; choose *erase* for the first installation). Or with the files from the latest
   [release](../../releases) and [esptool](https://github.com/espressif/esptool) (erases everything):
   ```
   esptool --chip esp32s3 --port <PORT> --baud 921600 write_flash --erase-all \
     0x0 meshtastic-<version>-meshstation-factory-usb.bin \
     0x610000 meshcore-<version>-roomserver-meshstation-update.bin
   ```
   On Windows with a source build: `.\flash-dualboot.ps1 -Erase` (finds the port itself).
2. **Wi-Fi**: Meshtastic starts first. Enter your 2.4 GHz Wi-Fi in the Meshtastic app (Bluetooth), or over USB with
   `wlan-einrichten.ps1` (Windows) or `meshtastic --set network.wifi_enabled true --set network.wifi_ssid ... --set network.wifi_psk ...`.
   Meshtastic passes the Wi-Fi credentials on to MeshCore automatically.
3. Open `http://mesh-station.local/` or `http://<station IP>/` (the name is the same in both firmwares).
4. Set the **region** in the Meshtastic app if needed (`EU_868` is set on first start when none is configured).
5. Switch to MeshCore once and **change the MeshCore admin password** (default `password`) and the room
   password (default `hello`) on the MeshCore web page under *Settings*.

On first start Meshtastic configures itself once as a relay: role `ROUTER_LATE`, rebroadcast `ALL`,
Store & Forward server with heartbeat. Anything you change in the app afterwards is kept.

## Using the station

### Switching firmware

- **Web page**: Meshtastic page, tab *Station* → „Auf MeshCore umschalten“; MeshCore page → „Zurück zu Meshtastic“.
- **HTTP**: `curl -X POST http://<IP>/dualboot` (works on both firmwares; with a password add
  `-H "X-Station-Password: <password>"`).
- **Button**: after power-on the RGB LED is blue for 2 s. Hold BOOT for 1 s during that time → LED turns violet and
  the board starts the other firmware. Three red blinks: the other slot is empty. Do not hold BOOT while plugging in
  (download mode).
- **MeshCore admin CLI**: command `dualboot` (app or USB console).
- **Home Assistant**: script „Firmware wechseln“.

The station always starts the firmware it was running last, also after a power cut.

**Fallback protection**: after a switch or update the new firmware runs on trial for one minute. If it crashes or is
reset or loses power during that time, the station starts the other firmware again; if it hangs, it switches back by
itself after 3 minutes. The web page then shows a note. So wait a minute after switching before unplugging the station.
The other slot must hold a working firmware, and a firmware that only fails later is not detected.

### Web pages

The web pages follow the browser language (German or English); the button **DE/EN** at the top switches. The text on the
MeshCore display is German. Screenshots with example data:

| Meshtastic – station tab | MeshCore – room server |
|---|---|
| ![Meshtastic web page, station tab](docs/images/web-meshtastic-en.jpg) | ![MeshCore web page](docs/images/web-meshcore-en.jpg) |


- **Meshtastic**: messages (channel and direct), node list, radio and mesh statistics, Store & Forward status,
  station tab with firmware switch and MeshCore update. The page is compiled into the firmware
  (`webui/index.html` → `meshstation_webui.h`). Settings are done in the Meshtastic app over Wi-Fi
  (TCP, port 4403). Note: Meshtastic allows only one TCP client at a time – an app connection competes with e.g.
  the Home Assistant Meshtastic integration.
- **MeshCore** (Room Server): status, radio statistics, room posts (read and write), clients, GPS, settings form
  (name, passwords, radio, TX power, advert intervals and position, repeat, GPS) and a console for MeshCore CLI
  commands. Blocked over the web (USB only): `erase`, `start ota`, `set/get prv.key`.

<img src="docs/images/web-password-en.jpg" alt="Setting the optional password on the web page" width="600">

**Password (optional)**: set it on either web page under *Password for the web pages* (6–32 characters). It protects
switching, restart, firmware and file upload, and the MeshCore settings and console, in both firmwares. Messages and
status stay readable, posts can still be written, and the Meshtastic app connection (port 4403 and `/api/v1`) is **not**
covered. The password is sent over plain HTTP, so the pages are still meant for your home network only: do not expose
them to the internet. Forgotten? Send `webpw clear` on the MeshCore USB console or as MeshCore admin in the app.

### Firmware update over Wi-Fi

Each firmware writes the *other* one into its slot; the running one is not touched.

| File from the release | Upload on |
|---|---|
| `meshcore-*-update.bin` | Meshtastic page → *Station* → „MeshCore aktualisieren (per WLAN)“ |
| `meshtastic-*-update.bin` | MeshCore page → „Meshtastic aktualisieren (per WLAN)“ (not the `factory` file) |

To update both: upload MeshCore on Meshtastic with the option to switch afterwards, then upload Meshtastic on MeshCore.
The image is checked before writing (ESP32-S3 app image, right firmware). If an upload is interrupted, the start of
the slot is erased and that firmware is empty until uploaded again. Settings are kept.
Command line: `curl -H "Expect:" -F "file=@firmware.bin" "http://<IP>/dualboot/ota?switch=1"` (with a password also `-H "X-Station-Password: ..."`), info: `GET /dualboot/info`.

**Do not use the built-in update paths of the original firmwares**: MeshCore's `start ota` would overwrite
Meshtastic without checks, and the firmware update of the Meshtastic apps needs a Meshtastic OTA loader in `app1`,
where MeshCore lives.

### New official versions

Both firmwares ask GitHub at boot and every 24 h for the latest **stable** release of Meshtastic
(`releases/latest`, no pre-releases) and MeshCore (`room-server-v*`). The result is shown at the top of both
web pages (section „Neue offizielle Versionen“, button „Jetzt prüfen“) and in `GET /dualboot/info` (`updates`); `POST /dualboot/checkupdates` checks immediately.
Nothing is installed automatically – a new upstream version has to be built with the patches first.

### Home Assistant

`homeassistant/mesh_station.yaml` is a [package](https://www.home-assistant.io/docs/configuration/packages/):

- sensors for active firmware, installed and latest versions, last check, reachability (polled every 2 min)
- nodes online, channel utilization, own airtime, stored messages, Wi-Fi signal (from `GET /dualboot/info`)
- latest received text message (`GET /dualboot/message`) with a notification for each new one
- update binary sensors with a persistent notification, and a notification when the station is unreachable for 10 min
- scripts „Auf Updates prüfen“ (check for updates) and „Firmware wechseln“ (switch firmware)

Use `mesh_station.yaml` with `packages: !include_dir_named ...` and `mesh_station_merge_named.yaml` with
`!include_dir_merge_named ...`. Replace `192.168.178.101` with your station's address. If the station has a password, enter it at `X-Station-Password`. Assign the entities to an
area to get a tile on the default dashboard, or use `homeassistant/dashboard_karte.yaml` as a manual card.

<img src="docs/images/ha-area.jpg" alt="Home Assistant area with Mesh-Station sensors and buttons" width="400">

### Location privacy

On the public default channel Meshtastic does not allow a precise position; set the position precision of the
channel in the app (for example about 3 km). The exact GPS position is still visible to devices connected directly
over Wi-Fi (web page, Home Assistant, app). On MeshCore, turn off the position in adverts if you do not want it shared.

## Station defaults

**Meshtastic (`app0`)**

| Setting | Value |
|---|---|
| Role | `ROUTER_LATE` – relays every packet, after the other nodes |
| Rebroadcast | `ALL` |
| Region | `EU_868` if none was set |
| Store & Forward | server and heartbeat on, ¾ of PSRAM, returns up to 100 messages of the last 24 h |
| Display | always on |

Missed messages: send a direct message `SF` to the station. Store & Forward is also served on the default channel
(`SF_SERVE_DEFAULT_CHANNEL`, `sf-default-channel.patch`). Messages are kept in PSRAM and lost on power loss.

**MeshCore (`app1`)**: Room Server "Mesh-Station", 128 posts, repeat on (`room-server-repeat.patch`), display always
on, no deep sleep on long BOOT press, GPS switched on once when a module is detected; after 60 s of valid fix the
position is stored as station position. Posts are kept in RAM.

### Flash layout (`partitions_dualboot.csv`)

| Partition | Offset | Size | Content |
|---|---|---|---|
| app0 | 0x10000 | 6 MB | Meshtastic |
| app1 | 0x610000 | 6 MB | MeshCore |
| mcfs | 0xC10000 | 1 MB | MeshCore data (SPIFFS) |
| spiffs | 0xD10000 | 2.9 MB | Meshtastic data (LittleFS) |

Shared settings (Wi-Fi, update check) are stored in the NVS namespace `meshstation`.

## Building from source

Requirements: [PlatformIO](https://platformio.org/), git, Python 3.

```bash
# Meshtastic
git clone --recurse-submodules https://github.com/meshtastic/firmware.git
cd firmware && git checkout 85b787764 && git submodule update --init --recursive
cp -r ../meshtastic/variants/esp32s3/diy/esp32s3_devkitc_m5cap1262 variants/esp32s3/diy/
git apply ../meshtastic/patches/meshstation-web.patch ../meshtastic/patches/sf-default-channel.patch
pio run -e esp32s3-devkitc-m5cap1262
cd ..

# MeshCore
git clone https://github.com/meshcore-dev/MeshCore.git MeshCore-firmware
cd MeshCore-firmware && git checkout 0ec90837
cp -r ../meshcore/variants/esp32s3_devkitc_m5cap1262 variants/
git apply ../meshcore/patches/room-server-repeat.patch ../meshcore/patches/meshstation-hooks.patch ../meshcore/patches/dualboot-cli.patch
pio run -e DevKitC_Cap1262_room_server
```

The folders must be named `firmware/` and `MeshCore-firmware/` next to this repository's files for
`flash-dualboot.ps1`. Do **not** use `pio run -t upload` for MeshCore: it would write MeshCore into slot `app0` and
overwrite Meshtastic.

- After changing `webui/index.html`, run `python webui/embed_webui.py` before building Meshtastic.
- `shared/` holds the canonical `DualBoot.h`, `MeshStationUpdate.h`, `MeshStationAuth.h` and partition table; copy them into both
  variant folders after a change.
- Other MeshCore builds: `DevKitC_Cap1262_repeater`, `DevKitC_Cap1262_companion_radio_ble`,
  `DevKitC_Cap1262_companion_radio_usb` (web page and Wi-Fi only in the room server).
- The web flasher (`webflasher/`) is published to GitHub Pages by `.github/workflows/webflasher.yml` whenever a
  release is published; it uses the release's `meshtastic-*-factory-usb.bin` and `meshcore-*-update.bin`.
  Local test: `python webflasher/make_manifest.py <dir with the .bin files> site v1.2.0`, then serve `site/` on
  `localhost`.
- Windows: long paths and spaces in paths cause trouble – use a short `PLATFORMIO_CORE_DIR` (e.g. `D:\pio`) and a
  project path without spaces (or a junction), and build from PowerShell.

## License

GPL-3.0; files based on MeshCore are additionally MIT. Details, including the source for the release binaries,
in [LICENSING.md](LICENSING.md).

Mesh-Station is an independent hobby project, not affiliated with Meshtastic LLC, the MeshCore project or M5Stack.
