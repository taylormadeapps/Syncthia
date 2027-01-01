#!/bin/sh
# Exercise a real installer archive without installing or signing anything.
set -eu
test "$#" -eq 1 || { echo "Usage: $0 Syncthia-payload-folder" >&2; exit 2; }
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"
unset SYNCTHIA_APP_IDENTITY SYNCTHIA_INSTALLER_IDENTITY SYNCTHIA_NOTARY_PROFILE
export LC_ALL=C
version="$(python3 -B "$root/scripts/version.py" check --payload "$1")"
df -h /private/tmp
work="$(mktemp -d /private/tmp/syncthia-pkg-test.XXXXXXXX)"
cleanup_syncthia_installer() {
    case "$work" in /private/tmp/syncthia-pkg-test.????????) find "$work" -depth -delete ;; esac
    test ! -e "$work"
}
trap cleanup_syncthia_installer EXIT
trap 'exit 1' HUP INT TERM

source_dir="$work/fixture/Syncthia"
output="$work/output with spaces"
mkdir "$work/fixture"
cp -R "$1" "$source_dir"
builder="$here/build.sh"
"$builder" --dry-run "$source_dir" "$output"
package="$output/Syncthia-$version-macOS-arm64-UNSIGNED-TEST.pkg"
test -s "$package"
test ! -e "$output/Syncthia-$version-macOS-arm64.pkg"
if pkgutil --check-signature "$package" > "$work/signature" 2>&1; then
    echo "Rehearsal package should be unsigned" >&2
    exit 1
fi
grep -q 'no signature' "$work/signature"
pkgutil --expand-full "$package" "$work/expanded"
diff -r "$1" "$work/expanded/Syncthia.pkg/Payload"
diff -r "$1" "$source_dir"
shasum -a 256 "$package" > "$work/before"
echo "PASS  Test name, unsigned archive, unchanged source and extracted payload"

expect_refusal() {
    reason="$1"
    shift
    if "$builder" "$@" > "$work/outcome" 2>&1; then
        echo "Expected refusal for $reason" >&2
        exit 1
    fi
    grep -Fq "$reason" "$work/outcome" || { cat "$work/outcome" >&2; exit 1; }
    echo "PASS  $reason"
}

expect_refusal "Unexpected release filename" --verify "$package"
renamed="$work/Syncthia-$version-macOS-arm64.pkg"
cp "$package" "$renamed"
# Only verify existing bytes. These synthetic labels match no real key.
(
    export SYNCTHIA_APP_IDENTITY="Developer ID Application: Example (0000000000)"
    export SYNCTHIA_INSTALLER_IDENTITY="Developer ID Installer: Example (0000000000)"
    expect_refusal "pkgutil failed" --verify "$renamed"
)
expect_refusal "Refusing to replace" --dry-run "$source_dir" "$output"
shasum -a 256 -c "$work/before"
expect_refusal "Keep the output outside" --dry-run "$source_dir" "$source_dir/unsafe"
expect_refusal "Supply the full Developer ID Application identity" --release "$source_dir" "$work/rejected"

printf 'unexpected\n' > "$source_dir/.extra"
expect_refusal "Unexpected payload" --dry-run "$source_dir" "$work/rejected"
rm "$source_dir/.extra"
ln -s manifest.json "$source_dir/linked"
expect_refusal "Links are forbidden" --dry-run "$source_dir" "$work/rejected"
rm "$source_dir/linked"
printf '\n' >> "$source_dir/manifest.json"
expect_refusal "Payload does not match" --dry-run "$source_dir" "$work/rejected"
cp "$1/manifest.json" "$source_dir/manifest.json"
# Both fixtures are unlinked Mach-O objects. Isolate the architecture
# guard first, then the library type guard with the right architecture.
binary="$source_dir/SyncthiaNative/libsyncthia.dylib"
xcrun clang -arch x86_64 -x c -c /dev/null -o "$binary"
expect_refusal "Expected arm64 only" --dry-run "$source_dir" "$work/rejected"
xcrun clang -arch arm64 -x c -c /dev/null -o "$binary"
expect_refusal "Expected a 64-bit Apple silicon dynamic library" --dry-run "$source_dir" "$work/rejected"
test ! -e "$work/rejected"
