#!/usr/bin/env python3
"""Build ETF release/dev bundles from CI artifacts.

The build jobs upload the platform modules plus version.json. This script
assembles the canonical universal client pak, per-platform server bundles, a
combined zip, a manifest, and SHA256SUMS.

Usage:
    python ci/package.py --artifacts artifacts --output dist --channel dev
    python ci/package.py --artifacts artifacts --output dist --channel stable --require-release
"""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import sys
import zipfile
from pathlib import Path

ZIP_DATE = (1980, 1, 1, 0, 0, 0)
ZIP_SUFFIXES = (".dll", ".so", ".dylib")
SPECIAL_BINARIES = {"cgame_mac", "ui_mac", "qagame_mac"}
OWNED_OUTPUT_PREFIXES = ("etf-", "zetf_client.pk3", "manifest.json", "SHA256SUMS")


def fail(message: str) -> None:
    print(f"error: {message}", file=sys.stderr)
    raise SystemExit(1)


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def write_zip(path: Path, entries: list[tuple[str, bytes]]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as archive:
        for arcname, data in sorted(entries, key=lambda item: item[0]):
            info = zipfile.ZipInfo(arcname, date_time=ZIP_DATE)
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = 0o644 << 16
            archive.writestr(info, data)


def safe_component(value: str) -> str:
    return re.sub(r"[^A-Za-z0-9._-]+", "-", value).strip("-")


def classify_server(name: str) -> str | None:
    lower = name.lower()
    if lower == "qagame_mp_x86.dll":
        return "win32"
    if lower == "qagame_mp_x64.dll":
        return "win64"
    if lower == "qagame_mp_arm64.dll":
        return "win-arm64"
    if lower == "qagame.mp.i386.so":
        return "linux-x86"
    if lower == "qagame.mp.x86_64.so":
        return "linux-x64"
    if lower == "qagame.mp.aarch64.so":
        return "linux-arm64"
    if lower == "qagame_mac":
        return "macos"
    return None


def load_version(artifacts: Path) -> dict:
    version_files = sorted(artifacts.rglob("version.json"))
    if not version_files:
        fail("no version.json found in artifacts; did the build upload build/etf/version.json?")

    version = json.loads(version_files[0].read_text())
    for path in version_files[1:]:
        other = json.loads(path.read_text())
        if other != version:
            fail(f"version.json mismatch: {version_files[0]} vs {path}")
    return version


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--artifacts", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--channel", choices=("dev", "stable"), default="dev")
    parser.add_argument("--require-release", action="store_true")
    args = parser.parse_args()

    if not args.artifacts.is_dir():
        fail(f"artifact directory does not exist: {args.artifacts}")

    version = load_version(args.artifacts)
    release = str(version.get("release", ""))
    build = str(version.get("build", ""))
    is_release = bool(version.get("is_release"))
    compat = version.get("compat")

    if not release or not build or not isinstance(compat, int):
        fail("version.json is missing release/build/compat")

    if args.require_release:
        if args.channel != "stable":
            fail("--require-release requires --channel stable")
        if not is_release or release.endswith("-dev"):
            fail(f"refusing to package non-release build: release={release} is_release={is_release}")

    all_files = [path for path in args.artifacts.rglob("*") if path.is_file()]
    client_files: list[Path] = []
    server_files: list[Path] = []

    for path in all_files:
        name = path.name
        lower = name.lower()
        if lower == "version.json":
            continue
        if lower.startswith(("cgame", "ui")) and (lower.endswith(ZIP_SUFFIXES) or lower in SPECIAL_BINARIES):
            client_files.append(path)
        elif lower.startswith("qagame") and (lower.endswith(ZIP_SUFFIXES) or lower in SPECIAL_BINARIES):
            server_files.append(path)

    if not client_files:
        fail("no cgame/ui binaries found in artifacts")

    basenames = [path.name for path in client_files + server_files]
    if len(basenames) != len(set(basenames)):
        fail("duplicate module names in artifacts; check which platform uploaded the wrong file")

    version_bytes = json.dumps(version, indent=2, sort_keys=True).encode() + b"\n"
    stem = release if is_release else f"{release}.{build}"
    stem = safe_component(stem)

    args.output.mkdir(parents=True, exist_ok=True)
    for path in args.output.iterdir():
        if path.is_file() and path.name.startswith(OWNED_OUTPUT_PREFIXES):
            path.unlink()

    pak_name = "zetf_client.pk3" if is_release else f"etf-{stem}-client.pk3"
    pak_path = args.output / pak_name
    pak_entries = [(path.name, path.read_bytes()) for path in client_files]
    pak_entries.append(("version.json", version_bytes))
    write_zip(pak_path, pak_entries)

    client_zip = args.output / f"etf-{stem}-client.zip"
    write_zip(client_zip, [("etf/zetf_client.pk3", pak_path.read_bytes())])

    server_bundles: list[tuple[str, Path, Path]] = []
    for path in sorted(server_files, key=lambda item: item.name):
        platform = classify_server(path.name)
        if platform is None:
            fail(f"cannot determine platform for server module: {path.name}")
        archive = args.output / f"etf-{stem}-server-{platform}.zip"
        write_zip(
            archive,
            [
                (f"etf/{path.name}", path.read_bytes()),
                ("etf/version.json", version_bytes),
            ],
        )
        server_bundles.append((platform, archive, path))

    full_zip = args.output / f"etf-{stem}-full.zip"
    full_entries = [
        ("etf/zetf_client.pk3", pak_path.read_bytes()),
        ("etf/version.json", version_bytes),
    ]
    full_entries.extend((f"etf/{path.name}", path.read_bytes()) for path in server_files)
    write_zip(full_zip, full_entries)

    manifest_files = [
        {
            "name": pak_path.name,
            "role": "client-pak",
            "sha256": sha256_file(pak_path),
            "size": pak_path.stat().st_size,
        },
        {
            "name": client_zip.name,
            "role": "client-bundle",
            "sha256": sha256_file(client_zip),
            "size": client_zip.stat().st_size,
        },
    ]
    for platform, archive, module in server_bundles:
        manifest_files.append(
            {
                "name": archive.name,
                "role": "server",
                "platform": platform,
                "sha256": sha256_file(archive),
                "size": archive.stat().st_size,
                "module": module.name,
                "module_sha256": sha256_file(module),
                "module_size": module.stat().st_size,
            }
        )
    manifest_files.append(
        {
            "name": full_zip.name,
            "role": "full",
            "sha256": sha256_file(full_zip),
            "size": full_zip.stat().st_size,
        }
    )

    manifest = {
        "schema": 1,
        "product": "etf",
        "channel": args.channel,
        "release": release,
        "compat": compat,
        "build": build,
        "git": version.get("git", ""),
        "is_release": int(is_release),
        "files": manifest_files,
    }
    (args.output / "manifest.json").write_text(json.dumps(manifest, indent=2, sort_keys=True) + "\n")

    checksum_files = sorted(
        path
        for path in args.output.iterdir()
        if path.is_file() and path.name not in ("SHA256SUMS",)
    )
    sums = "\n".join(f"{sha256_file(path)}  {path.name}" for path in checksum_files) + "\n"
    (args.output / "SHA256SUMS").write_text(sums)

    print(f"packaged {release} ({build}) -> {args.output}")
    print(f"  client modules: {len(client_files)}")
    print(f"  server modules: {len(server_files)}")
    for _, archive, _ in server_bundles:
        print(f"  server bundle: {archive.name}")


if __name__ == "__main__":
    main()
