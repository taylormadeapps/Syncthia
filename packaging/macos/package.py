"""Build and inspect a home-domain Installer package without touching Audacity."""

import argparse
import hashlib
import json
import os
import plistlib
import re
import shutil
import signal
import subprocess
import sys
import tempfile
from pathlib import Path
from xml.etree import ElementTree

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
IDENTIFIER = "com.ruminantaudioworks.syncthia"
# Installer resolves the leading slash relative to the selected home domain.
LOCATION = "/Library/Application Support/Audacity/Audacity4/extensions/Syncthia"
LIBRARY = Path("SyncthiaNative/libsyncthia.dylib")


def require(condition, message):
    if not condition:
        raise SystemExit(message)


def run(*command, private=False, timeout=120, cwd=None):
    # Do not echo signing identities, certificate chains or keychain profile names.
    result = subprocess.run(command, capture_output=True, timeout=timeout, cwd=cwd)
    if result.returncode:
        if not private:
            sys.stderr.buffer.write(result.stderr or result.stdout)
        raise SystemExit(f"{command[0]} failed with status {result.returncode}")
    return result


def check_payload(payload):
    result = run(sys.executable, "-B", ROOT / "scripts/version.py", "check", "--payload", payload)
    lib = payload / LIBRARY
    require(lib.is_file(), f"Missing Mac library {LIBRARY}")
    require(run("lipo", "-archs", lib).stdout.strip() == b"arm64", "Expected arm64 only")
    header = run("otool", "-hv", lib).stdout.decode()
    require(re.search(r"^MH_MAGIC_64\s+ARM64\s+\S+\s+\S+\s+DYLIB\s", header, re.M),
            "Expected a 64-bit Apple silicon dynamic library")
    install_id = run("otool", "-D", lib).stdout.decode().splitlines()[1:]
    require(install_id == ["@rpath/libsyncthia.dylib"], "Wrong library install name")
    run("codesign", "--verify", "--strict", lib)
    return result.stdout.decode().strip()


def identities():
    app = os.environ.get("SYNCTHIA_APP_IDENTITY", "")
    installer = os.environ.get("SYNCTHIA_INSTALLER_IDENTITY", "")
    names = []
    for kind, identity in (("Application", app), ("Installer", installer)):
        match = re.fullmatch(rf"Developer ID {kind}: .+ \(([A-Z0-9]{{10}})\)", identity)
        require(match, f"Supply the full Developer ID {kind} identity including team ID")
        names.append(match.group(1))
    require(names[0] == names[1], "Developer ID teams differ")
    return app, installer


def check_library(library, app):
    run("codesign", "--verify", "--strict", library, private=True)
    details = run("codesign", "-dv", "--verbose=4", library, private=True).stderr.decode()
    require("Authority=" + app in details.splitlines() and "Timestamp=" in details
            and "(runtime)" in details, "Check the library signer, runtime and timestamp")


def check_installer(package, installer):
    result = run("pkgutil", "--check-signature", package, private=True)
    chain = result.stdout.decode()
    require(re.search(r"^\s*1\.\s+" + re.escape(installer) + r"\s*$", chain, re.M),
            "Unexpected installer signer")


def notarise(package, profile):
    # Use the keychain profile. No credentials belong in the source tree.
    result = subprocess.run(
        ["xcrun", "notarytool", "submit", package, "--keychain-profile", profile,
         "--wait", "--timeout", "30m", "--output-format", "json"],
        capture_output=True, timeout=1900)
    try:
        report = json.loads(result.stdout)
    except ValueError:
        raise SystemExit("No notary result. Check notarytool history before retrying.") from None
    print("Notary submission", report.get("id", "unknown"), report.get("status", "unknown"))
    require(not result.returncode and report.get("status") == "Accepted",
            "Notarisation incomplete. Check the submission before retrying.")
    run("xcrun", "stapler", "staple", package)


def inspect_package(work, package, version, payload, signers):
    if signers:
        check_installer(package, signers[1])
        run("xcrun", "stapler", "validate", package)
        run("spctl", "--assess", "--type", "install", package, private=True)
    unpacked = work / "expanded"
    run("pkgutil", "--expand-full", package, unpacked)
    require({p.name for p in unpacked.iterdir()} == {"Distribution", "Syncthia.pkg"},
            "Unexpected package contents")
    component = unpacked / "Syncthia.pkg"
    require(not (component / "Scripts").exists(), "Unexpected installer scripts")
    distribution = ElementTree.parse(unpacked / "Distribution")
    options = distribution.find("options")
    domains = distribution.find("domains")
    require(options is not None and options.get("hostArchitectures") == "arm64"
            and options.get("require-scripts") == "false", "Incorrect installer options")
    require(domains is not None and domains.attrib == {
        "enable_localSystem": "false", "enable_anywhere": "false", "enable_currentUserHome": "true"
    }, "Incorrect installation domains")
    product = distribution.find("product")
    info = ElementTree.parse(component / "PackageInfo").getroot()
    require(product is not None and product.get("id") == IDENTIFIER
            and product.get("version") == version, "Unexpected product identity or version")
    require(info.get("identifier") == IDENTIFIER and info.get("version") == version
            and info.get("install-location") == LOCATION, "Incorrect receipt or destination")
    # Query only. Never supply -target or install the package in a test.
    domains = run("/usr/sbin/installer", "-dominfo", "-plist", "-pkg", package).stdout
    require([entry["Domain"] for entry in plistlib.loads(domains)] == ["CurrentUserHomeDirectory"],
            "Installer must offer only the current user's home")
    expanded = component / "Payload"
    require(check_payload(expanded) == version, "Version changed while inspecting the package")
    if payload:
        run("diff", "-r", payload, expanded)
    if signers:
        check_library(expanded / LIBRARY, signers[0])
    print(f"Verified {IDENTIFIER} {version}, arm64, CurrentUserHomeDirectory{LOCATION}")


