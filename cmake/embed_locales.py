#!/usr/bin/env python3
"""Pack assets/locales/*.json into a single compact binary blob (EmbeddedLocales.cpp)."""

import gzip
import json
import os
import pathlib
import re
import struct
import sys

BASE_LOCALE = "zh-CN"
PREFERRED_ORDER = ("zh-CN", "zh-HK", "en-US")
PER_LINE = 32
PLACEHOLDER_RE = re.compile(r"(?<!\{)\{(\d+)(?::[^}]*)?\}(?!\})")


def fnv1a_32(text: str) -> int:
    h = 2166136261
    for b in text.encode("utf-8"):
        h ^= b
        h = (h * 16777619) & 0xFFFFFFFF
    return h


def encode_varint(value: int) -> bytes:
    out = bytearray()
    while True:
        byte = value & 0x7F
        value >>= 7
        if value:
            out.append(byte | 0x80)
        else:
            out.append(byte)
            return bytes(out)


def placeholders(text: str) -> set[str]:
    return set(PLACEHOLDER_RE.findall(text))


def load_and_validate(locales_dir: pathlib.Path) -> tuple[list[str], dict[str, dict[str, str]]]:
    files = sorted(locales_dir.glob("*.json"))
    if not files:
        raise RuntimeError(f"no locale files in {locales_dir}")

    catalogs: dict[str, dict[str, str]] = {}
    for path in files:
        data = json.loads(path.read_text(encoding="utf-8"))
        if not isinstance(data, dict):
            raise RuntimeError(f"{path.name}: root must be a JSON object")
        for k, v in data.items():
            if not isinstance(k, str) or not isinstance(v, str):
                raise RuntimeError(f"{path.name}: key {k!r} must map string -> string")
            if not k:
                raise RuntimeError(f"{path.name}: empty translation key is not allowed")
            if not v:
                raise RuntimeError(f"{path.name}: key {k!r} has empty translation value")
            if "\x00" in v:
                raise RuntimeError(f"{path.name}: key {k!r} contains NUL byte")
        catalogs[path.stem] = data

    if BASE_LOCALE not in catalogs:
        raise RuntimeError(f"missing base locale {BASE_LOCALE}.json")

    base = catalogs[BASE_LOCALE]
    base_keys = set(base.keys())
    for name, data in catalogs.items():
        if name == BASE_LOCALE:
            continue
        keys = set(data.keys())
        missing = sorted(base_keys - keys)
        extra = sorted(keys - base_keys)
        if missing:
            raise RuntimeError(f"{name}.json: missing {len(missing)} keys (e.g. {missing[:5]})")
        if extra:
            raise RuntimeError(f"{name}.json: extra {len(extra)} keys (e.g. {extra[:5]})")
        for k in sorted(base_keys):
            if placeholders(data[k]) != placeholders(base[k]):
                raise RuntimeError(f"{name}.json[{k}]: placeholder mismatch")

    ordered = [loc for loc in PREFERRED_ORDER if loc in catalogs]
    ordered += sorted(loc for loc in catalogs if loc not in ordered)
    return ordered, catalogs


def pack_blob(ordered_locales: list[str], catalogs: dict[str, dict[str, str]]) -> bytes:
    base = catalogs[ordered_locales[0]]
    keys = sorted(base.keys())
    hash_to_key: dict[int, str] = {}
    hashes: list[int] = []
    for k in keys:
        h = fnv1a_32(k)
        if h == 0:
            raise RuntimeError(f"key {k!r} hashes to reserved sentinel 0")
        if h in hash_to_key:
            raise RuntimeError(
                f"FNV-1a 32-bit hash collision (0x{h:08x}): {hash_to_key[h]!r} vs {k!r}"
            )
        hash_to_key[h] = k
        hashes.append(h)

    # Keep strings in alphabetical key order so related phrases stay adjacent for LZ77/LZMA.
    buf = bytearray()
    buf.extend(b"BLOC")
    buf.append(1)  # version 1
    buf.append(len(ordered_locales))
    buf.extend(encode_varint(len(keys)))

    for loc in ordered_locales:
        buf.extend(loc.encode("utf-8"))
        buf.append(0)

    for h in hashes:
        buf.extend(struct.pack("<I", h))

    for loc_idx, loc in enumerate(ordered_locales):
        cat = catalogs[loc]
        for k in keys:
            val = cat[k]
            # For non-base locales, omit entries identical to base locale (inherit at unpack).
            if loc_idx > 0 and val == base[k]:
                buf.append(0)
            else:
                buf.extend(val.encode("utf-8"))
                buf.append(0)

    return bytes(buf)


def format_cpp(data: bytes) -> str:
    lines = ['#include "core/base/EmbeddedLocales.h"', "", "namespace EmbeddedLocales {", ""]
    lines.append(f"    alignas(4) const unsigned char packed[{len(data)}] = {{")
    for start in range(0, len(data), PER_LINE):
        lines.append("        " + ",".join(str(b) for b in data[start:start + PER_LINE]) + ",")
    lines.append("    };")
    lines.append(f"    const unsigned int packedSize = {len(data)};")
    lines.append("")
    lines.append("}")
    return "\n".join(lines) + "\n"


def main() -> int:
    args = [arg for arg in sys.argv[1:] if arg != "--no-compress"]
    compress = "--no-compress" not in sys.argv[1:]
    if not args:
        print("usage: embed_locales.py <output.cpp> [stamp] [--no-compress]", file=sys.stderr)
        return 1

    root = pathlib.Path(__file__).resolve().parent.parent
    locales_dir = root / "assets" / "locales"
    ordered, catalogs = load_and_validate(locales_dir)
    raw = pack_blob(ordered, catalogs)
    payload = gzip.compress(raw, compresslevel=9, mtime=0) if compress else raw
    text = format_cpp(payload)

    output = pathlib.Path(args[0])
    unchanged = output.exists() and output.read_text(encoding="utf-8") == text
    if not unchanged:
        output.parent.mkdir(parents=True, exist_ok=True)
        output.write_text(text, encoding="utf-8", newline="\n")
        print(
            f"wrote {output} ({len(ordered)} locales, {len(catalogs[ordered[0]])} keys, "
            f"raw={len(raw)} B, embedded={len(payload)} B)"
        )
    if len(args) > 1:
        stamp = pathlib.Path(args[1])
        stamp.parent.mkdir(parents=True, exist_ok=True)
        stamp.write_text("", encoding="utf-8")
    return 0


if __name__ == "__main__":
    sys.exit(main())
