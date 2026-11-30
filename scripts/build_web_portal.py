#!/usr/bin/env python3
"""Generate gzipped PROGMEM Firmware/NHL_Goal_Light/WebPortal.h from Firmware/web_src/index.html."""

import gzip
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC_HTML = ROOT / "web_src" / "index.html"
OUT_H = ROOT / "NHL_Goal_Light" / "WebPortal.h"


def main() -> None:
    raw = SRC_HTML.read_bytes()
    # Deterministic gzip output (mtime=0) so repeated runs produce identical headers
    gz = gzip.compress(raw, compresslevel=9, mtime=0)

    lines = [
        "#pragma once",
        "#include <Arduino.h>",
        "",
        f"// Auto-generated from web_src/index.html ({len(raw)} bytes raw -> {len(gz)} bytes gzipped)",
        "// Regenerate with: python3 scripts/build_web_portal.py",
        f"const size_t INDEX_HTML_GZ_LEN = {len(gz)};",
        "const uint8_t INDEX_HTML_GZ[] PROGMEM = {",
    ]

    for i in range(0, len(gz), 16):
        chunk = ", ".join(f"0x{b:02x}" for b in gz[i : i + 16])
        comma = "," if (i + 16) < len(gz) else ""
        lines.append(f"  {chunk}{comma}")

    lines.append("};")
    lines.append("")

    OUT_H.write_text("\n".join(lines), encoding="utf-8")
    ratio = (1.0 - len(gz) / len(raw)) * 100.0 if raw else 0.0
    print(f"Generated {OUT_H.relative_to(ROOT)}: {len(raw):,} B -> {len(gz):,} B ({ratio:.1f}% saved)")


if __name__ == "__main__":
    main()
