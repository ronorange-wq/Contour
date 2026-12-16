#!/bin/bash
# Makes the standard macOS installer. usage: make-pkg.sh <artefacts/Release dir> <output.pkg>
set -euo pipefail
REL="$1"; OUT="$2"; VERSION=1.1.0
WORK="$(mktemp -d)"; mkdir -p "$(dirname "$OUT")"
make_component() { # name, bundle, install folder
  local root="$WORK/root-$1"; mkdir -p "$root"
  ditto "$2" "$root/$(basename "$2")"
  pkgbuild --analyze --root "$root" "$WORK/$1.plist"
  # Always install to the plug-in folder, even if a copy exists elsewhere (e.g. a build folder).
  # pkgbuild writes this key only for some bundle types, so replace or add it.
  /usr/libexec/PlistBuddy -c "Delete :0:BundleIsRelocatable" "$WORK/$1.plist" 2>/dev/null || true
  /usr/libexec/PlistBuddy -c "Add :0:BundleIsRelocatable bool false" "$WORK/$1.plist"
  pkgbuild --root "$root" --component-plist "$WORK/$1.plist" --identifier "com.contouraudio.drumgate.$1" \
    --version "$VERSION" --install-location "$3" "$WORK/$1.pkg"
}
make_component vst3 "$REL/VST3/Contour Drum Gate.vst3" "/Library/Audio/Plug-Ins/VST3"
make_component au "$REL/AU/Contour Drum Gate.component" "/Library/Audio/Plug-Ins/Components"
productbuild --distribution "$(cd "$(dirname "$0")" && pwd)/distribution.xml" --package-path "$WORK" "$OUT"
pkgutil --expand "$OUT" "$WORK/expanded"
ls "$WORK/expanded"
