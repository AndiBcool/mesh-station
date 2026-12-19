# SPDX-License-Identifier: GPL-3.0-only
# Copyright (c) 2026 AndiBcool (Mesh-Station)
"""Bettet webui/index.html (gzip) als C-Array in die Meshtastic-Variante ein.

Aufruf (nach jeder Aenderung an index.html, vor dem Bauen):
    python webui/embed_webui.py

Schreibt webui/index.html.gz (zum Hochladen per /upload, optional) und
meshtastic/variants/esp32s3/diy/esp32s3_devkitc_m5cap1262/meshstation_webui.h.
ContentHandler.cpp (meshtastic/patches/meshstation-web.patch) liefert die eingebettete
Seite unter "/" und "/index.html" aus.
"""
import gzip
import hashlib
from pathlib import Path

root = Path(__file__).resolve().parent.parent
html = (root / "webui" / "index.html").read_bytes()
gz = gzip.compress(html, 9, mtime=0)  # mtime=0: gleiche Seite -> gleiche Datei
(root / "webui" / "index.html.gz").write_bytes(gz)

lines = []
for i in range(0, len(gz), 20):
    lines.append("    " + ",".join(f"0x{b:02x}" for b in gz[i:i + 20]) + ",")
etag = hashlib.sha1(gz).hexdigest()[:12]
header = f"""#pragma once
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 AndiBcool (Mesh-Station)
// Automatisch erzeugt von webui/embed_webui.py - nicht von Hand aendern.
// Quelle: webui/index.html ({len(html)} Bytes, gzip {len(gz)} Bytes)
#include <stddef.h>
#include <stdint.h>

#define MESHSTATION_WEBUI_ETAG "\\"{etag}\\""
static const size_t MESHSTATION_WEBUI_GZ_LEN = {len(gz)};
static const uint8_t MESHSTATION_WEBUI_GZ[] = {{
{chr(10).join(lines)}
}};
"""
out = root / "meshtastic" / "variants" / "esp32s3" / "diy" / "esp32s3_devkitc_m5cap1262" / "meshstation_webui.h"
out.write_text(header, encoding="utf-8", newline="\n")
print(f"{out.relative_to(root)}: {len(gz)} Bytes gzip")
