#!/bin/sh
# Build Contents/Resources/AppIcon.icns from the app's 512 px icon with sips + iconutil (both ship with macOS; no binary is kept in the repo).
# $1 = the bundle's Contents dir, $2 = the source PNG (repo icons/plus-icon-512.png). The 1024 px size (512@2x) is the 512 master upscaled by sips.
set -e
C="$1"; SRC="$2"
[ -s "$SRC" ] || { echo "make_icns: missing $SRC" >&2; exit 1; }
S="$(mktemp -d)/AppIcon.iconset"; mkdir -p "$S" "$C/Resources"
for p in 16:icon_16x16 32:icon_16x16@2x 32:icon_32x32 64:icon_32x32@2x 128:icon_128x128 256:icon_128x128@2x 256:icon_256x256 512:icon_256x256@2x 512:icon_512x512 1024:icon_512x512@2x; do
  sips -z "${p%%:*}" "${p%%:*}" "$SRC" --out "$S/${p#*:}.png" >/dev/null
done
iconutil -c icns "$S" -o "$C/Resources/AppIcon.icns"
test -s "$C/Resources/AppIcon.icns"
# CFBundleIconFile (CMake's MACOSX_BUNDLE_ICON_FILE writes it too; this keeps the script correct on its own)
/usr/libexec/PlistBuddy -c 'Delete :CFBundleIconFile' "$C/Info.plist" >/dev/null 2>&1 || true
/usr/libexec/PlistBuddy -c 'Add :CFBundleIconFile string AppIcon' "$C/Info.plist"
