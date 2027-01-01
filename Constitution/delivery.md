# Delivery

## S16. Verify both installer policies

Mac releases use the project’s Developer ID Application identity for the
native library and Developer ID Installer identity for the package. Verify
both signatures, notarisation, the stapled ticket and the current-user
install destination. Keep credentials on the signing Mac. Windows release
installers and their native Syncthia DLL are unsigned by design.
Build Windows x64 and ARM64 separately. Match the package name and DLL
machine type to the Audacity process, including when x64 Audacity runs
under emulation. Both builds use the same per-user extension location.

Keep test packages separate. Test install, upgrade and removal on the actual
target with a disposable account. Confirm that Audacity loads the correct
binary, settings survive and unrelated files are untouched. A compiled
installer alone only proves packaging.

**Checked by** the platform builders, extracted payload verification,
installer tests and the [release checklist](../docs/releases.md).

## S17. Track one release number

[VERSION](../VERSION) holds a three-part X.Y.Z version. CMake, the Audacity
manifest, history, installer filenames and GitHub release tag agree. Keep
history newest first. Record platform availability honestly. Publish only
authorised, tested assets from the reviewed tag. Never overwrite a released
version. Compare the downloaded installer bytes with the approved checksums.

**Checked by** [version.py](../scripts/version.py), [release.py](../scripts/release.py)
and a round trip through the intended GitHub release.
