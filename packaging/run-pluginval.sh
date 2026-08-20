#!/usr/bin/env bash
#
# Runs pluginval against the INSTALLED VST3 and Audio Unit.
#
#   packaging/run-pluginval.sh
#
# pluginval is the industry's own validator (Tracktion, free, open source). It
# tests things the in-house suite deliberately does not: parameter fuzzing, bus
# layout negotiation, state restore from random data, editor open/close under
# load. Strictness 10 is the maximum and is what this ships against.

set -euo pipefail

PV="${PLUGINVAL:-}"
if [ -z "$PV" ]; then
    for c in "/Applications/pluginval.app/Contents/MacOS/pluginval" \
             "$HOME/Applications/pluginval.app/Contents/MacOS/pluginval" \
             "$(command -v pluginval || true)"; do
        [ -n "$c" ] && [ -x "$c" ] && PV="$c" && break
    done
fi

if [ -z "$PV" ]; then
    echo "pluginval not found."
    echo
    echo "  Download the free build from"
    echo "    https://github.com/Tracktion/pluginval/releases/latest"
    echo "  unzip into ~/Applications and re-run."
    exit 1
fi

echo "Using $PV"
for plugin in "$HOME/Library/Audio/Plug-Ins/VST3/ROTOR.vst3" \
              "$HOME/Library/Audio/Plug-Ins/Components/ROTOR.component"; do
    echo
    echo "=== $plugin ==="
    "$PV" --strictness-level 10 --validate "$plugin"
done

echo
echo "pluginval: all formats passed at strictness 10."
