#!/bin/sh
# H8: sign a built bundle with the hardened runtime and the entitlements of mac/Thunder.entitlements.
#   sh mac/sign.sh "build/desktop/Thunder Plus.app"                    ad hoc ("-"): what CI does, so the bundle runs and the entitlements can be checked
#   sh mac/sign.sh "Thunder Plus.app" "Developer ID Application: NAME (TEAMID)"   a real release (needs the Apple Developer membership); then notarise: xcrun notarytool submit ... --wait; xcrun stapler staple
set -e
APP="$1"; ID="${2:--}"
HERE="$(cd "$(dirname "$0")" && pwd)"
# a Developer ID signature needs Apple's secure timestamp (notarisation refuses one without); ad hoc ("-", CI) has none and needs no network
if [ "$ID" = "-" ]; then TS="--timestamp=none"; else TS="--timestamp"; fi
# 20 Dec: 0.0.0-native.683 died at launch ("Library not loaded: @rpath/libnuked_opl3.dylib ... different Team IDs"). Under the hardened runtime, library validation makes dyld refuse a dylib whose Team ID differs from the
# process's, and an ad hoc pair has none at all. So: (1) Thunder.entitlements turns library validation off (the Nuked cores are meant to be user-replaceable anyway); (2) every nested dylib is signed FIRST with the same
# identity, then the app (inside-out, no --deep); (3) the build tree's absolute RPATH (e.g. /Users/runner/.../build/core/chips) is removed, leaving only @executable_path/../Frameworks. install_name_tool invalidates the
# signature, so this runs before the signing below.
BIN="$APP/Contents/MacOS/$(/usr/libexec/PlistBuddy -c 'Print :CFBundleExecutable' "$APP/Contents/Info.plist")"
otool -l "$BIN" | awk '/cmd LC_RPATH/{r=1} r&&/path /{print $2; r=0}' | while read -r rp; do
  if [ "$rp" != "@executable_path/../Frameworks" ]; then install_name_tool -delete_rpath "$rp" "$BIN"; fi
done
otool -l "$BIN" | grep -q "path @executable_path/../Frameworks" || install_name_tool -add_rpath "@executable_path/../Frameworks" "$BIN"
for f in "$APP"/Contents/Frameworks/*.dylib "$APP"/Contents/Frameworks/*.framework; do
  [ -e "$f" ] || continue
  codesign --force --options runtime $TS --sign "$ID" "$f"
done
codesign --force --options runtime $TS --entitlements "$HERE/Thunder.entitlements" --sign "$ID" "$APP"
codesign --verify --deep --strict "$APP"
codesign -dv "$APP" 2>&1 | head -8
