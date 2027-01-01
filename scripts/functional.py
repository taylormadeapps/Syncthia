"""Run Syncthia's automated suites or check separately captured live takes."""
import argparse
import csv
import hashlib
import json
import math
import os
import signal
import re
import subprocess
import sys
import tempfile
import wave
import xml.etree.ElementTree as ET
from pathlib import Path

if __package__:
    from .version import check_payload, read_version
else:
    from version import check_payload, read_version

ROOT = Path(__file__).resolve().parents[1]
WINDOWS = sys.platform == "win32"
MAC_CTEST = {"clock": "clock_test", "midi_loopback": "midi_monitor", "service": "service_test"}
WIN_CTEST = {"clock": "clock_test.exe", "win_midi": "win_midi_test.exe", "service": "service_test.exe"}
MAC_GROUPS = {
    "lifecycle": ["serviceOutlivesViewer", "menuLifecycle", "invalidSettings", "persistenceAndDisconnect"],
    "timing": ["takeShorterThanDelay", "blockedHostThread"],
    "transport": ["modelChanges", "playback", "recordingWithLeadIn"],
}
WIN_GROUPS = {
    "lifecycle": ["serviceOutlivesViewer", "configureWindow", "invalidSettings"],
    "transport": ["modelChanges", "disarmedTransport"],
}
COLD = ("playback-cold", "overdub-cold")
RATE, MARKER, LENGTH = 48000, 4800, 10


class Invalid(Exception):
    """A report-safe diagnostic. Never include raw capture data or absolute paths."""


def require(condition, message):
    if not condition:
        raise Invalid(message)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def fixture(path):
    with path.open("xb") as stream, wave.open(stream, "wb") as audio:
        audio.setparams((2, 3, RATE, 0, "NONE", "not compressed"))
        audio.writeframesraw(bytes(MARKER * 6))
        for n in range(24):
            sample = (1048576 if n % 2 == 0 else -1048576).to_bytes(3, "little", signed=True)
            audio.writeframesraw(sample * 2)
        audio.writeframesraw(bytes((RATE * LENGTH - MARKER - 24) * 6))


def rows(path, columns):
    with path.open(encoding="utf-8", newline="") as stream:
        records = csv.reader(stream, strict=True)
        require(next(records, None) == columns.split(","), f"Invalid header in {path.name}")
        for index, row in enumerate(records, 2):
            require(len(row) == len(columns.split(",")), f"Invalid column count in {path.name} row {index}")
            yield row


def number(field):
    require(re.fullmatch(r"[0-9]{1,20}", field) and 0 < int(field) < 2**64, "Invalid time or frame count")
    return int(field)


def analyse_take(folder, result):
    markers = list(rows(folder / "markers.csv", "marker_monotonic_ns,marker_wall_ns,observer_frames"))
    require(len(markers) == 1, "Need exactly one audio marker")
    marker, _, frames = map(number, markers[0])
    zero = marker - MARKER * 1_000_000_000 // RATE
    require(zero > 0, "Invalid marker origin")
    result["observer_frames"] = frames
    events = [(number(stamp), number(arrival), message) for stamp, arrival, message in
              rows(folder / "midi.csv", "host_ns,arrival_ns,bytes")]
    require(len(events) >= 2 and events[0][2] == "FA" and events[1][2] == "F8", "Missing Start or first Clock")
    first, received, _ = events[1]
    # Preserve measured offsets even if the worker subsequently repositions or drops a clock.
    result.update(clock_ms=(first - zero) / 1e6, receiver_ms=(received - zero) / 1e6)
    require(events[0][0] == first, "Start and first Clock have different timestamps")
    require(events[-1][2] == "FC" and all(e[2] == "F8" for e in events[1:-1]),
            "Expected one uninterrupted FA, F8 stream and FC")
    require(all(a[0] <= b[0] and a[1] <= b[1] for a, b in zip(events, events[1:])),
            "MIDI timestamps or arrivals run backwards")
    require(first < zero + LENGTH * 1_000_000_000 and events[-1][0] > marker, "Marker outside test take")
    stamps = [e[0] for e in events[1:-1]]
    require(len(stamps) >= 25, "Need at least one complete quarter at 24 PPQN")
    intervals = [b - a for a, b in zip(stamps, stamps[1:])]
    require(min(intervals) > 0, "Repeated Clock timestamp")
    ppqn = 500_000_000 * len(intervals) / sum(intervals)  # Fixture tempo is 120 BPM.
    result.update(pulses=len(stamps), ppqn=round(ppqn, 4), shortest_ms=min(intervals) / 1e6,
                  longest_ms=max(intervals) / 1e6)
    require(round(ppqn) == 24 and all(round(dt * 24 / 500_000_000) == 1 for dt in intervals),
            "Clock cadence inconsistent with 24 PPQN at 120 BPM")
    if folder.name.startswith("overdub"):
        labels = [line.strip() for line in (folder / "tracks.txt").read_text(encoding="utf-8").splitlines()]
        require(len(labels) == len(set(labels)) == 9 and "Clip: probe48" in labels and
                all(re.fullmatch(r"Clip: \S.*", item) for item in labels),
                "Need the probe48 clip and eight distinct recorded clip labels")
        result["additional_clips"] = len(labels) - 1


