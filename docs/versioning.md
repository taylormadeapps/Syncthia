# Versioning

[VERSION](../VERSION) is the source of truth. Use three decimal integers
`X.Y.Z` in the file, the extension, the Windows display version, the Mac
package and GitHub tag. For example, `0.1.0` is valid. Prefixes, suffixes,
leading zeroes and a fourth public component are rejected. Windows requires a
fourth numeric field in its binary resource, which the installer sets to zero.

- Change X for incompatible changes, Y for compatible features and Z for fixes.
- Agree on the next number before editing. Keep one [history](../HISTORY.md)
  entry per version, newest first. Use `## X.Y.Z — Unreleased` during development.
  Replace Unreleased with the actual release date when preparing publication.
- Set VERSION, run `python3 -B scripts/version.py sync` and review the manifest
  diff. The command changes only the version field. CMake reads VERSION at
  configure time and rejects a stale manifest.
- Run `python3 -B scripts/check-harness.py`, then rebuild using [BUILD.md](../BUILD.md).
  Check a proposed tag with `python3 -B scripts/version.py check --tag "$tag"`.
  Check staged source bytes and inventory with
  `python3 -B scripts/version.py check --payload "$stage/Syncthia"`.
- For a release follow [the release procedure](releases.md). Use a new version
  if published bytes need changing. Never move a published tag to a different commit.

The Qt runtime version, QML module versions, Audacity version and the
settings schema are separate compatibility contracts. A Syncthia release
number change alone should leave them intact.
