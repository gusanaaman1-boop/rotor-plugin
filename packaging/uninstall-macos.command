#!/usr/bin/env bash
#
# Removes ROTOR from the current user's plug-in folders. Double-click me.

set -euo pipefail

echo "ROTOR - uninstalling for $USER"
echo

removed=0
for f in "$HOME/Library/Audio/Plug-Ins/VST3/ROTOR.vst3" \
         "$HOME/Library/Audio/Plug-Ins/Components/ROTOR.component" \
         "$HOME/Applications/ROTOR.app"; do
    if [ -e "$f" ]; then
        rm -rf "$f"
        echo "  removed  $f"
        removed=1
    fi
done

[ "$removed" = "0" ] && echo "  nothing to remove - ROTOR was not installed for this user."

# Leave nothing half-deleted for the next scan to trip on.
for f in "$HOME/Library/Audio/Plug-Ins/VST3/ROTOR.vst3" \
         "$HOME/Library/Audio/Plug-Ins/Components/ROTOR.component"; do
    [ -e "$f" ] && { echo "FAILED to remove $f"; read -r -p "Press Enter to close."; exit 1; }
done

echo
echo "Done."
read -r -p "Press Enter to close."
