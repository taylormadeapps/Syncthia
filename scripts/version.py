#!/usr/bin/env python3
"""Read the release number, sync the Audacity manifest and check staged inputs."""
import argparse
import json
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
VERSION_PATTERN = r"(?:0|[1-9][0-9]*)(?:\.(?:0|[1-9][0-9]*)){2}"
FILES = {"Start.qml", "Configure.qml", "Stop.qml", "Panel.qml", "Properties.qml",
         "manifest.json", "SyncthiaNative/qmldir", "SyncthiaNative/Daemon.qml"}
BINARIES = {"SyncthiaNative/libsyncthia.dylib", "SyncthiaNative/syncthia.dll"}


def read_version(root=ROOT):
    number = (root / "VERSION").read_text(encoding="utf-8").removesuffix("\n")
    if not re.fullmatch(VERSION_PATTERN, number):
        raise ValueError("VERSION must be exactly X.Y.Z with three decimal integers")
    return number


def sync_manifest(root=ROOT):
    path = root / "Syncthia/manifest.json"
    raw = path.read_text(encoding="utf-8")
    new = read_version(root)
    updated, count = re.subn(r'("version"\s*:\s*)"[^"]*"', rf'\g<1>"{new}"', raw)
    if count != 1 or json.loads(updated).get("version") != new:
        raise ValueError("Expected one top-level manifest version")
    if updated != raw:
        path.write_text(updated, encoding="utf-8")


def check_version(root=ROOT, tag=None):
    number = read_version(root)
    if tag is not None and tag != number:
        raise ValueError(f"Tag {tag!r} must match VERSION {number}")
    manifest = json.loads((root / "Syncthia/manifest.json").read_text(encoding="utf-8"))
    if not isinstance(manifest, dict) or manifest.get("version") != number:
        raise ValueError("Stale manifest. Run python3 -B scripts/version.py sync")
    history = (root / "HISTORY.md").read_text(encoding="utf-8")
    entries = re.findall(r"^## (\S+)(?: — (.+))?$", history, re.MULTILINE)
    if not entries or entries[0][0] != number:
        raise ValueError(f"Add a HISTORY.md entry for {number} at the top")
    if any(not re.fullmatch(VERSION_PATTERN, item) for item, _ in entries):
        raise ValueError("Use X.Y.Z for every HISTORY.md entry")
    versions = [tuple(map(int, item.split("."))) for item, _ in entries]
    if any(a <= b for a, b in zip(versions, versions[1:])):
        raise ValueError("HISTORY.md needs unique, newest-first releases")
    return number


def check_payload(folder, root=ROOT):
    if folder.is_symlink() or not folder.is_dir():
        raise ValueError(f"Expected a staged Syncthia directory at {folder}")
    files = set()
    for path in folder.rglob("*"):
        relative = path.relative_to(folder).as_posix()
        if path.is_symlink() or (hasattr(path, "is_junction") and path.is_junction()):
            raise ValueError(f"Links are forbidden in a payload: {relative}")
        if relative == "SyncthiaNative" and path.is_dir():
            continue
        if not path.is_file() or path.stat().st_size == 0:
            raise ValueError(f"Unexpected directory, special file or empty file: {relative}")
        files.add(relative)
    if len(files & BINARIES) != 1 or files - BINARIES != FILES:
        raise ValueError(f"Unexpected payload. Missing {sorted(FILES-files)}, "
                         f"extra {sorted(files-FILES-BINARIES)}, binaries {sorted(files & BINARIES)}")
    for name in sorted(FILES):
        if (root / "Syncthia" / name).read_bytes() != (folder / name).read_bytes():
            raise ValueError(f"Payload does not match this checkout: {name}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    check = sub.add_parser("check", help="Verify version, history, optional Git tag and staged files")
    check.add_argument("--tag")
    check.add_argument("--payload", type=Path)
    sub.add_parser("sync", help="Copy VERSION into the Audacity manifest")
    args = parser.parse_args()
    if args.command == "sync":
        sync_manifest()
        print(read_version())
    else:
        number = check_version(tag=args.tag)
        if args.payload is not None:
            check_payload(args.payload)
        print(number)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError) as error:
        sys.exit(f"Version check failed: {error}")
