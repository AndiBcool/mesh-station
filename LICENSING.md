# Licensing

*Kurzfassung auf Deutsch: Das Projekt steht als Ganzes unter der **GPL-3.0**. Dateien, die auf MeshCore aufbauen,
behalten zusätzlich ihre **MIT**-Lizenz mit dem Copyright-Hinweis von MeshCore. Die Firmware-Dateien in den
Releases sind GPL-3.0; der passende Quellcode ist dieses Repository zum jeweiligen Tag plus die unten genannten
Upstream-Stände.*

## Overview

Mesh-Station as a whole is licensed under the **GNU General Public License v3.0** (`GPL-3.0-only`),
see [LICENSE](LICENSE). This is required because it modifies and is distributed together with the
GPL-3.0 licensed Meshtastic firmware.

| Part | Origin | License |
|---|---|---|
| `shared/`, `webui/`, `homeassistant/`, `*.ps1`, `meshcore/variants/.../MeshStation.h`, `DualBoot.h`, `MeshStationUpdate.h`, `MeshStationAuth.h` | own work | GPL-3.0-only |
| `meshtastic/variants/...` (`variant.h`, `variant.cpp`, `platformio.ini`), `meshtastic/patches/` | based on the [Meshtastic firmware](https://github.com/meshtastic/firmware) | GPL-3.0-only |
| `meshcore/variants/...` (board, display, target, `ui-*`, `platformio.ini`), `meshcore/patches/` | based on [MeshCore](https://github.com/meshcore-dev/MeshCore) | MIT, see [LICENSES/MIT-MeshCore.txt](LICENSES/MIT-MeshCore.txt) |

Each source file carries an `SPDX-License-Identifier` line. The MIT-licensed MeshCore-derived files keep
MeshCore's copyright notice; they may be used under MIT on their own (for example upstream in MeshCore).

## Release binaries

The firmware images attached to the GitHub releases are built from:

| Image | Upstream base | Plus |
|---|---|---|
| `meshtastic-*.bin` | Meshtastic firmware `develop` @ `85b787764` (v2.8.3.65961e2 + 61 commits) | `meshtastic/variants/...` and `meshtastic/patches/*.patch` from this repository at the release tag |
| `meshcore-*.bin` | MeshCore `main` @ `0ec90837` (room-server-v1.19.0 + 4 commits) | `meshcore/variants/...` and `meshcore/patches/*.patch` from this repository at the release tag |

Both images are distributed under GPL-3.0 (the MeshCore image contains GPL-3.0 code from `shared/`).
The **complete corresponding source** is this repository at the release tag together with the upstream
commits above; the build steps are described in the [README](README.md#building-from-source).
The images also contain third-party components that come with the upstream projects (ESP-IDF / Arduino-ESP32,
RadioLib, NimBLE and others), each under its own license as shipped in the upstream repositories.

## Trademarks

Mesh-Station is an independent hobby project. It is **not affiliated with or endorsed by** Meshtastic LLC,
the MeshCore project or M5Stack. "Meshtastic" is a registered trademark of Meshtastic LLC; the name is used
here only to describe compatibility.
