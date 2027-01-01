#!/usr/bin/env python3
"""Validate the standalone Syncthia repository. No SDK or network needed."""
import argparse
import json
from pathlib import Path
import re
import shutil
import sys

from version import check_version

ROOT = Path(__file__).resolve().parents[1]
HOSTS = ("agents", "claude", "codex", "gemini")
SKILLS = {"syncthia-" + name for name in (
    "build", "test", "test-host", "test-installers", "version", "package", "release")}
RULES = {"S0", "S4", "S2", "S13", "S5", "S7", "S9", "S16", "S17"}
AUTHORITY = (
    "Commit or push only with explicit operator approval for that change.",
    "The operator sends email. Only an explicit override for a specific message "
    "at the time of sending permits an exception.",
)
LINKS = re.compile(r"\]\(([^)\s]+)\)")


def require(ok, message):
    if not ok:
        raise ValueError(message)


def read(path):
    return path.read_text(encoding="utf-8")


def files(root):
    return {p.relative_to(root) for p in root.rglob("*")
            if p.is_file() and p.name != ".DS_Store" and "__pycache__" not in p.parts}


def check_policy(path):
    text = " ".join(read(path).split())
    for phrase in AUTHORITY:
        require(phrase in text, f"{path.name} is missing the authority rule '{phrase}'")


def check_chapters(root):
    index = root / "constitution.md"
    chapters = set((root / "Constitution").rglob("*.md"))
    known, numbers = set(), []
    for row in read(index).splitlines():
        if "](Constitution/" not in row:
            continue
        links = LINKS.findall(row)
        require(len(links) == 1, "Expected one chapter per constitution row")
        path = root / links[0]
        require(path in chapters and path not in known, f"Missing or repeated chapter {links[0]}")
        known.add(path)
        parts = re.split(r"^## (S[0-9]+)\. ", read(path), flags=re.MULTILINE)
        ids = parts[1::2]
        require(ids and ids == re.findall(r"\bS[0-9]+\b", row), f"Rule index mismatch in {path.name}")
        for number, body in zip(ids, parts[2::2]):
            require(re.search(r"^\*\*Checked by\*\* \S", body, re.M), f"Missing check for {number}")
        numbers.extend(ids)
    require(known == chapters, "Unindexed constitution chapter")
    require(set(numbers) == RULES and len(numbers) == len(RULES), "Missing or repeated rule")
    check_policy(root / "Constitution/working-agreement.md")


def mirror(root):
    source = root / ".agents/skills"
    for name in HOSTS[1:]:
        shutil.copyfile(root / "AGENTS.md", root / (name.upper() + ".md"))
        for rel in files(source):
            target = root / f".{name}/skills" / rel
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source / rel, target)


def check(root):
    check_version(root)
    check_chapters(root)
    main = root / "AGENTS.md"
    links = LINKS.findall(read(main))
    require("constitution.md" in links, "Guide must route to the constitution")
    source = root / ".agents/skills"
    inventory = files(source)
    routes = {f".agents/skills/{name}/SKILL.md" for name in SKILLS}
    require({s for s in links if s.endswith("/SKILL.md")} == routes, "Missing or unexpected skill route")
    require({".agents/skills/" + p.as_posix() for p in inventory if p.name == "SKILL.md"} == routes,
            "Unrouted or missing skill")
    for route in sorted(routes):
        path = root / route
        chunks = read(path).split("---", 2)
        require(len(chunks) == 3 and not chunks[0] and chunks[2].strip()
                and f"name: {path.parent.name}" in chunks[1].splitlines()
                and re.search(r"^description: \S", chunks[1], re.M), f"Invalid skill header {route}")
    for host in HOSTS:
        guide = root / (host.upper() + ".md")
        check_policy(guide)
        require(main.read_bytes() == guide.read_bytes(), f"Guide drift in {guide.name}")
        folder = root / f".{host}/skills"
        require(files(folder) == inventory, f"Skill inventory differs under .{host}")
        for rel in inventory:
            require((folder / rel).read_bytes() == (source / rel).read_bytes(),
                    f"Skill drift in .{host}/skills/{rel}")
    documents = list(root.glob("*.md"))
    for name in ["docs", "Constitution", "packaging", *("." + h for h in HOSTS)]:
        documents.extend((root / name).rglob("*.md"))
    for doc in documents:
        for link in LINKS.findall(read(doc)):
            if link.startswith(("https://", "http://", "#", "mailto:")):
                continue
            target = (doc.parent / link.split("#")[0]).resolve()
            require(target.is_relative_to(root) and target.exists(),
                    f"{doc.relative_to(root)} has a broken or external link: {link}")
    for entry in ("scripts/version.py", "scripts/functional.py", "scripts/release.py",
                  "tests/AudioMarker.c", "tests/test_functional.py", "packaging/macos/build.sh",
                  "packaging/macos/package.py", "packaging/macos/Distribution.xml", "packaging/macos/test.sh",
                  "packaging/windows/build.py", "packaging/windows/installer.nsi", "packaging/windows/test.py",
                  "packaging/windows/test-install.ps1", "tests/WinMidiTest.cpp"):
        require((root / entry).is_file(), f"Missing workflow file {entry}")
    manifest = root / "Syncthia/manifest.json"
    actions = json.loads(read(manifest))["actions"]
    require([a["code"] for a in actions] == ["start", "configure", "stop"], "Unexpected Tools menu actions")
    for action in actions:
        path = action["code"].capitalize() + ".qml"
        require(action["path"] == path and (manifest.parent / path).is_file(), f"Missing form {path}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sync", action="store_true", help="Update mirrors from AGENTS.md and .agents/skills")
    args = parser.parse_args()
    try:
        if args.sync:
            mirror(ROOT)
        check(ROOT)
    except (OSError, ValueError, KeyError, TypeError) as error:
        sys.exit(f"Syncthia harness failed: {error}")
    print(f"Syncthia {check_version()}: {len(HOSTS)} guides, {len(SKILLS)} mirrored skills and "
          f"{len(RULES)} engineering rules verified.")