def main():
    parser = argparse.ArgumentParser(description=__doc__, allow_abbrev=False)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--dry-run", action="store_true", help="build an unsigned, local test package")
    mode.add_argument("--release", action="store_true", help="sign and submit the package to Apple")
    mode.add_argument("--verify", action="store_true", help="inspect a signed and stapled release")
    parser.add_argument("source", type=Path, help="staged extension directory or package to verify")
    parser.add_argument("output", type=Path, nargs="?", help="package output directory when building")
    args = parser.parse_args()
    require(sys.platform == "darwin" and os.uname().machine == "arm64",
            "Run on an Apple silicon Mac using native Python 3")
    require(not args.source.is_symlink(), "Supply the source directly, without a symlink")
    source = args.source.resolve(strict=True)
    if args.verify:
        require(args.output is None, "--verify only takes a package path")
        version = run(sys.executable, "-B", ROOT / "scripts/version.py", "check").stdout.decode().strip()
        require(source.is_file() and source.name == f"Syncthia-{version}-macOS-arm64.pkg",
                "Unexpected release filename")
        with tempfile.TemporaryDirectory(prefix="syncthia-verify-", dir="/private/tmp") as temp:
            work = Path(temp)
            package = work / source.name
            shutil.copyfile(source, package)
            inspect_package(work, package, version, None, identities())
            require(package.read_bytes() == source.read_bytes(), "Installer changed during verification")
            print(hashlib.sha256(package.read_bytes()).hexdigest(), source)
        return
    require(args.output is not None, "Supply a package output directory")
    output = args.output.resolve()
    require(source not in [output, *output.parents], "Keep the output outside the payload")
    signers = identities() if args.release else None
    if signers:
        profile = os.environ.get("SYNCTHIA_NOTARY_PROFILE", "")
        require(profile.strip() and not profile.startswith("-"), "Set SYNCTHIA_NOTARY_PROFILE")
    version = check_payload(source)
    suffix = "" if args.release else "-UNSIGNED-TEST"
    target = output / f"Syncthia-{version}-macOS-arm64{suffix}.pkg"
    require(not os.path.lexists(target), f"Refusing to replace {target}")
    output.mkdir(exist_ok=True, parents=True)
    with tempfile.TemporaryDirectory(prefix="syncthia-mac-", dir="/private/tmp") as temp:
        work = Path(temp)
        payload = work / "Syncthia"
        # Fresh files avoid copying quarantine, Finder metadata or resource forks.
        for path in source.rglob("*"):
            dest = payload / path.relative_to(source)
            require(not path.is_symlink(), "Symlinks are not allowed in the payload")
            if path.is_file():
                dest.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(path, dest)
                dest.chmod(0o755 if dest == payload / LIBRARY else 0o644)
        for folder in [payload, *payload.rglob("*")]:
            if folder.is_dir():
                folder.chmod(0o755)
        if signers:
            run("codesign", "--force", "--timestamp", "--options", "runtime", "--sign",
                signers[0], payload / LIBRARY, private=True)
        require(check_payload(payload) == version, "Version changed during packaging")
        dist = (HERE / "Distribution.xml").read_text()
        (work / "Distribution").write_text(dist.replace("@ID@", IDENTIFIER).replace("@VERSION@", version))
        component = work / "Syncthia.pkg"
        package = work / target.name
        run("pkgbuild", "--root", payload, "--identifier", IDENTIFIER, "--version", version,
            "--install-location", LOCATION, "--ownership", "recommended", component)
        signature = ["--sign", signers[1], "--timestamp"] if signers else []
        run("productbuild", "--distribution", work / "Distribution", "--package-path", work,
            "--identifier", IDENTIFIER, "--version", version, *signature, package,
            private=bool(signers), cwd=work)
        if signers:
            check_library(payload / LIBRARY, signers[0])
            check_installer(package, signers[1])
            notarise(package, profile)
        inspect_package(work, package, version, payload, signers)
        # Publish only after all checks. Hard-linking the staged output refuses
        # a concurrent writer and never exposes a half-copied package.
        with tempfile.NamedTemporaryFile(dir=output, prefix=".syncthia-") as ready:
            ready.write(package.read_bytes())
            ready.flush()
            os.fchmod(ready.fileno(), 0o644)
            os.link(ready.name, target)
        print(hashlib.sha256(target.read_bytes()).hexdigest(), target)


if __name__ == "__main__":
    for signum in (signal.SIGTERM, signal.SIGHUP):
        signal.signal(signum, signal.default_int_handler)
    try:
        main()
    except (KeyboardInterrupt, OSError, subprocess.TimeoutExpired) as error:
        if isinstance(error, subprocess.TimeoutExpired):
            raise SystemExit("Tool timed out. Check any outstanding notary submissions.") from None
        raise SystemExit(str(error) or "Packaging interrupted") from None
