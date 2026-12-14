#!/usr/bin/env python3
"""Build the single ETF bundle from CI artifacts.

The build jobs upload the platform modules plus version.json. This script
assembles one universal client pak, folds in every available qagame module,
and emits a single installable zip plus manifest and checksums.

Usage:
    python ci/package.py --artifacts artifacts --output dist --channel dev
    python ci/package.py --artifacts artifacts --output dist --channel stable --require-release
"""

from __future__ import annotations

import argparse
import hashlib
import io
import json
import re
import sys
import urllib.request
import zipfile
from pathlib import Path

ZIP_DATE = (1980, 1, 1, 0, 0, 0)
ZIP_SUFFIXES = (".dll", ".so", ".dylib")
SPECIAL_BINARIES = {"cgame_mac", "ui_mac", "qagame_mac"}
OWNED_OUTPUT_PREFIXES = ("etf-", "zetf_client.pk3", "manifest.json", "SHA256SUMS")


def fail(message: str) -> None:
    print(f"error: {message}", file=sys.stderr)
    raise SystemExit(1)


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def zip_bytes(entries: list[tuple[str, bytes]]) -> bytes:
    buffer = io.BytesIO()
    with zipfile.ZipFile(buffer, "w", zipfile.ZIP_DEFLATED) as archive:
        for arcname, data in sorted(entries, key=lambda item: item[0]):
            info = zipfile.ZipInfo(arcname, date_time=ZIP_DATE)
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = 0o644 << 16
            archive.writestr(info, data)
    return buffer.getvalue()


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


def load_pak6(lock: dict, local_path: Path | None) -> bytes:
    if local_path:
        data = local_path.read_bytes()
    else:
        request = urllib.request.Request(lock["url"], headers={"User-Agent": "etf-packager"})
        try:
            with urllib.request.urlopen(request, timeout=60) as response:
                data = response.read()
        except Exception as error:
            fail(f"could not download pak6 {lock['release']} from {lock['url']}: {error}")

    actual = sha256_bytes(data)
    if actual.lower() != str(lock["sha256"]).lower():
        fail(
            f"pak6 sha256 mismatch for {lock['release']}: expected {lock['sha256']}, got {actual}"
        )
    return data


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--artifacts", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--channel", choices=("dev", "stable"), default="dev")
    parser.add_argument("--require-release", action="store_true")
    parser.add_argument(
        "--pak6-lock",
        type=Path,
        default=Path(__file__).resolve().parent / "pak6.lock.json",
    )
    parser.add_argument("--pak6-file", type=Path, help="use a local pak6 file instead of downloading the lock URL")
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

    pak6_pin = None
    if args.pak6_lock.is_file():
        pak6_pin = json.loads(args.pak6_lock.read_text())
        for key in ("release", "url", "sha256"):
            if not pak6_pin.get(key):
                fail(f"pak6 lock is missing {key}: {args.pak6_lock}")
        if not re.fullmatch(r"[0-9a-fA-F]{64}", str(pak6_pin["sha256"])):
            fail(f"pak6 lock has an invalid sha256: {args.pak6_lock}")

    if args.pak6_file and not pak6_pin:
        fail("--pak6-file requires a pak6 lock")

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
    pak6_bytes = load_pak6(pak6_pin, args.pak6_file) if pak6_pin else None

    pak_entries = [(path.name, path.read_bytes()) for path in client_files]
    pak_entries.append(("version.json", version_bytes))
    pak_bytes = zip_bytes(pak_entries)

    bundle_entries = [
        ("etf/zetf_client.pk3", pak_bytes),
        ("etf/version.json", version_bytes),
    ]
    bundle_entries.extend((f"etf/{path.name}", path.read_bytes()) for path in server_files)
    if pak6_bytes is not None:
        bundle_entries.append(("etf/etf_pak6.pk3", pak6_bytes))
    bundle_bytes = zip_bytes(bundle_entries)

    args.output.mkdir(parents=True, exist_ok=True)
    for path in args.output.iterdir():
        if path.is_file() and path.name.startswith(OWNED_OUTPUT_PREFIXES):
            path.unlink()

    bundle_name = f"etf-{stem}.zip"
    bundle_path = args.output / bundle_name
    bundle_path.write_bytes(bundle_bytes)

    content = [
        {
            "path": "etf/zetf_client.pk3",
            "sha256": sha256_bytes(pak_bytes),
            "size": len(pak_bytes),
        }
    ]
    for path in sorted(server_files, key=lambda item: item.name):
        platform = classify_server(path.name)
        if platform is None:
            fail(f"cannot determine platform for server module: {path.name}")
        content.append(
            {
                "path": f"etf/{path.name}",
                "platform": platform,
                "sha256": sha256_file(path),
                "size": path.stat().st_size,
            }
        )
    if pak6_bytes is not None:
        content.append(
            {
                "path": "etf/etf_pak6.pk3",
                "sha256": sha256_bytes(pak6_bytes),
                "size": len(pak6_bytes),
            }
        )
    content.append(
        {
            "path": "etf/version.json",
            "sha256": sha256_bytes(version_bytes),
            "size": len(version_bytes),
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
        "files": [
            {
                "name": bundle_name,
                "role": "bundle",
                "sha256": sha256_bytes(bundle_bytes),
                "size": len(bundle_bytes),
            }
        ],
        "content": content,
    }
    if pak6_pin:
        manifest["assets"] = {"pak6": pak6_pin}
    manifest_path = args.output / "manifest.json"
    manifest_path.write_text(json.dumps(manifest, indent=2, sort_keys=True) + "\n")

    checksum_files = sorted(path for path in args.output.iterdir() if path.is_file() and path.name != "SHA256SUMS")
    sums = "\n".join(f"{sha256_file(path)}  {path.name}" for path in checksum_files) + "\n"
    (args.output / "SHA256SUMS").write_text(sums)

    print(f"packaged {release} ({build}) -> {args.output}")
    print(f"  bundle: {bundle_name}")
    print(f"  client modules: {len(client_files)}")
    print(f"  server modules: {len(server_files)}")
    if pak6_bytes is not None:
        print(f"  pak6: bundled {pak6_pin['release']}")
    elif pak6_pin:
        print(f"  pak6 pin: {pak6_pin['release']} (not bundled)")
    else:
        print("  pak6: not pinned")


if __name__ == "__main__":
    main()
