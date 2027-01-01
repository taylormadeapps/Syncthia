#!/usr/bin/env python3
"""Build and inspect an unsigned NSIS installer from a staged Windows extension."""

import argparse
import os
from pathlib import Path
import shutil
import signal
import struct
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
DLL = Path("SyncthiaNative/syncthia.dll")
DLL_ARCHITECTURES = {0x8664: "x64", 0xAA64: "arm64"}
STAGE = Path("$LOCALAPPDATA/Audacity/Audacity4/Syncthia.pending")
SCRATCH = "/private/tmp" if sys.platform == "darwin" else None


def require_dll_sections(data, start, count, exports):
    """A header with matching labels alone must never pass release inspection."""
    has_code = has_exports = False
    for index in range(count):
        section = start + index * 40
        address, length, pointer = struct.unpack_from("<III", data, section + 12)
        flags = struct.unpack_from("<I", data, section + 36)[0]
        if not length:
            continue
        if not pointer or pointer + length > len(data):
            raise ValueError("DLL section exceeds the file")
        if flags & 0x20000000 and flags & 0x20:  # executable code
            has_code = True
        if exports and address <= exports and exports + 40 <= address + length:
            has_exports = True
    if not has_code or not has_exports:
        raise ValueError("Missing executable code or export directory in DLL")


def check_pe(path, *, plugin):
    """Reject a wrong architecture, image type or embedded Authenticode signature."""
    data = path.read_bytes()

    def field(fmt, offset):
        return struct.unpack_from("<" + fmt, data, offset)[0]

    if not data.startswith(b"MZ") or len(data) < 64:
        raise ValueError(f"Missing PE header in {path.name}")
    pe = field("I", 60)
    if data[pe:pe+4] != b"PE\0\0":
        raise ValueError(f"Invalid PE header in {path.name}")
    optional = pe + 24
    # Both packages use the same 32-bit NSIS bootstrapper.
    machine = field("H", pe + 4)
    supported = machine in DLL_ARCHITECTURES if plugin else machine == 0x14C
    magic, directories = (0x20B, 112) if plugin else (0x10B, 96)
    flags = field("H", pe + 22)
    if (not supported or field("H", optional) != magic
            or not flags & 2 or bool(flags & 0x2000) != plugin):
        raise ValueError("Expected an x64 or ARM64 DLL" if plugin else "Expected an NSIS executable")
    size = field("H", pe + 20)
    count = field("H", pe + 6)
    if (size < directories + 40 or field("I", optional + directories - 4) < 5
            or not count or optional + size + count * 40 > len(data)):
        raise ValueError(f"Incomplete PE image in {path.name}")
    if field("Q", optional + directories + 4 * 8):
        raise ValueError(f"Windows assets must be unsigned: {path.name}")
    if plugin and any(name not in data for name in
                      (b"SyncthiaPlugin", b"qt_plugin_instance", b"qt_plugin_query_metadata_v2")):
        raise ValueError("Expected the Syncthia Qt 6 extension")
    if plugin:
        require_dll_sections(data, optional + size, count, field("I", optional + directories))
        return DLL_ARCHITECTURES[machine]


def installer_name(number, arch):
    return f"Syncthia-{number}-Windows-{arch}.exe"


def version(payload=None):
    args = [sys.executable, "-B", ROOT / "scripts/version.py", "check"]
    if payload is not None:
        args.extend(["--payload", payload])
    output = subprocess.check_output(args, text=True).strip()
    if any(int(component) > 65535 for component in output.split(".")):
        raise ValueError("Windows file version components must fit in 16 bits")
    return output


