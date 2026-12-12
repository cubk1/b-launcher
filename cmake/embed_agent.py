#!/usr/bin/env python3
"""Repack assets/launcher-agent.jar as a ZIP_STORED jar and embed it (optionally gzipped)."""

import gzip
import io
import pathlib
import sys
import zipfile

PER_LINE = 32


def repack_stored_jar(raw_jar: bytes) -> bytes:
    buf = io.BytesIO()
    with zipfile.ZipFile(io.BytesIO(raw_jar), "r") as zin:
        with zipfile.ZipFile(buf, "w", compression=zipfile.ZIP_STORED) as zout:
            for info in zin.infolist():
                out_info = zipfile.ZipInfo(filename=info.filename, date_time=info.date_time)
                out_info.compress_type = zipfile.ZIP_STORED
                out_info.create_system = info.create_system
                out_info.external_attr = info.external_attr
                out_info.flag_bits = info.flag_bits & ~0x08  # clear data-descriptor bit
                zout.writestr(out_info, zin.read(info.filename))
    return buf.getvalue()


def format_cpp(data: bytes) -> str:
    lines = ['#include "app/launch/EmbeddedAgent.h"', "", "namespace EmbeddedAgent {", ""]
    lines.append(f"    alignas(4) const unsigned char launcherAgent[{len(data)}] = {{")
    for start in range(0, len(data), PER_LINE):
        lines.append("        " + ",".join(str(b) for b in data[start:start + PER_LINE]) + ",")
    lines.append("    };")
    lines.append(f"    const unsigned int launcherAgentSize = {len(data)};")
    lines.append("")
    lines.append("}")
    return "\n".join(lines) + "\n"


def main() -> int:
    args = [arg for arg in sys.argv[1:] if arg != "--no-compress"]
    compress = "--no-compress" not in sys.argv[1:]
    if not args:
        print("usage: embed_agent.py <output.cpp> [stamp] [--no-compress]", file=sys.stderr)
        return 1

    root = pathlib.Path(__file__).resolve().parent.parent
    jar_path = root / "assets" / "launcher-agent.jar"
    stored = repack_stored_jar(jar_path.read_bytes())
    payload = gzip.compress(stored, compresslevel=9, mtime=0) if compress else stored
    text = format_cpp(payload)

    output = pathlib.Path(args[0])
    unchanged = output.exists() and output.read_text(encoding="utf-8") == text
    if not unchanged:
        output.parent.mkdir(parents=True, exist_ok=True)
        output.write_text(text, encoding="utf-8", newline="\n")
        print(f"wrote {output} (stored={len(stored)} B, embedded={len(payload)} B)")
    if len(args) > 1:
        stamp = pathlib.Path(args[1])
        stamp.parent.mkdir(parents=True, exist_ok=True)
        stamp.write_text("", encoding="utf-8")
    return 0


if __name__ == "__main__":
    sys.exit(main())
