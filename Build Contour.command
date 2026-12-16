#!/bin/bash
# Builds Contour Drum Gate for Apple Silicon, runs the tests and, only if you agree, installs it.
set -euo pipefail
cd "$(dirname "$0")"
CMAKE_VERSION=3.31.6
CMAKE_SHA=330b9514f5112e5ed4fb08b8b05803b776fd9b539a6ae12927d14dcc0ee2ba8d

[[ "$(uname -s)" == Darwin ]] || { echo "This script is for macOS."; exit 1; }
if ! xcrun --find clang++ >/dev/null 2>&1; then
  echo "Apple's command line tools are missing. An installer window will open; run this again when it finishes."
  xcode-select --install || true
  exit 1
fi

if command -v cmake >/dev/null && [[ "$(printf '%s\n3.24\n' "$(cmake --version | awk 'NR==1{print $3}')" | sort -V | head -1)" == 3.24* ]]; then
  CMAKE=cmake; CTEST=ctest
else
  TOOLS="$PWD/build-tools"; NAME="cmake-$CMAKE_VERSION-macos-universal"
  if [[ ! -x "$TOOLS/$NAME/CMake.app/Contents/bin/cmake" ]]; then
    echo "Downloading CMake $CMAKE_VERSION into this folder (nothing is installed system-wide)..."
    mkdir -p "$TOOLS"
    curl -fL "https://github.com/Kitware/CMake/releases/download/v$CMAKE_VERSION/$NAME.tar.gz" -o "$TOOLS/cmake.tar.gz"
    echo "$CMAKE_SHA  $TOOLS/cmake.tar.gz" | shasum -a 256 -c -
    tar -xzf "$TOOLS/cmake.tar.gz" -C "$TOOLS"
  fi
  CMAKE="$TOOLS/$NAME/CMake.app/Contents/bin/cmake"; CTEST="$TOOLS/$NAME/CMake.app/Contents/bin/ctest"
fi

"$CMAKE" -S . -B build-mac -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64
"$CMAKE" --build build-mac --parallel "$(sysctl -n hw.ncpu)"
"$CTEST" --test-dir build-mac --output-on-failure

OUT="$PWD/build-mac/ContourDrumGate_artefacts/Release"
VST3="$OUT/VST3/Contour Drum Gate.vst3"; AU="$OUT/AU/Contour Drum Gate.component"
for bundle in "$VST3" "$AU"; do codesign --force --deep --sign - "$bundle"; codesign --verify --deep "$bundle"; done
echo; echo "Built:"; echo "  $VST3"; echo "  $AU"
lipo -archs "$VST3/Contents/MacOS/Contour Drum Gate"

install_one() {
  local src="$1" dir="$2" dst="$2/$(basename "$1")"
  if [[ -e "$dst" ]]; then echo "Already installed, left untouched: $dst"; echo "  Move it away yourself and run this again to replace it."; return; fi
  mkdir -p "$dir"; cp -R "$src" "$dst"; echo "Installed: $dst"
}
read -r -p "Install for this user now? Existing copies are never overwritten. [y/N] " answer || answer=n
if [[ "$answer" == [yY]* ]]; then
  install_one "$VST3" "$HOME/Library/Audio/Plug-Ins/VST3"
  install_one "$AU" "$HOME/Library/Audio/Plug-Ins/Components"
fi
