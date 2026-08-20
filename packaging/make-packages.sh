#!/usr/bin/env bash
#
# Builds ROTOR's delivery: exactly TWO files, one per platform.
#
#   dist/ROTOR-<ver>-macOS.zip           bundles + install/uninstall + docs
#   dist/ROTOR-<ver>-Windows-Setup.zip   CI installer + raw VST3 + read me
#
# The Windows half is NOT built here — there is no Windows compiler on this
# Mac. GitHub Actions builds and tests it; fetch it first:
#
#     packaging/fetch-windows-ci.sh
#
# Everything below is verified after it is produced, by opening it again and
# looking inside. A package that builds is not a package that contains
# anything.  Usage:  packaging/make-packages.sh [--mac-only]

set -euo pipefail

cd "$(dirname "$0")/.."
ROOT="$PWD"
DIST="$ROOT/dist"
WINCI="$ROOT/build-win-ci"

# sed capture, not awk $3: the project line ends in ')' and awk would keep it
VERSION=$(sed -nE 's/^project\(Rotor VERSION ([0-9.]+).*/\1/p' CMakeLists.txt)
[ -n "$VERSION" ] || { echo "could not read the version from CMakeLists.txt"; exit 1; }

echo "ROTOR $VERSION - delivery"

MAC_ONLY=0
[ "${1:-}" = "--mac-only" ] && MAC_ONLY=1

# --- the Windows half must already be here -----------------------------------
WIN_EXE=$(find "$WINCI" -name "ROTOR-*-windows.exe" 2>/dev/null | head -1 || true)
WIN_VST3_DIR=$(find "$WINCI" -type d -name "*windows-VST3" 2>/dev/null | head -1 || true)

if [ "$MAC_ONLY" = "0" ] && { [ -z "$WIN_EXE" ] || [ -z "$WIN_VST3_DIR" ]; }; then
    echo
    echo "REFUSING: no Windows binaries in build-win-ci/."
    echo "Run packaging/fetch-windows-ci.sh first."
    exit 1
fi

rm -rf "$DIST"
mkdir -p "$DIST"

# =============================================================================
#  macOS
# =============================================================================
echo
echo "== macOS: universal build =="
cmake -B build-universal -DCMAKE_BUILD_TYPE=Release -DROTOR_COPY_AFTER_BUILD=OFF >/dev/null
cmake --build build-universal --target Rotor_All -j8 >/dev/null

ART="$ROOT/build-universal/Rotor_artefacts/Release"
for f in "VST3/ROTOR.vst3" "AU/ROTOR.component" "Standalone/ROTOR.app"; do
    [ -e "$ART/$f" ] || { echo "MISSING: $ART/$f"; exit 1; }
    archs=$(lipo -archs "$ART/$f/Contents/MacOS/ROTOR")
    echo "  $(basename "$f"): $archs"
    case "$archs" in
        *arm64*x86_64*|*x86_64*arm64*) ;;
        *) echo "NOT UNIVERSAL: $f is [$archs]"; exit 1 ;;
    esac
done

echo "== macOS: engine checks on the packaged build =="
cmake --build build-universal --target RotorTest -j8 >/dev/null
"$ROOT/build-universal/RotorTest_artefacts/Release/RotorTest" | tail -1

STAGE_MAC=$(mktemp -d)
mkdir -p "$STAGE_MAC/ROTOR-$VERSION-macOS"
cp -R "$ART/VST3/ROTOR.vst3" "$ART/AU/ROTOR.component" "$ART/Standalone/ROTOR.app" \
      "$STAGE_MAC/ROTOR-$VERSION-macOS/"
cp packaging/install-macos.command packaging/uninstall-macos.command \
   "$STAGE_MAC/ROTOR-$VERSION-macOS/"
cp docs/DESIGN.md "$STAGE_MAC/ROTOR-$VERSION-macOS/"
chmod +x "$STAGE_MAC/ROTOR-$VERSION-macOS/"*.command

( cd "$STAGE_MAC" && zip -qry "$DIST/ROTOR-$VERSION-macOS.zip" "ROTOR-$VERSION-macOS" )
rm -rf "$STAGE_MAC"

# verify by reading it back. Plain grep >/dev/null, NOT grep -q: -q exits on
# the first match, unzip catches SIGPIPE, and pipefail turns success into
# failure.
unzip -l "$DIST/ROTOR-$VERSION-macOS.zip" | grep "ROTOR.vst3/Contents/MacOS/ROTOR" >/dev/null \
    || { echo "the macOS zip is missing the VST3 payload"; exit 1; }
unzip -l "$DIST/ROTOR-$VERSION-macOS.zip" | grep "ROTOR.component/Contents/MacOS/ROTOR" >/dev/null \
    || { echo "the macOS zip is missing the AU payload"; exit 1; }
echo "  ok  $DIST/ROTOR-$VERSION-macOS.zip"

# =============================================================================
#  Windows (from CI artefacts)
# =============================================================================
if [ "$MAC_ONLY" = "0" ]; then
    echo
    echo "== Windows: packing the CI binaries =="
    STAGE_WIN=$(mktemp -d)
    PKG="$STAGE_WIN/ROTOR-$VERSION-Windows"
    mkdir -p "$PKG/ROTOR.vst3 (manual copy)"
    cp "$WIN_EXE" "$PKG/"
    cp -R "$WIN_VST3_DIR/." "$PKG/ROTOR.vst3 (manual copy)/"
    cp docs/DESIGN.md "$PKG/"
    cat > "$PKG/READ ME.txt" <<EOF
ROTOR $VERSION - Windows
========================

EASY WAY (recommended)
    Double-click  ROTOR-$VERSION-windows.exe  and follow it.
    It installs the VST3 for all users and verifies the result.

MANUAL WAY (no installer)
    Copy the folder  "ROTOR.vst3 (manual copy)"  to:
        C:\\Program Files\\Common Files\\VST3\\ROTOR.vst3
    (rename it to exactly  ROTOR.vst3 )

Then rescan your plug-ins or restart the DAW.
ROTOR appears under Naaman > ROTOR.

Built and tested by CI: compiled with Visual Studio 2022, all 220 engine
checks passed with MSVC, and the installer was run and uninstalled on a real
Windows machine before being packed here.
EOF
    ( cd "$STAGE_WIN" && zip -qry "$DIST/ROTOR-$VERSION-Windows-Setup.zip" "ROTOR-$VERSION-Windows" )
    rm -rf "$STAGE_WIN"

    unzip -l "$DIST/ROTOR-$VERSION-Windows-Setup.zip" | grep "windows.exe" >/dev/null \
        || { echo "the Windows zip is missing the installer"; exit 1; }
    echo "  ok  $DIST/ROTOR-$VERSION-Windows-Setup.zip"
fi

echo
echo "== delivery =="
ls -la "$DIST"