def live(capture, report):
    require(capture.is_dir(), "Missing capture directory")
    folders = {p.name for p in capture.iterdir() if p.is_dir()}
    require(all(name in COLD or re.fullmatch(r"(playback|overdub)-warm-[0-9]{2}", name)
                for name in folders), "Unrecognised take directory")
    seen = set()
    results = report["takes"] = {}
    for name in [*COLD, *sorted(folders.difference(COLD))]:
        take = results[name] = {}
        try:
            analyse_take(capture / name, take)
            identity = digest(capture / name / "midi.csv")
            require(identity not in seen, "Duplicate MIDI recording")
            seen.add(identity)
            take["midi_sha256"] = identity
        except Invalid as exc:
            take["error"] = str(exc)
        except (OSError, UnicodeError, csv.Error):
            take["error"] = "Missing, unreadable or malformed capture file"
    require(all("error" not in take for take in results.values()), "Incomplete or invalid live take")


def verify_service(text, cases, report):
    passed = re.findall(r"^PASS\s*:\s*ServiceTest::(\w+)\(\)", text, re.M)
    expected = ["initTestCase", *cases, "cleanupTestCase"]
    require(sorted(passed) == sorted(expected) and
            re.search(rf"Totals:\s*{len(expected)} passed, 0 failed, 0 skipped, 0 blacklisted", text),
            "Missing, skipped or unexpected Qt service case")
    report["qt_cases"] = cases
    if "blockedHostThread" in cases:
        samples = re.findall(r"Take (\d+), record signal to first timestamp ([0-9.]+) ms, "
                             r"to receiver ([0-9.]+) ms, (\d+) pulses before unblock", text)
        require([a for a, *_ in samples] == list("12345") and
                all(int(n) >= 7 and math.isfinite(float(t)) and math.isfinite(float(r))
                    for _, t, r, n in samples), "Invalid blocked-host timing observations")
        report["simulated_record"] = [
            dict(clock_ms=float(stamp), receiver_ms=float(arrival), pulses=int(count))
            for _, stamp, arrival, count in samples
        ]


def stop_test_tree(child):
    if WINDOWS:
        # CTest can own the actual test process. Target this child's PID and
        # descendants only, including when a console interrupt reaches us.
        if child.poll() is None:
            try:
                taskkill = Path(os.environ["SystemRoot"]) / "System32/taskkill.exe"
                subprocess.run([str(taskkill), "/T", "/F", "/PID", str(child.pid)],
                               stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                               check=True, timeout=5)
            except (KeyError, OSError, subprocess.SubprocessError):
                child.kill()
    else:
        # The offscreen service suite can own a virtual monitor child.
        try:
            os.killpg(child.pid, signal.SIGKILL)
        except ProcessLookupError:
            pass


def execute(args, build):
    try:
        with subprocess.Popen(args, cwd=build, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              text=True, errors="replace", start_new_session=not WINDOWS) as child:
            try:
                output, _ = child.communicate(timeout=200)
            except (KeyboardInterrupt, subprocess.TimeoutExpired):
                stop_test_tree(child)
                raise
            return subprocess.CompletedProcess(args, child.returncode, output)
    except FileNotFoundError as exc:
        raise Invalid("Missing CTest or test executable") from exc
    except subprocess.TimeoutExpired as exc:
        raise Invalid("Test runner timed out. Inspect owned processes before retrying") from exc


def keep_failure(build, group, output, report):
    # Raw Qt diagnostics can include personal paths. Keep them off the JSON
    # output and use a new restricted file, even when the same group retries.
    base = build / "Testing/Temporary"
    base.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(mode="w", encoding="utf-8", dir=base, prefix=group + "-",
                                     suffix=".log", delete=False) as log:
        log.write(output or "(No output from test process)\n")
        report["failure_log"] = Path(log.name).relative_to(build).as_posix()
    failures = re.findall(r"^FAIL!\s*: ServiceTest::(\w+)\(", output or "", re.M)
    if failures:
        report["failed_cases"] = failures


