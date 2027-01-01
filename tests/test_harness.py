"""Public-source checks run without Qt, MIDI, credentials, signing or GitHub."""
import contextlib
import importlib.util
import io
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import release
import version

spec = importlib.util.spec_from_file_location("checker", ROOT / "scripts/check-harness.py")
checker = importlib.util.module_from_spec(spec)
spec.loader.exec_module(checker)


class Checkout(unittest.TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory(prefix="syncthia-harness-test-")
        self.addCleanup(work.cleanup)
        self.root = Path(work.name).resolve()
        for folder in ("Constitution", "Syncthia", "docs", "packaging", "scripts", "tests",
                       ".agents", ".codex", ".claude", ".gemini"):
            shutil.copytree(ROOT / folder, self.root / folder,
                            ignore=shutil.ignore_patterns(".DS_Store", "__pycache__"))
        for path in [*ROOT.glob("*.md"), ROOT / "VERSION", ROOT / "CMakeLists.txt"]:
            shutil.copyfile(path, self.root / path.name)
        checker.check(self.root)

    def test_mirrors_and_routing(self):
        for name, message in [
            ("CODEX.md", "Guide drift"),
            (".claude/skills/syncthia-test/SKILL.md", "Skill drift"),
            ("docs/timing.md", "broken or external link"),
        ]:
            with self.subTest(name=name):
                path = self.root / name
                original = path.read_bytes()
                path.write_bytes(original + b"\n[Broken](missing.md)\n")
                with self.assertRaisesRegex(ValueError, message):
                    checker.check(self.root)
                path.write_bytes(original)
        (self.root / ".gemini/skills/syncthia-build/SKILL.md").unlink()
        with self.assertRaisesRegex(ValueError, "inventory"):
            checker.check(self.root)
        checker.mirror(self.root)
        checker.check(self.root)

    def test_authority_survives_mirror_sync(self):
        for name in ("AGENTS.md", "Constitution/working-agreement.md"):
            with self.subTest(name=name):
                path = self.root / name
                original = path.read_bytes()
                path.write_bytes(original.replace(b"Commit or push", b"Commit"))
                checker.mirror(self.root)
                with self.assertRaisesRegex(ValueError, "authority rule"):
                    checker.check(self.root)
                path.write_bytes(original)
                checker.mirror(self.root)
        checker.check(self.root)

    def test_missing_installer_entrypoint(self):
        (self.root / "packaging/macos/build.sh").unlink()
        with self.assertRaisesRegex(ValueError, "Missing workflow file"):
            checker.check(self.root)

    def test_rule_inventory(self):
        path = self.root / "Constitution/product.md"
        original = path.read_bytes()
        path.unlink()
        with self.assertRaisesRegex(ValueError, "chapter"):
            checker.check(self.root)
        path.write_bytes(original.replace(b"**Checked by**", b"Proof"))
        with self.assertRaisesRegex(ValueError, "Missing check"):
            checker.check(self.root)

    def test_version_and_history(self):
        path = self.root / "VERSION"
        for invalid in ("v1.2.3", "01.2.3", "1.2", "1.2.3.0", "1.2.3-beta", "1.2.3\nextra", "1.2.3 "):
            path.write_text(invalid)
            with self.assertRaisesRegex(ValueError, "X.Y.Z"):
                version.read_version(self.root)
        path.write_text("2.1.3\n")
        with self.assertRaisesRegex(ValueError, "manifest"):
            version.check_version(self.root)
        version.sync_manifest(self.root)
        with self.assertRaisesRegex(ValueError, "HISTORY"):
            version.check_version(self.root)
        history = self.root / "HISTORY.md"
        history.write_text("## 2.1.3 — Unreleased\n\n- A change.\n\n## 2.0.0 — 2025-03-04\n")
        self.assertEqual(version.check_version(self.root, "2.1.3"), "2.1.3")
        with self.assertRaisesRegex(ValueError, "Tag"):
            version.check_version(self.root, "2.1.2")
        history.write_text(history.read_text() + "\n## 2.1.3 — Unreleased\n")
        with self.assertRaisesRegex(ValueError, "newest-first"):
            version.check_version(self.root)

    def test_payload_inventory_and_version(self):
        payload = self.root / "stage"
        shutil.copytree(self.root / "Syncthia", payload)
        with self.assertRaisesRegex(ValueError, "Unexpected payload"):
            version.check_payload(payload, self.root)
        for binary in version.BINARIES:
            # The version check covers source files. Platform tests check binary format.
            path = payload / binary
            path.write_bytes(b"inventory test")
            version.check_payload(payload, self.root)
            path.unlink()
        (payload / "SyncthiaNative/syncthia.dll").write_bytes(b"inventory test")
        (payload / "other.key").write_text("unrelated")
        with self.assertRaisesRegex(ValueError, "other.key"):
            version.check_payload(payload, self.root)
        (payload / "other.key").unlink()
        manifest = json.loads((payload / "manifest.json").read_text())
        manifest["version"] = "99.98.97"
        (payload / "manifest.json").write_text(json.dumps(manifest))
        with self.assertRaisesRegex(ValueError, "does not match"):
            version.check_payload(payload, self.root)


class Release(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="syncthia-release-test-")
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.assets = self.root / "assets"
        self.assets.mkdir()
        self.number = version.read_version()
        self.mac = self.assets / f"Syncthia-{self.number}-macOS-arm64.pkg"
        self.windows = self.assets / f"Syncthia-{self.number}-Windows-x64.exe"
        self.windows_arm = self.assets / f"Syncthia-{self.number}-Windows-arm64.exe"

    def test_reject_unexpected_assets(self):
        for name in ("build.zip", "SHA256SUMS", "Syncthia-1.0.0-UNSIGNED-TEST.pkg", "debug.log",
                     f"Syncthia-{self.number}-Windows-arm64ec.exe"):
            path = self.assets / name
            path.write_bytes(b"unapproved")
            with self.assertRaisesRegex(ValueError, "only installers"):
                release.prepare(self.assets, self.number)
            path.unlink()

    @mock.patch.object(release.subprocess, "run")
    def test_bad_installer_never_gets_checksums(self, run):
        self.mac.write_bytes(b"unsigned")
        run.side_effect = subprocess.CalledProcessError(1, "verify")
        with self.assertRaises(subprocess.CalledProcessError):
            release.prepare(self.assets, self.number)
        self.assertFalse((self.assets / "SHA256SUMS").exists())

    @mock.patch.object(release.subprocess, "run")
    def test_verified_assets_and_download(self, run):
        self.mac.write_bytes(b"mac fixture")
        self.windows.write_bytes(b"windows fixture")
        self.windows_arm.write_bytes(b"windows arm64 fixture")
        with contextlib.redirect_stdout(io.StringIO()):
            release.prepare(self.assets, self.number)
        self.assertEqual(run.call_count, 3)
        self.assertEqual({call.args[0][-1] for call in run.call_args_list},
                         {self.windows.resolve(), self.windows_arm.resolve(), self.mac.resolve()})
        for call in run.call_args_list:
            self.assertIn("--verify", call.args[0])
            self.assertTrue(call.kwargs["check"])
        download = self.root / "remote"
        shutil.copytree(self.assets, download)
        with contextlib.redirect_stdout(io.StringIO()):
            release.compare(self.assets, download, self.number)
        for path in download.iterdir():
            original = path.read_bytes()
            path.write_bytes(original + b"changed")
            with self.assertRaisesRegex(ValueError, "differ"):
                release.compare(self.assets, download, self.number)
            path.write_bytes(original)
        (download / self.windows.name).unlink()
        with self.assertRaisesRegex(ValueError, "differ"):
            release.compare(self.assets, download, self.number)


if __name__ == "__main__":
    unittest.main()
