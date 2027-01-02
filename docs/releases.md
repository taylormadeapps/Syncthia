# GitHub release procedure

Use [the delivery policy](../Constitution/delivery.md). Packaging and
verification are local. Signing, notarisation, tagging, uploading a draft and
publishing each need explicit authority for the release. Keep Apple credentials
on the signing Mac. GitHub needs only the final installers and checksums.

## Decide what can ship

1. Check [VERSION](../VERSION), [HISTORY.md](../HISTORY.md), the reviewed
   source revision, target host and [versioning rules](versioning.md).
   Record the release date and accurate platform availability. Resolve
   licensing and third-party notices before first publication.
2. Start with a clean checkout of the reviewed commit and a new stage.
   Run the [harness checks](harness.md), build and [functional tests](functional-tests.md).
   Keep reports and per-platform library hashes with the release evidence.
   Retain any first-start outlier. The development build still needs
   real hardware qualification.
3. Review the source file list. Exclude personal paths, local captures,
   credentials, development archives, test fixtures and unrelated binaries.
   Check the target repository, existing Git tags and release assets. Do
   not overwrite an existing tag or asset. A missing or untested platform
   stays out of the release.

## Build the installers

Use one empty directory for the final assets. Keep all rehearsals and test
results separate. Choose only the platforms approved for this release.

| Platform | Installer | Policy | Procedure |
| --- | --- | --- | --- |
| Apple silicon Mac | `Syncthia-X.Y.Z-macOS-arm64.pkg` | Signed dylib, signed package, notarised and stapled | [Mac builder](../packaging/macos/README.md) |
| Windows x64 | `Syncthia-X.Y.Z-Windows-x64.exe` | Unsigned DLL, installer and uninstaller | [Windows builder](../packaging/windows/README.md) |
| Windows ARM64 | `Syncthia-X.Y.Z-Windows-arm64.exe` | Unsigned DLL, installer and uninstaller | [Windows builder](../packaging/windows/README.md) |

Use the staged Windows runtime for release checks. The fixture in the
installer tests has no executable code. Never ship that fixture. For the Mac
use Developer ID Application and Developer ID Installer from the same
team. A local linker signature does not meet release requirements.

## Installer test matrix

Use disposable accounts on each intended target and quit Audacity before
each install or uninstall. Record the exact installer digest and the loaded
extension path and hash. Keep evidence for each applicable case.

| Case | Required observation |
| --- | --- |
| Package rehearsal | Inventory, version, signing policy, architecture, rejection of wrong inputs and refusal to overwrite |
| First install | Current user only, correct path, three Tools actions, service starts disarmed |
| Real use | Saved destination and delay, playback, pause, resume, cold overdub, Stop and shutdown |
| Upgrade | Existing settings and unrelated extensions survive, only the new library loads |
| Failed update | Inspect original files and recovery path before retrying |
| Removal | Tools entry disappears after relaunch, settings and unrelated files survive |

On Windows on Arm, verify native ARM64 and emulated x64 separately.
Record the architecture of the running Audacity process and the loaded DLL.
Check that Configure shows MIDI output and Clock delay. Test switching
architectures with a saved configuration when both packages are available.
On a first release record which upgrade scenarios could not be exercised.
Record inspection separately from installation and physical device testing.

## Verify the assets

Run in a POSIX shell from the checkout root. Set `assets` to the directory
containing only this release's installer files. On Mac supply expected
signer identities for inspection. Windows verification needs 7-Zip.
Any failed command blocks the dependent step.

```sh
tag="$(cat VERSION)"
repo=taylormadeapps/Syncthia
git status --short --branch
git rev-parse HEAD
git rev-parse "refs/tags/$tag^{commit}"
git ls-remote --tags origin "refs/tags/$tag" "refs/tags/$tag^{}"
gh release list --repo "$repo"
python3 -B scripts/release.py prepare --tag "$tag" --assets "$assets"
```

Check the local and remote tag resolve to the reviewed commit. Use the
peeled commit for an annotated tag. A missing tag requires a separate
operator decision. The prepare command verifies each installer, rejects
unexpected files and writes a new `SHA256SUMS` only on success. Compare
the digests with the packages tested on the target machines. Do not use
a private signing profile or an upload token in any shared file.

## Draft, verify and publish

Keep release notes outside the assets directory. Lead with what changed and
who needs the update. Name the tested systems, unsigned Windows builds and
known limitations. Link to [timing results](timing.md) for measurements.
See the [0.2.0 release notes](release-notes/0.2.0.md), [0.1.1 release notes](release-notes/0.1.1.md) and [revised 0.1.0 notes](release-notes/0.1.0.md).

With approval to create a GitHub draft, set `notes` to the reviewed file for
this tag. Check for an existing release with
`gh release view "$tag" --repo "$repo"`. Distinguish
an absent release from an authentication or network failure. Check the exact
asset list again before upload.

```sh
gh release create "$tag" "$assets"/* --repo "$repo" --verify-tag --draft \
  --title "Syncthia $tag" --notes-file "$notes"
```

Inspect the remote draft and compare the download to the approved originals.
Set `download` to a fresh, empty, task-owned directory with cleanup registered.

```sh
gh release view "$tag" --repo "$repo" --json tagName,isDraft,assets,url
gh release download "$tag" --repo "$repo" --dir "$download"
python3 -B scripts/release.py compare --tag "$tag" --assets "$assets" --download "$download"
```

Publish the verified draft only with specific publication approval. Repeat
the download and comparison in a fresh directory and verify the public URL
and visible assets. If an upload or publication times out, reconcile GitHub
state before any retry. Report partial completion precisely.
