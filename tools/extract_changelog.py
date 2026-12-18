#!/usr/bin/env python3
"""Extract release notes for a given git tag from CHANGELOG.md.

Matches headings such as:
  ## [0.8.0] - 2026-12-19
  ## 0.8.0
  ## [v0.8.0]

Exits with code 0 when a non-empty section is found, or code 2 when no
matching section exists (so CI can fall back to GitHub auto-generated notes).
"""

import argparse
import re
import sys


def extract(text: str, tag: str) -> str:
    ver = tag.strip()
    if ver.startswith(("v", "V")):
        ver = ver[1:]
    if not ver:
        return ""

    heading_re = re.compile(
        rf"^##\s+\[?v?{re.escape(ver)}\]?(?:\s|$)",
        re.IGNORECASE,
    )
    next_heading_re = re.compile(r"^##\s+")

    lines = text.splitlines()
    start = None
    for idx, line in enumerate(lines):
        if heading_re.match(line):
            start = idx + 1
            break
    if start is None:
        return ""

    end = len(lines)
    for idx in range(start, len(lines)):
        if next_heading_re.match(lines[idx]):
            end = idx
            break

    body = "\n".join(lines[start:end]).strip()
    return body + "\n" if body else ""


def main() -> int:
    parser = argparse.ArgumentParser(description="Extract version notes from CHANGELOG.md")
    parser.add_argument("changelog", help="Path to CHANGELOG.md")
    parser.add_argument("tag", help="Git tag name (e.g. 0.8.0 or v0.8.0)")
    parser.add_argument("-o", "--output", help="Write extracted notes to file instead of stdout")
    args = parser.parse_args()

    try:
        with open(args.changelog, "r", encoding="utf-8") as f:
            text = f.read()
    except OSError as exc:
        sys.stderr.write(f"Failed to read {args.changelog}: {exc}\n")
        return 2

    body = extract(text, args.tag)
    if not body:
        sys.stderr.write(f"No changelog section found for tag '{args.tag}' in {args.changelog}\n")
        return 2

    if args.output:
        with open(args.output, "w", encoding="utf-8", newline="\n") as f:
            f.write(body)
    else:
        sys.stdout.write(body)
    return 0


if __name__ == "__main__":
    sys.exit(main())
