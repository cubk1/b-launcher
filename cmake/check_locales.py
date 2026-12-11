#!/usr/bin/env python3
"""Validate assets/locales/*.json consistency and src/ translation key references."""

import json
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
LOCALES_DIR = ROOT / "assets" / "locales"
BASE_LOCALE = "zh-CN"

PLACEHOLDER_RE = re.compile(r"(?<!\{)\{(\d+)(?::[^}]*)?\}(?!\})")
TR_CALL_RE = re.compile(r'\b(?:tr|trf|trw|trwf|trKey|key)\s*\(\s*"([A-Za-z0-9_.-]+)"')


def fnv1a_32(text: str) -> int:
    h = 2166136261
    for b in text.encode("utf-8"):
        h ^= b
        h = (h * 16777619) & 0xFFFFFFFF
    return h


def placeholders(text: str) -> set[str]:
    return set(PLACEHOLDER_RE.findall(text))


def main() -> int:
    errors: list[str] = []
    files = sorted(LOCALES_DIR.glob("*.json"))
    if not files:
        print(f"ERROR: no locale files in {LOCALES_DIR}", file=sys.stderr)
        return 1

    catalogs: dict[str, dict[str, str]] = {}
    for path in files:
        name = path.stem
        try:
            data = json.loads(path.read_text(encoding="utf-8"))
        except Exception as exc:
            errors.append(f"{path.name}: invalid JSON ({exc})")
            continue
        if not isinstance(data, dict):
            errors.append(f"{path.name}: root must be a JSON object")
            continue
        for k, v in data.items():
            if not isinstance(k, str) or not isinstance(v, str):
                errors.append(f"{path.name}: key {k!r} must map string -> string")
        catalogs[name] = data

    if BASE_LOCALE not in catalogs:
        errors.append(f"Missing base locale {BASE_LOCALE}.json")
    else:
        base = catalogs[BASE_LOCALE]
        base_keys = set(base.keys())
        seen_hashes: dict[int, str] = {}
        for k in sorted(base_keys):
            if not base[k]:
                errors.append(f"{BASE_LOCALE}.json[{k}]: empty translation value")
            h = fnv1a_32(k)
            if h == 0:
                errors.append(f"{BASE_LOCALE}.json[{k}]: FNV-1a hash is 0 (reserved)")
            elif h in seen_hashes:
                errors.append(f"FNV-1a collision (0x{h:08x}): {seen_hashes[h]!r} vs {k!r}")
            else:
                seen_hashes[h] = k
        for name, data in catalogs.items():
            if name == BASE_LOCALE:
                continue
            keys = set(data.keys())
            missing = sorted(base_keys - keys)
            extra = sorted(keys - base_keys)
            if missing:
                errors.append(f"{name}.json: {len(missing)} missing keys: {missing[:10]}")
            if extra:
                errors.append(f"{name}.json: {len(extra)} extra keys: {extra[:10]}")
            for k in sorted(base_keys & keys):
                p_base = placeholders(base[k])
                p_other = placeholders(data[k])
                if p_base != p_other:
                    errors.append(f"{name}.json[{k}]: placeholder mismatch {sorted(p_other)} != {sorted(p_base)}")

        # Scan C++ sources for tr*/trKey/key literal references and orphan keys.
        referenced: set[str] = set()
        for src in (ROOT / "src").rglob("*"):
            if src.suffix not in (".cpp", ".h", ".hpp", ".mm"):
                continue
            text = src.read_text(encoding="utf-8", errors="ignore")
            for m in TR_CALL_RE.finditer(text):
                key = m.group(1)
                referenced.add(key)
                if key not in base_keys:
                    line = text.count("\n", 0, m.start()) + 1
                    rel = src.relative_to(ROOT).as_posix()
                    errors.append(f"{rel}:{line}: unknown translation key {key!r}")
            # Also count plain quoted occurrences for indirect tables (e.g. SUPPORTED / Option tables).
            for k in base_keys - referenced:
                if f'"{k}"' in text:
                    referenced.add(k)

        orphans = sorted(base_keys - referenced)
        if orphans:
            errors.append(f"{len(orphans)} unused (orphan) translation key(s): {orphans[:10]}")

    if errors:
        for err in errors:
            print("ERROR:", err, file=sys.stderr)
        print(f"Locale validation FAILED with {len(errors)} error(s).", file=sys.stderr)
        return 1

    base_count = len(catalogs[BASE_LOCALE])
    print(f"Locale validation OK: {len(catalogs)} locales ({', '.join(sorted(catalogs))}), {base_count} keys each.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
