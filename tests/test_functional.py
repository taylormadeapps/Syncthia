"""Offline checks of the harness. No DAW, desktop, MIDI or audio access."""
import contextlib
import io
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch
import wave

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from scripts import functional as runner


class FunctionalTests(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory(prefix="syncthia-runner-test-")
        self.addCleanup(scratch.cleanup)
        self.root = Path(scratch.name).resolve()
        self.version = runner.read_version()

    def invoke(self, *args):
        output = io.StringIO()
        with contextlib.redirect_stdout(output), contextlib.redirect_stderr(output):
            status = runner.main([str(value) for value in args])
        self.assertNotIn(str(self.root), output.getvalue())
        return status, output.getvalue()

    def test_marker_fixture(self):
        path = self.root / "probe48.wav"
        self.assertEqual(self.invoke("fixture", "--output", path)[0], 0)
        self.assertNotEqual(self.invoke("fixture", "--output", path)[0], 0)
        with wave.open(str(path)) as clip:
            self.assertEqual(clip.getparams()[:4], (2, 3, 48000, 480000))
            self.assertEqual(clip.readframes(4800), bytes(28800))
            self.assertEqual(clip.readframes(1), (1 << 20).to_bytes(3, "little") * 2)
            clip.setpos(4824)
            self.assertEqual(clip.readframes(480000), bytes(6 * (480000 - 4824)))

    def make_take(self, name, start, offset_ms):
        folder = self.root / name
        folder.mkdir()
        messages = ["host_ns,arrival_ns,bytes", f"{start},{start + 10000},FA"]
        for pulse in range(25):
            stamp = start + (pulse * 500000000 // 24)
            messages.append(f"{stamp},{stamp + 10000},F8")
        messages.append(f"{start + 510000000},{start + 510010000},FC")
        (folder / "midi.csv").write_text("\n".join(messages) + "\n")
        (folder / "markers.csv").write_text(
            "marker_monotonic_ns,marker_wall_ns,observer_frames\n"
            f"{start + (100 - offset_ms) * 1000000},1798767513400402432,128\n")
        if name.startswith("overdub"):
            (folder / "tracks.txt").write_text("Clip: probe48\n" +
                "".join(f"Clip: Audio {n} #1\n" for n in range(1, 9)))
        return folder

    def captures(self):
        self.make_take("playback-cold", 1000000000, -3)
        return self.make_take("overdub-cold", 5000000000, 120)

    def test_keep_cold_start_and_warm_outliers(self):
        self.captures()
        self.make_take("overdub-warm-01", 9000000000, 221)
        path = self.root / "report.json"
        args = ("live", "--capture", self.root, "--report", path)
        code, text = self.invoke(*args)
        self.assertEqual(code, 0)
        report = json.loads(path.read_text())
        self.assertEqual(json.loads(text), report)
        self.assertEqual(report["outcome"], "measured")
        self.assertEqual(report["takes"]["overdub-cold"]["clock_ms"], 120)
        self.assertEqual(report["takes"]["playback-cold"]["clock_ms"], -3)
        self.assertEqual(report["takes"]["overdub-warm-01"]["receiver_ms"], 221.01)
        self.assertEqual(report["takes"]["overdub-cold"]["additional_clips"], 8)
        self.assertNotEqual(self.invoke(*args)[0], 0)
        self.assertEqual(json.loads(path.read_text()), report)

    def test_reject_missing_duplicate_and_unlabelled_takes(self):
        self.make_take("playback-cold", 1000000000, -3)
        self.assertNotEqual(self.invoke("live", "--capture", self.root)[0], 0)
        self.make_take("overdub-cold", 1000000000, -3)
        self.assertIn("Duplicate", self.invoke("live", "--capture", self.root)[1])
        (self.root / "unlabelled").mkdir()
        self.assertIn("Unrecognised", self.invoke("live", "--capture", self.root)[1])

    def test_bad_captures(self):
        folder = self.captures()
        for file, change in (
            ("tracks.txt", lambda s: s.replace("Audio 1", "Audio 2")),
            ("markers.csv", lambda s: s + s.splitlines()[-1] + "\n"),
            ("markers.csv", lambda s: s.replace(",128", ",-1")),
            ("midi.csv", lambda s: s.replace("host_ns", "other")),
            ("midi.csv", lambda s: s.replace("FA", "FB")),
            ("midi.csv", lambda s: s.replace("FC", "F8")),
            ("midi.csv", lambda s: s.replace("5000000000", "NaN")),
            ("midi.csv", lambda s: s.replace("5000000000", "6999999999")),
            ("midi.csv", lambda s: s.replace("5020833333", "5000000000")),
            ("midi.csv", lambda s: s.replace("5020833333", "5000000001")),
            ("midi.csv", lambda s: s.replace("F8", "F2 0E 00", 2)),
            ("midi.csv", lambda s: s.replace(",FC", ",FC,extra")),
        ):
            with self.subTest(file=file, change=change):
                path = folder / file
                original = path.read_text()
                path.write_text(change(original))
                try:
                    code, text = self.invoke("live", "--capture", self.root)
                    self.assertNotEqual(code, 0)
                    self.assertIn("error", json.loads(text)["takes"]["overdub-cold"])
                finally:
                    path.write_text(original)

    def build(self):
        (self.root / ("clock_test.exe" if runner.WINDOWS else "clock_test")).write_bytes(b"fixture")
        (self.root / "CMakeCache.txt").write_text(
            f"CMAKE_HOME_DIRECTORY:INTERNAL={runner.ROOT.as_posix()}\n"
            f"CMAKE_CACHEFILE_DIR:INTERNAL={self.root.as_posix()}\n"
            f"CMAKE_PROJECT_VERSION:STATIC={self.version}\n", encoding="utf-8")

    def stage_service(self):
        self.build()
        stage = self.root / "test-extensions/Syncthia"
        shutil.copytree(runner.ROOT / "Syncthia", stage, ignore=shutil.ignore_patterns(".DS_Store"))
        library = "syncthia.dll" if runner.WINDOWS else "libsyncthia.dylib"
        service = "service_test.exe" if runner.WINDOWS else "service_test"
        for name in (service, library, f"test-extensions/Syncthia/SyncthiaNative/{library}"):
            (self.root / name).write_bytes(b"fixture")
        if not runner.WINDOWS:
            (self.root / "midi_monitor").write_bytes(b"fixture")

    @staticmethod
    def qt_output(cases):
        passed = ["initTestCase", *cases, "cleanupTestCase"]
        return ("".join(f"PASS   : ServiceTest::{case}()\n" for case in passed)
                + f"Totals: {len(passed)} passed, 0 failed, 0 skipped, 0 blacklisted\n")

    @patch.object(runner, "WINDOWS", True)
    def test_windows_ctest_selection_and_results(self):
        self.stage_service()
        (self.root / "win_midi_test.exe").write_bytes(b"winmm")
        cases = ["serviceOutlivesViewer", "disarmedTransport", "configureWindow",
                 "modelChanges", "invalidSettings"]
        results = {"clock": "24 PPQN, shutdown passed", "win_midi": "PASS WinMM adapter, synthetic sends",
                   "service": self.qt_output(cases)}
        staged = "test-extensions/Syncthia/SyncthiaNative/syncthia.dll"

        def ctest(args, build):
            self.assertEqual(args[0], "ctest")
            self.assertEqual(args[args.index("-R") + 1], "^(" + "|".join(names) + ")$")
            xml = "".join(f'<testcase name="{name}" status="run"><system-out>{results[name]}'
                          '</system-out></testcase>' for name in names)
            Path(args[-1]).write_text(f"<testsuite>{xml}</testsuite>")
            return subprocess.CompletedProcess(args, 0)

        with patch.object(runner, "execute", ctest):
            for suite in ("all", "service", "clock", "win_midi"):
                names = list(results) if suite == "all" else [suite]
                with self.subTest(suite=suite):
                    code, text = self.invoke(suite, "--build", self.root)
                    self.assertEqual(code, 0, text)
                    report = json.loads(text)
                    self.assertEqual(report["ctest"], names)
                    self.assertEqual(report["platform"], "Windows")
                    self.assertNotIn("simulated_record", report)
                    binaries = [name + "_test.exe" for name in names]
                    if "service" in names:
                        binaries.append(staged)
                        self.assertCountEqual(report["qt_cases"], cases)
                    self.assertEqual(report["sha256"], {f: runner.digest(self.root / f) for f in binaries})
            results["win_midi"] = "PASS CoreMIDI loopback"
            self.assertIn("Missing WinMM", self.invoke("win_midi", "--build", self.root)[1])
            names = ["service"]
            results["service"] = self.qt_output(cases[:-1])
            self.assertIn("unexpected Qt", self.invoke("service", "--build", self.root)[1])

    @patch.object(runner, "WINDOWS", True)
    def test_windows_focused_groups_require_the_built_dll(self):
        self.stage_service()
        for group, cases in (("lifecycle", ["serviceOutlivesViewer", "configureWindow", "invalidSettings"]),
                             ("transport", ["modelChanges", "disarmedTransport"])):
            outcome = subprocess.CompletedProcess([], 0, self.qt_output(cases))
            with self.subTest(group=group), patch.object(runner, "execute", return_value=outcome) as run:
                code, text = self.invoke(group, "--build", self.root)
                self.assertEqual(code, 0, text)
                run.assert_called_once_with([str(self.root / "service_test.exe"), *cases], self.root)
                self.assertEqual(json.loads(text)["qt_cases"], cases)
        (self.root / "syncthia.dll").write_bytes(b"different")
        with patch.object(runner, "execute") as run:
            self.assertIn("differs from", self.invoke("transport", "--build", self.root)[1])
            run.assert_not_called()

    def test_unsupported_platform_requests(self):
        for windows, group, needed in ((True, "timing", "macOS"), (True, "midi_loopback", "macOS"),
                                       (False, "win_midi", "Windows")):
            with self.subTest(group=group), patch.object(runner, "WINDOWS", windows):
                code, text = self.invoke(group, "--build", self.root)
                self.assertEqual(code, 1)
                self.assertIn(needed, json.loads(text)["error"])

    @patch.object(runner, "WINDOWS", True)
    def test_windows_timeout_targets_only_owned_process_tree(self):
        with patch.dict(os.environ, {"SystemRoot": str(self.root)}), patch.object(subprocess, "Popen") as spawn, \
             patch.object(subprocess, "run") as kill:
            child = spawn.return_value.__enter__.return_value
            child.pid = 123
            child.poll.return_value = None
            child.communicate.side_effect = subprocess.TimeoutExpired("ctest", 200)
            with self.assertRaisesRegex(runner.Invalid, "timed out"):
                runner.execute(["ctest"], self.root)
            self.assertFalse(spawn.call_args.kwargs["start_new_session"])
            self.assertEqual(kill.call_args.args[0],
                             [str(self.root / "System32/taskkill.exe"), "/T", "/F", "/PID", "123"])
            child.kill.assert_not_called()
            kill.side_effect = FileNotFoundError
            child.communicate.side_effect = KeyboardInterrupt
            with self.assertRaises(KeyboardInterrupt):
                runner.execute(["ctest"], self.root)
            child.kill.assert_called_once()

    def test_empty_skipped_and_failed_ctest_results(self):
        self.build()
        case = ('<testcase name="clock" status="run"><system-out>'
                '24 PPQN, shutdown passed</system-out></testcase>')
        for xml, code in [(case, 0), ("", 1), (case * 2, 1), (case.replace("run", "disabled"), 1),
                          (case.replace("24 PPQN", "wrong binary"), 1), ("<bad>", 1)]:
            def ctest(args, build):
                self.assertIn("--no-tests=error", args)
                self.assertIn("--test-output-size-passed", args)
                Path(args[-1]).write_text(f"<testsuite>{xml}</testsuite>")
                return subprocess.CompletedProcess(args, 0)
            with self.subTest(xml=xml), patch.object(runner, "execute", ctest):
                self.assertEqual(self.invoke("clock", "--build", self.root)[0], code)

    @patch.object(runner, "WINDOWS", False)
    def test_focused_failure_log_is_private_and_survives_retries(self):
        self.stage_service()
        raw = f"FAIL!  : ServiceTest::blockedHostThread() details at {self.root}/private\n"
        with patch.object(runner, "execute", return_value=subprocess.CompletedProcess([], 1, raw)):
            saved = set()
            for _ in range(2):
                code, text = self.invoke("timing", "--build", self.root)
                self.assertNotEqual(code, 0)
                report = json.loads(text)
                self.assertEqual(report["failed_cases"], ["blockedHostThread"])
                saved.add(self.root / report["failure_log"])
            self.assertEqual(len(saved), 2)
            for path in saved:
                self.assertEqual(path.read_text(), raw)
                self.assertNotIn(str(self.root), text)

    def test_missing_tool_and_bad_build(self):
        self.assertNotEqual(self.invoke("clock", "--build", self.root)[0], 0)
        self.build()
        with patch.object(subprocess, "Popen", side_effect=FileNotFoundError):
            self.assertIn("Missing CTest", self.invoke("clock", "--build", self.root)[1])
        with patch.object(runner, "execute") as run:
            cache = self.root / "CMakeCache.txt"
            cache.write_text(cache.read_text(encoding="utf-8").replace("STATIC=", "STATIC=999."), encoding="utf-8")
            self.assertIn("Wrong CMAKE_PROJECT_VERSION", self.invoke("clock", "--build", self.root)[1])
            run.assert_not_called()

    def test_incomplete_qt_service_output(self):
        with self.assertRaises(runner.Invalid):
            runner.verify_service("Totals: 0 passed, 0 failed", ["playback"], {})
        with self.assertRaises(runner.Invalid):
            runner.verify_service("PASS   : ServiceTest::initTestCase()\n"
                                  "PASS   : ServiceTest::blockedHostThread()\n"
                                  "PASS   : ServiceTest::cleanupTestCase()\n"
                                  "Totals: 3 passed, 0 failed, 0 skipped, 0 blacklisted",
                                  ["blockedHostThread"], {})


if __name__ == "__main__":
    unittest.main()