def verify(installer, unpacked, source=None):
    number = version()
    if (installer.name not in {installer_name(number, arch) for arch in DLL_ARCHITECTURES.values()}
            or installer.is_symlink() or not installer.is_file()):
        raise ValueError("Expected the Windows installer for the current version")
    check_pe(installer, plugin=False)
    if (number + "\0").encode("utf-16-le") not in installer.read_bytes():
        raise ValueError("Windows file version is missing or stale")
    tool = shutil.which("7zz") or shutil.which("7z")
    if not tool:
        raise ValueError("Install 7-Zip and put 7zz or 7z on PATH")
    subprocess.run([tool, "x", "-y", f"-o{unpacked}", installer], check=True,
                   stdout=subprocess.DEVNULL)
    extracted = unpacked / STAGE
    extras = set()
    for path in unpacked.rglob("*"):
        if path.is_symlink() or (hasattr(path, "is_junction") and path.is_junction()):
            raise ValueError("Link in NSIS archive")
        if path.is_file() and extracted not in path.parents:
            extras.add(path.relative_to(unpacked))
    if extras != {Path("$PLUGINSDIR/System.dll")}:
        raise ValueError(f"Unexpected NSIS support files: {sorted(extras)}")
    uninstaller = extracted / "Uninstall.exe"
    check_pe(uninstaller, plugin=False)
    uninstaller.unlink()
    if version(extracted) != number:
        raise ValueError("Extracted manifest version mismatch")
    arch = check_pe(extracted / DLL, plugin=True)
    if installer.name != installer_name(number, arch):
        raise ValueError(f"Installer filename does not match the extracted {arch} DLL")
    if source and (source / DLL).read_bytes() != (extracted / DLL).read_bytes():
        raise ValueError("NSIS DLL payload mismatch")


def build(payload, destination):
    if payload.resolve() in (destination.resolve(), *destination.resolve().parents):
        raise ValueError("Keep installer output outside the staged extension")
    number = version(payload)
    if not (payload / DLL).is_file():
        raise ValueError("Expected SyncthiaNative/syncthia.dll from a Windows build")
    with tempfile.TemporaryDirectory(prefix="syncthia-win-", dir=SCRATCH) as work:
        work = Path(work)
        source = work / "Syncthia"
        shutil.copytree(payload, source, symlinks=True)
        if version(source) != number:
            raise ValueError("Version changed while staging")
        arch = check_pe(source / DLL, plugin=True)
        out = destination / installer_name(number, arch)
        if payload.resolve() in out.resolve().parents:
            raise ValueError("Keep installer output outside the extension payload")
        if out.exists() or out.is_symlink():
            raise FileExistsError(f"Existing artifact: {out}")
        shutil.copyfile(HERE / "installer.nsi", work / "installer.nsi")
        option = "/" if os.name == "nt" else "-"
        subprocess.run(["makensis", option + "NOCONFIG", option + "WX", option + "V2",
                        option + "DVERSION=" + number, option + "DARCH=" + arch, "installer.nsi"],
                       cwd=work, check=True)
        installer = work / out.name
        verify(installer, work / "extracted", source)
        destination.mkdir(parents=True, exist_ok=True)
        # Publish only fully verified bytes. Hard-linking also refuses a racing writer.
        with tempfile.TemporaryDirectory(prefix=".syncthia-", dir=destination) as staging:
            ready = Path(staging) / out.name
            shutil.copyfile(installer, ready)
            os.link(ready, out)
    return out


def interrupted(signum, frame):
    raise SystemExit(128 + signum)


if __name__ == "__main__":
    signal.signal(signal.SIGTERM, interrupted)
    if hasattr(signal, "SIGHUP"):
        signal.signal(signal.SIGHUP, interrupted)
    args = argparse.ArgumentParser(description=__doc__)
    args.add_argument("--verify", type=Path, metavar="EXE", help="Inspect an existing unsigned installer")
    args.add_argument("payload", type=Path, nargs="?", help="Staged Syncthia directory containing manifest.json")
    args.add_argument("output", type=Path, nargs="?", help="Directory for the verified Windows installer")
    options = args.parse_args()
    try:
        if options.verify and not options.payload and not options.output:
            with tempfile.TemporaryDirectory(prefix="syncthia-check-", dir=SCRATCH) as work:
                verify(options.verify.absolute(), Path(work))
            print(f"Verified {options.verify}")
        elif not options.verify and options.payload and options.output:
            print(build(options.payload, options.output))
        else:
            args.error("Supply a payload and output directory or --verify EXE")
    except (OSError, ValueError, struct.error, subprocess.CalledProcessError) as exc:
        sys.exit(f"Windows packaging failed: {exc}")
