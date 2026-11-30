#!/bin/sh
# H8: add the .thunder document type / UTI to a built bundle's Info.plist. $1 = the bundle's Contents dir, $2 = mac/Info-extra.plist. (The microphone text is mac/add_mic_key.sh, H7.)
set -e
P="$1/Info.plist"
/usr/libexec/PlistBuddy -c 'Delete :CFBundleDocumentTypes' "$P" >/dev/null 2>&1 || true
/usr/libexec/PlistBuddy -c 'Delete :UTExportedTypeDeclarations' "$P" >/dev/null 2>&1 || true
/usr/libexec/PlistBuddy -c "Merge $2" "$P"
# The oldest macOS (30 Nov): the same value as the binary's minimum, CMAKE_OSX_DEPLOYMENT_TARGET in native/CMakeLists.txt ($3; 13.0 when not given).
/usr/libexec/PlistBuddy -c 'Delete :LSMinimumSystemVersion' "$P" >/dev/null 2>&1 || true
/usr/libexec/PlistBuddy -c "Add :LSMinimumSystemVersion string ${3:-13.0}" "$P"
plutil -lint "$P"
