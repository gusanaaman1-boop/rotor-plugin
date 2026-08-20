# ROTOR

A per-band phase correlation meter (VST3 / AU / Standalone, JUCE).

Put it on the master bus or a kick+bass group. It shows, for every frequency
band, where the mix collapses in mono — and, unlike a plain correlation meter,
what to do about it:

- **60 × 1/6-octave bands** (also 1/3 and 1/12), correlation −1…+1 per band
- **Mono Loss in dB** per band — what the collision actually costs
- **TOP ISSUES** — problems ranked by energy × mono loss × coherence, merged
  into regions, each with a suspect (kick vs bass, verb, widener…) and a
  suggested fix
- **Polarity vs timing diagnosis** — a phase-slope fit over the low band tells
  you whether the fix is a polarity flip or a timing nudge (and by how many ms)
- **MONO HEALTH 0–100** — one number, energy-weighted
- **COHERENCE DIM** — untrustworthy readings (intended width, reverb) fade out
  instead of screaming

Analysis only: audio passes through untouched, zero latency.

## Building

Needs a JUCE checkout at `~/JUCE` (or `./JUCE`) and CMake ≥ 3.22.

```
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target Rotor_All RotorTest -j8
./build/RotorTest_artefacts/Release/RotorTest    # 220 checks
```

macOS validation: `packaging/run-pluginval.sh` (pluginval strictness 10) and
`auval -v aufx Rotr Naam`. Windows is built and tested by
`.github/workflows/windows.yml`: MSVC build, the same 220 checks, then the
installer is run and uninstalled on the runner before anything is uploaded.

Design docs and known limitations: `docs/DESIGN.md`. UI wireframe:
`design/wireframe.html`. Screenshots: `ui-shots/`.

Phase 2 (not yet built): per-band phase rotation with a coherence-gated AUTO.
