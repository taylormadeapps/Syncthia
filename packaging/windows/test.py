#!/usr/bin/env python3
"""Exercise NSIS packaging offline. No installer is run or retained."""

import signal
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch
from pathlib import Path

import build


def header_fixture(machine=0x8664):
    # Header and identifying strings only. This fixture has no machine code
    # and cannot serve as a functioning Windows extension.
    sample = bytearray(1024)
    sample[:2] = b"MZ"
    struct.pack_into("<I", sample, 60, 128)
    struct.pack_into("<4sHHIIIHH", sample, 128, b"PE\0\0", machine, 1, 0, 0, 0, 240, 0x2022)
    struct.pack_into("<H", sample, 152, 0x20B)
    struct.pack_into("<I", sample, 152 + 108, 16)
    return sample + b"SyncthiaPlugin\0qt_plugin_instance\0qt_plugin_query_metadata_v2\0"


class Packaging(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory(prefix="syncthia-nsis-test-", dir=build.SCRATCH)
        self.addCleanup(folder.cleanup)
        self.base = Path(folder.name)
        self.payload = self.base / "test input" / "Syncthia"
        shutil.copytree(build.ROOT / "Syncthia", self.payload, ignore=shutil.ignore_patterns(".DS_Store"))
        self.dll = self.payload / build.DLL
        self.dll.write_bytes(header_fixture())
        self.out = self.base / "installer files"

    def cli(self, *args, fail=None):
        result = subprocess.run([sys.executable, "-B", build.HERE / "build.py", *args],
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        if fail:
            self.assertNotEqual(result.returncode, 0, result.stdout)
            self.assertIn(fail, result.stdout)
        else:
            self.assertEqual(result.returncode, 0, result.stdout)

    def test_x64_round_trip(self):
        self.round_trip("x64", "arm64")

    def test_arm64_round_trip(self):
        self.dll.write_bytes(header_fixture(0xAA64))
        self.round_trip("arm64", "x64")

    def round_trip(self, arch, other):
        self.cli(self.payload, self.out, fail="Missing executable code")
        # Exercise extraction, byte equality, installer version, architecture
        # and signing checks with an inert fixture inside this test only.
        with patch.object(build, "require_dll_sections") as sections:
            installer = build.build(self.payload, self.out)
            self.assertEqual(sections.call_count, 2)
            number = build.version()
            self.assertEqual(installer.name, f"Syncthia-{number}-Windows-{arch}.exe")
            with self.assertRaisesRegex(FileExistsError, "Existing artifact"):
                build.build(self.payload, self.out)
            renamed = self.base / f"Syncthia-{number}-Windows-{other}.exe"
            shutil.copyfile(installer, renamed)
            with self.assertRaisesRegex(ValueError, f"does not match the extracted {arch} DLL"):
                build.verify(renamed, self.base / "extracted")
        self.cli("--verify", installer, fail="Missing executable code")
        result = subprocess.run([sys.executable, "-B", build.ROOT / "scripts/release.py",
                                 "prepare", "--assets", self.out, "--tag", number],
                                capture_output=True, text=True)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Missing executable code", result.stderr)
        self.assertFalse((self.out / "SHA256SUMS").exists())
        data = installer.read_bytes()
        pe = struct.unpack_from("<I", data, 60)[0]
        signed = bytearray(data)
        struct.pack_into("<II", signed, pe + 24 + 96 + 4 * 8, len(data), 8)
        installer.write_bytes(signed)
        self.cli("--verify", installer, fail="unsigned")
        installer.write_bytes(data[:64])
        self.cli("--verify", installer, fail="Invalid PE header")

    def test_bad_binaries(self):
        dll_error = "x64 or ARM64 DLL"
        for offset, value, error in [(132, 0x14C, dll_error), (132, 0xA641, dll_error),
                                     (150, 2, dll_error), (152, 0x10B, dll_error), (296, 1024, "unsigned")]:
            with self.subTest(offset=offset, value=value):
                bad = header_fixture()
                struct.pack_into("<H", bad, offset, value)
                self.dll.write_bytes(bad)
                self.cli(self.payload, self.out, fail=error)
                self.assertFalse(self.out.exists())
        self.dll.write_bytes(header_fixture()[:1024])
        self.cli(self.payload, self.out, fail="Syncthia Qt 6")
        self.dll.rename(self.dll.with_name("libsyncthia.dylib"))
        self.cli(self.payload, self.out, fail="Windows build")


if __name__ == "__main__":
    signal.signal(signal.SIGTERM, build.interrupted)
    if hasattr(signal, "SIGHUP"):
        signal.signal(signal.SIGHUP, build.interrupted)
    unittest.main(verbosity=2)