def automated(group, build, report):
    targets, groups = (WIN_CTEST, WIN_GROUPS) if WINDOWS else (MAC_CTEST, MAC_GROUPS)
    report["platform"] = "Windows" if WINDOWS else "macOS"
    if WINDOWS and group in ("timing", "midi_loopback"):
        raise Invalid(f"{group} requires the macOS Core MIDI loopback. "
                      "Windows win_midi checks synthetic sends and enumeration only")
    if not WINDOWS and group == "win_midi":
        raise Invalid("win_midi requires Windows. Use midi_loopback for Core MIDI on macOS")
    build = build.resolve()
    cache = (build / "CMakeCache.txt").read_text(encoding="utf-8")
    for key, value in (("CMAKE_HOME_DIRECTORY", ROOT), ("CMAKE_CACHEFILE_DIR", build),
                       ("CMAKE_PROJECT_VERSION", report["version"])):
        match = re.search(rf"^{key}:\w+=(.+)$", cache, re.M)
        require(match, f"Missing {key} in CMake cache")
        actual = match[1] if key == "CMAKE_PROJECT_VERSION" else Path(match[1]).resolve()
        require(actual == value, f"Wrong {key} in CMake cache")
    names = list(targets) if group == "all" else ["service" if group in groups else group]
    binaries = [targets[name] for name in names]
    library = "syncthia.dll" if WINDOWS else "libsyncthia.dylib"
    staged = f"test-extensions/Syncthia/SyncthiaNative/{library}"
    if "service" in names:
        try:
            check_payload(build / "test-extensions/Syncthia")
        except ValueError as exc:
            raise Invalid("Stale service test extension. Rebuild from this checkout") from exc
        if not WINDOWS:
            binaries.append(targets["midi_loopback"])
        binaries.append(staged)
    report["sha256"] = {file: digest(build / file) for file in sorted(set(binaries))}
    if "service" in names:
        require(digest(build / library) == report["sha256"][staged],
                "Service test extension differs from the built library")
    if group in groups:
        cases = groups[group]
        test = execute([str(build / targets["service"]), *cases], build)
        try:
            require(test.returncode == 0, f"Qt service group failed with exit {test.returncode}")
            verify_service(test.stdout, cases, report)
        except Invalid:
            keep_failure(build, group, test.stdout, report)
            raise
        return

    # CTest may ignore disabled tests and exit successfully. Verify the exact executed set.
    with tempfile.TemporaryDirectory(prefix="syncthia-ctest-") as scratch:
        output = Path(scratch) / "results.xml"
        test = execute(["ctest", "--no-tests=error", "--output-on-failure", "--stop-on-failure", "--timeout", "60",
                        "--test-output-size-passed", "1000000", "--test-output-size-failed", "1000000",
                        "-R", "^(" + "|".join(names) + ")$", "--output-junit", str(output)], build)
        if test.returncode:
            keep_failure(build, group, test.stdout, report)
            raise Invalid("CTest failed. Inspect the saved log and Testing/Temporary/LastTest.log")
        cases = ET.parse(output).findall("testcase")
        require(sorted(item.get("name", "") for item in cases) == sorted(names),
                "Expected CTest targets missing or duplicated")
        for item in cases:
            name = item.get("name")
            require(item.get("status") == "run" and not any(item.find(t) is not None
                    for t in ("failure", "error", "skipped")), f"CTest target did not pass: {name}")
            text = item.findtext("system-out", "")
            if name == "service":
                verify_service(text, sum(groups.values(), []), report)
            elif name == "win_midi":
                require("PASS WinMM adapter" in text, "Missing WinMM adapter result")
            elif name == "midi_loopback":
                require("PASS CoreMIDI loopback" in text, "Missing Core MIDI loopback result")
            else:
                require("24 PPQN," in text and "shutdown passed" in text, "Missing clock scheduler result")
        report["ctest"] = names


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    suites = parser.add_subparsers(dest="group", required=True)
    for name in ["all", *(MAC_CTEST | WIN_CTEST), *(MAC_GROUPS | WIN_GROUPS), "live"]:
        command = suites.add_parser(name)
        command.add_argument("--capture" if name == "live" else "--build", type=Path, required=True)
        command.add_argument("--report", type=Path, help="new JSON file")
    suites.add_parser("fixture").add_argument("--output", type=Path, required=True)
    args = parser.parse_args(argv)
    report = {"suite": args.group}
    try:
        report["version"] = read_version()
        if args.group == "fixture":
            fixture(args.output)
            print("Created 48 kHz stereo 24-bit marker fixture")
            return 0
        if args.report and args.report.exists():
            print("Report already exists. Choose a new file.", file=sys.stderr)
            return 2
        if args.group == "live":
            live(args.capture, report)
        else:
            automated(args.group, args.build, report)
    except Invalid as exc:
        report["error"] = str(exc)
    except (OSError, ValueError, ET.ParseError, wave.Error) as exc:
        report["error"] = f"Check inputs, tools and output permissions ({type(exc).__name__})"

    report["outcome"] = "failed" if "error" in report else "measured" if args.group == "live" else "passed"
    print(json.dumps(report, indent=2, allow_nan=False))
    if getattr(args, "report", None):
        try:
            with args.report.open("x", encoding="utf-8") as output:
                json.dump(report, output, indent=2, allow_nan=False)
                output.write("\n")
        except OSError:
            print("Cannot create report file.", file=sys.stderr)
            return 2
    return int("error" in report)


if __name__ == "__main__":
    sys.exit(main())
