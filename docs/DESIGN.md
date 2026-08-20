# ROTOR — per-band phase correlation meter

**Status:** v0.1 BUILT + VALIDATED on mac 2026-08-20 — 217 engine checks green,
auval PASS, pluginval strictness 10 PASS (VST3 + AU). Awaiting real-mix
validation in Cubase. Wireframe: `design/wireframe.html`.
**Family:** Naaman plugin line. Accent color: electric azure `#3fa9ff` (unused in family).
**Roadmap:** Phase 2 adds per-band phase rotation (0–360°) with coherence-gated AUTO — header shows a disabled `⟳ ROTATE · PHASE 2` tab as a placeholder.

## Concept

A SuperVision-Multicorrelation-style analyzer: L/R phase correlation per frequency band,
plus the two things Cubase does not show — **coherence** (how trustworthy the correlation
reading is per band) and a dedicated **low-band (<200 Hz) readout** where mono
compatibility matters most.

v0.1 is analysis-only: audio passes through untouched, zero latency on the audio path
(analysis runs on a tap into a FIFO; only the display lags).

## Format & targets

- VST3 + AU, JUCE (same stack as the rest of the family). Stereo in/out only.
- Primary host: Cubase 15 / Windows; developed and validated on macOS first.
- pluginval + auval must pass before any release talk.

## DSP (analysis)

- FFT 4096, Hann, 50% overlap (hop 2048). At 48 kHz → ~11.7 Hz bin spacing.
  - Low bands (20–40 Hz) span <2 bins at 4096; acceptable for v0.1, revisit with
    a dual-resolution FFT (16384 for <200 Hz) if the low bars look quantized.
- Per bin, exponentially averaged cross/auto spectra (time constant ~500 ms when AVG on,
  ~120 ms when off):
  - `Sxx += |L|²`, `Syy += |R|²`, `Sxy += L·conj(R)` (complex)
- Per band b (sum over bins in band):
  - **correlation** `= Re(ΣSxy) / sqrt(ΣSxx · ΣSyy)` → [-1, +1]
  - **coherence** `= |ΣSxy|² / (ΣSxx · ΣSyy)` → [0, 1]
- Bands: 1/6-octave, 20 Hz → 20 kHz, 60 bands (matches SuperVision density).
  BANDS dropdown also offers 1/3 oct (30) and 1/12 oct (120).
- Wideband + low (<200 Hz) meters: same formula over the full / low bin range,
  energy-weighted (they fall out of the band sums for free).
- Silence guard: bands below −90 dBFS energy hold their last value dimmed, never NaN.
- SOURCE toggle: STEREO L/R (default) or MID/SIDE (correlation of M vs S — shows
  where width actually lives).

## Actionable layer ("boom") — v0.1, pure analysis

Placement assumption: the plugin sits on the **master** or a **kick+bass group**.
No sidechain input, ever — decided 2026-08-20.

1. **Mono Loss (dB)** — per band, `10·log10((1+corr)/2)` for the equal-energy case
   (real engine uses the actual L/R energies). Shown in the hover readout, the
   WORST MONO LOSS header readout, and the issues panel. Turns abstract correlation
   into "you lose X dB in mono".
2. **TOP ISSUES panel** — severity per band = `energy × monoLoss × (0.3+0.7·coherence)`;
   adjacent flagged bands are **merged into one issue region** (one problem ≠ six bars).
   Top 3 regions shown with severity tag (SEVERE/CHECK/MINOR), a **suspect label**
   (heuristic by frequency range — worded as a suspect, not a verdict) and a
   **suggested fix** (flip polarity / nudge timing / mono-ize / leave it).
   Low-coherence regions get "LIKELY INTENDED WIDTH — LEAVE IT".
3. **POSITION dropdown (MASTER / KICK+BASS GROUP)** — tunes the suspect labels and
   severity weighting: group mode assumes only kick/bass/sub content and flags
   spill above ~300 Hz as "HP this?".
4. **Polarity-vs-timing diagnosis** — from the phase slope across the low bins:
   flat ~180° offset → "flip polarity ø"; linear slope → "time offset, R lags X ms —
   nudge, don't flip". Tells the user *which* fix, not just where.
5. **MONO HEALTH score (0–100)** — energy-weighted mono loss folded into one number;
   green ≥85, amber 60–84, red <60, with a one-line caption.
6. **HOLD (peak hold)** — per-band worst-correlation marker with ~6 s release, so a
   momentary kick-hit cancellation doesn't vanish between hits. Critical for
   kick+bass group use where collisions are transient.

Panel refreshes ~0.7 s (slower than the bars) so the text is readable.

## UI (wireframe spec)

Fixed 1180 px wide, family dark theme (`#0a0d12` bg, mono font, letter-spaced labels).

- **Header:** brand ROTOR · SOURCE dropdown · BANDS dropdown · AVG / FREEZE /
  COHERENCE DIM toggles · disabled ROTATE (Phase 2) tab.
- **Readout row:** WIDE, LOW <200 Hz, MIN BAND (worst correlation + its frequency),
  hover readout (band range, corr, coherence).
- **Main graph (430 px):** bars from the zero line — up = positive (azure gradient),
  down = negative (red gradient). Scale +1 … −1 right side, log frequency axis
  50 Hz … 20 kHz bottom. COHERENCE DIM mode fades bars by coherence so untrustworthy
  readings (wide reverb) stop screaming for attention.
- **Bottom strip:** two horizontal wideband meters (WIDE, LOW) with center-zero fill.
- **Ballistics:** display value eases toward measured value; AVG on = slow (~0.06/frame),
  off = fast (~0.35/frame). FREEZE stops updates, keeps last frame.

## Known limitations (v0.1 — revisit during real-mix validation)

- **Score calibration.** `100 − 22 × weighted loss` is verified at the extremes
  (identical → ~100, inverted → <60) but tuned on synthetic tones; a real mix with
  one honest low-end collision can read harsher than it sounds. Judge against real
  Cubase sessions before trusting the number, adjust the multiplier/curve there.
- **Low-band resolution.** At FFT 4096/48 k the 20–40 Hz bands span under two bins,
  and 1/12-oct lows share bins. Fix if the low bars look quantized: a second,
  longer FFT (16384) for <200 Hz only.
- **Analysis runs only while the editor is open** (the editor timer drives
  `process()`). Zero CPU when closed — by design — but after opening the editor it
  needs ~a second of playback to fill. HOLD release is per-refresh (30 Hz), so it
  pauses while the editor is closed.
- **Standalone shows NO SIGNAL until an input device is granted/selected**
  (same trap as DIGIMETER).
- **Windows build not yet attempted** (primary target is Cubase 15/Win). Needs the
  public-repo CI route; local mac build is universal (arm64 + x86_64).

## Explicitly out of scope for v0.1

- Any audio modification (rotation, correction, M/S processing).
- Presets, resizing, oversampling, offline analysis.

## Phase 2 (agreed direction, not yet designed)

Per-band phase rotation 0–360° applied to one channel (or S), with an AUTO that aligns
only bands where coherence is high (real collisions) and leaves wide/decorrelated
content alone. Implementation candidates: FFT overlap-add rotation vs. all-pass chains —
decide after v0.1 ships and we can hear the analyzer against real mixes.
