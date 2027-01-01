#!/usr/bin/env python3
"""Prepare verified installers or compare a GitHub download with the local originals."""
import argparse
import hashlib
from pathlib import Path
import subprocess
import sys

from version import ROOT, check_version


def inventory(directory, number, require_sums):
    if not directory.is_dir() or directory.is_symlink():
        raise ValueError("Supply a dedicated release directory")
    entries = {path.name for path in directory.iterdir()}
    if require_sums:
        if "SHA256SUMS" not in entries:
            raise ValueError("Missing SHA256SUMS")
        entries.remove("SHA256SUMS")
    names = {f"Syncthia-{number}-macOS-arm64.pkg",
             f"Syncthia-{number}-Windows-x64.exe",
             f"Syncthia-{number}-Windows-arm64.exe"}
    if not entries or not entries <= names:
        raise ValueError(f"Expected only installers for {number}, found {sorted(entries)}")
    for path in directory.iterdir():
        if path.is_symlink() or not path.is_file() or not path.stat().st_size:
            raise ValueError(f"Invalid release asset {path.name}")
    return [directory / name for name in sorted(entries)]


def sums(paths):
    return "".join(f"{hashlib.sha256(p.read_bytes()).hexdigest()}  {p.name}\n" for p in paths).encode("ascii")


def verify_installer(path):
    if path.suffix == ".pkg":
        command = [ROOT / "packaging/macos/build.sh"]
    else:
        command = [sys.executable, "-B", ROOT / "packaging/windows/build.py"]
    subprocess.run([*command, "--verify", path.resolve()], check=True)


def prepare(assets, number):
    paths = inventory(assets, number, False)
    before = sums(paths)
    for path in paths:
        verify_installer(path)
    if before != sums(inventory(assets, number, False)):
        raise ValueError("Installer bytes changed during verification")
    with (assets / "SHA256SUMS").open("xb") as stream:
        stream.write(before)
    print(before.decode("ascii"), end="")


def compare(assets, download, number):
    if download.samefile(assets):
        raise ValueError("Supply an independent GitHub download")
    expected = sums(inventory(assets, number, True))
    actual = sums(inventory(download, number, True))
    if expected != actual or any((folder / "SHA256SUMS").read_bytes() != expected
                                 for folder in (assets, download)):
        raise ValueError("Installer list, bytes or SHA256SUMS differ")
    print("Downloaded assets match the verified local files.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    for command in ("prepare", "compare"):
        sub = commands.add_parser(command)
        sub.add_argument("--tag", required=True)
        sub.add_argument("--assets", required=True, type=Path)
        if command == "compare":
            sub.add_argument("--download", required=True, type=Path)
    args = parser.parse_args()
    number = check_version(tag=args.tag)
    if args.command == "prepare":
        prepare(args.assets, number)
    else:
        compare(args.assets, args.download, number)


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, subprocess.CalledProcessError) as error:
        sys.exit(f"Release verification failed: {error}")
