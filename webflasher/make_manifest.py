# SPDX-License-Identifier: GPL-3.0-only
# Copyright (c) 2026 AndiBcool (Mesh-Station)
"""Builds the web flasher site: copies index.html and the release images, writes manifest.json.

Usage:
    python webflasher/make_manifest.py <dir with release .bin files> <output dir> <version>

Expected files (as attached to the GitHub releases):
    meshtastic-*-factory-usb.bin   -> offset 0x0      (bootloader, partition table, otadata, Meshtastic in app0)
    meshcore-*-update.bin          -> offset 0x610000 (MeshCore in app1)
"""
import glob
import json
import os
import shutil
import sys

OFFSET_MESHTASTIC = 0x0
OFFSET_MESHCORE = 0x610000


def pick(src, pattern):
    hits = sorted(glob.glob(os.path.join(src, pattern)))
    if len(hits) != 1:
        sys.exit(f"expected exactly one file for {pattern} in {src}, found {len(hits)}")
    return hits[0]


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    src, out, version = sys.argv[1], sys.argv[2], sys.argv[3].lstrip("v")
    mt = pick(src, "meshtastic-*-factory-usb.bin")
    mc = pick(src, "meshcore-*-update.bin")

    fw_dir = os.path.join(out, "firmware")
    os.makedirs(fw_dir, exist_ok=True)
    for f in (mt, mc):
        shutil.copy2(f, fw_dir)
    here = os.path.dirname(os.path.abspath(__file__))
    shutil.copy2(os.path.join(here, "index.html"), out)

    manifest = {
        "name": "Mesh-Station (Meshtastic + MeshCore)",
        "version": version,
        "new_install_prompt_erase": True,
        "builds": [
            {
                "chipFamily": "ESP32-S3",
                "parts": [
                    {"path": "firmware/" + os.path.basename(mt), "offset": OFFSET_MESHTASTIC},
                    {"path": "firmware/" + os.path.basename(mc), "offset": OFFSET_MESHCORE},
                ],
            }
        ],
    }
    with open(os.path.join(out, "manifest.json"), "w", encoding="utf-8") as fh:
        json.dump(manifest, fh, indent=2)
    print(f"site in {out}: version {version}, {os.path.basename(mt)} @0x0, {os.path.basename(mc)} @0x610000")


if __name__ == "__main__":
    main()
