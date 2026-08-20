#!/usr/bin/env bash
#
# Installs ROTOR for the current user. Double-click me.
#
# Copies the bundles that sit NEXT TO this script into the user plug-in
# folders (no admin password needed), then verifies every copy by looking at
# what actually landed — a copy that "succeeded" into the wrong place is the
# silent failure that costs an evening.

set -euo pipefail
cd "$(dirname "$0")"

VST3_DST="$HOME/Library/Audio/Plug-Ins/VST3"
AU_DST="$HOME/Library/Audio/Plug-Ins/Components"
APP_DST="$HOME/Applications"

echo "ROTOR - installing for $USER"
echo

fail() { echo; echo "INSTALL FAILED: $1"; echo; read -r -p "Press Enter to close."; exit 1; }

[ -d "ROTOR.vst3" ]      || fail "ROTOR.vst3 is not next to this script."
[ -d "ROTOR.component" ] || fail "ROTOR.component is not next to this script."

mkdir -p "$VST3_DST" "$AU_DST" "$APP_DST"

rm -rf "$VST3_DST/ROTOR.vst3" "$AU_DST/ROTOR.component"
cp -R "ROTOR.vst3" "$VST3_DST/"
cp -R "ROTOR.component" "$AU_DST/"
[ -d "ROTOR.app" ] && { rm -rf "$APP_DST/ROTOR.app"; cp -R "ROTOR.app" "$APP_DST/"; }

# Verify the payload, not the folder.
[ -f "$VST3_DST/ROTOR.vst3/Contents/MacOS/ROTOR" ] || fail "the VST3 copy is empty."
[ -f "$AU_DST/ROTOR.component/Contents/MacOS/ROTOR" ] || fail "the AU copy is empty."

# macOS quarantines downloaded bundles; a quarantined plug-in silently fails
# to scan. Clearing our own fresh copies is the standard, safe fix.
xattr -dr com.apple.quarantine "$VST3_DST/ROTOR.vst3" "$AU_DST/ROTOR.component" 2>/dev/null || true
[ -d "$APP_DST/ROTOR.app" ] && xattr -dr com.apple.quarantine "$APP_DST/ROTOR.app" 2>/dev/null || true

echo "  ok  $VST3_DST/ROTOR.vst3"
echo "  ok  $AU_DST/ROTOR.component"
[ -d "$APP_DST/ROTOR.app" ] && echo "  ok  $APP_DST/ROTOR.app"
echo
echo "Done. Rescan your plug-ins or restart the DAW - ROTOR is under Naaman > ROTOR."
read -r -p "Press Enter to close."
