#!/usr/bin/env python3
"""Validate that a release tag matches VERSION.txt and is annotated."""

from __future__ import annotations

import re
import subprocess
import sys
from pathlib import Path


def fail(message: str) -> None:
    print(f"error: {message}", file=sys.stderr)
    raise SystemExit(1)


def main() -> None:
    if len(sys.argv) != 2:
        fail("usage: check_version.py <tag>")

    tag = sys.argv[1]
    text = Path("VERSION.txt").read_text()
    values = {key: value for key, value in re.findall(r"^VERSION_(\w+) (\S+)", text, re.M)}
    missing = {"MAJOR", "MINOR", "PATCH"} - values.keys()
    if missing:
        fail(f"VERSION.txt is missing {', '.join(sorted(missing))}")

    release = f"{values['MAJOR']}.{values['MINOR']}.{values['PATCH']}"
    expected = f"v{release}"
    if tag != expected:
        fail(f"tag {tag} does not match VERSION.txt ({expected})")

    tag_type = subprocess.check_output(["git", "cat-file", "-t", tag], text=True).strip()
    if tag_type != "tag":
        fail(f"{tag} is a lightweight tag; use an annotated release tag")


if __name__ == "__main__":
    main()
