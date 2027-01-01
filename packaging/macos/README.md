# Apple silicon installer

Build on an Apple silicon Mac with native Python 3, Xcode and the macOS
packaging tools. Start in the repository root. Use the staged `Syncthia`
folder from the [build instructions](../../BUILD.md). It contains the
manifest, QML and native library. The scripts make a private copy before
packaging and never install into a user account.

## Local package tests

Set `PAYLOAD` to that staged folder. Run the tests before selecting a release
candidate.

```sh
packaging/macos/test.sh "$PAYLOAD"
```

This creates and removes an unsigned Installer archive. It checks the
expanded files, receipt, native library, permitted installation domain and
source preservation. Negative controls cover wrong or extra files, unsafe
paths, links, wrong architecture, wrong binary type, missing identities,
overwrite attempts and renamed rehearsal packages.

To retain a rehearsal for inspection, use a separate output directory.

```sh
packaging/macos/build.sh --dry-run "$PAYLOAD" dist/rehearsal
```

Files ending in `-UNSIGNED-TEST.pkg` are local test artifacts. Never publish
them. The arm64 library still requires a valid local build signature.

## Approved release

Follow the [delivery rules](../../Constitution/delivery.md). Obtain specific
approval to use the signing identities and submit the installer to Apple.
Use local environment variables on the signing machine.

| Variable | Value |
| --- | --- |
| `SYNCTHIA_APP_IDENTITY` | Full Developer ID Application certificate name, including team ID |
| `SYNCTHIA_INSTALLER_IDENTITY` | Full Developer ID Installer certificate name for the same team |
| `SYNCTHIA_NOTARY_PROFILE` | Name of a previously configured notarytool keychain profile |

Keep keychain material and identity values outside the repository. Run
the release command only after validating the staged build and reviewing
the intended version and destination.

```sh
packaging/macos/build.sh --release "$PAYLOAD" dist/release
```

The builder signs the dylib with hardened runtime and timestamp, signs the
outer package, requests notarisation, checks acceptance, staples the ticket
and verifies the package. It writes `Syncthia-X.Y.Z-macOS-arm64.pkg` only
after verification and refuses to replace existing output. It prints the
final SHA-256. On a timeout, reconcile the submission with Apple before
retrying. No GitHub upload occurs here.

For a second inspection, supply both expected identity names and the
installer from the exact matching checkout. This command verifies the
signatures, notarisation ticket, Gatekeeper assessment, arm64 library,
version, home domain and packaged files. It needs no notary profile or
private keys. Compare its SHA-256 with the approved artifact.

```sh
packaging/macos/build.sh --verify "dist/release/Syncthia-$(cat VERSION)-macOS-arm64.pkg"
```

## Installation and upgrade checks

Use a disposable macOS account. Quit Audacity before installing or replacing
the extension. The distribution allows only the current user's home.
Installer resolves the component path beneath that home, at
`~/Library/Application Support/Audacity/Audacity4/extensions/Syncthia`.
The stable receipt identifier is `com.ruminantaudioworks.syncthia`.
There are no installer scripts.

Check a fresh install and then an upgrade from the previous release.
Verify the loaded dylib, saved MIDI destination and delay in Audacity.
Compare the installed files against the expanded payload. Confirm that
neighbouring extensions and unrelated files survived. For removal, quit
Audacity and remove only the installed Syncthia files. Preserve custom files
and `~/Library/Preferences/Syncthia/Syncthia.ini`. Reopen Audacity to verify
the menu entry disappears. Record these results separately from build tests.
