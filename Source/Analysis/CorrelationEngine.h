#pragma once

#include <juce_dsp/juce_dsp.h>
#include <vector>

namespace rotor
{
// Pure analysis: per-band L/R correlation, coherence, energy, mono loss,
// ranked issue regions, a mono-health score and a low-band polarity/timing
// diagnosis. Audio thread only calls push(); everything else runs on the
// message thread (or a test harness) through process().
class CorrelationEngine
{
public:
    enum class Source   { stereoLR, midSide };
    enum class Position { master, lowGroup };

    static constexpr int fftOrder = 12;
    static constexpr int fftSize  = 1 << fftOrder; // 4096
    static constexpr int hopSize  = fftSize / 2;

    struct Band
    {
        float f0 = 0, f1 = 0, fc = 0;
        float corr = 0;        // -1 .. +1
        float coh = 0;         // 0 .. 1
        float energy = 0;      // linear, relative (max band == 1)
        float lossDb = 0;      // dB lost in mono (<= 0)
        float hold = 1;        // worst correlation seen recently
        bool  active = false;  // false while the band is essentially silent
    };

    struct Issue
    {
        float f0 = 0, f1 = 0, fc = 0;
        float lossDb = 0;      // positive dB lost at the worst band
        float severity = 0;
        int   level = 0;       // 0 minor, 1 check, 2 severe
        bool  intendedWidth = false;
        const char* suspect = "";
        const char* action = "";
    };

    struct Diagnosis
    {
        enum Type { silent, ok, polarity, timing } type = silent;
        float lagMs = 0;       // valid for timing; positive = right lags left
    };

    CorrelationEngine();

    // Stores the rate and resets. All buffers are allocated once in the
    // constructor so a prepare() racing the audio thread can never reallocate
    // memory under push().
    void prepare (double sampleRate);
    void reset();

    // Audio thread. Channels are raw L/R; the M/S transform happens inside.
    void push (const float* left, const float* right, int numSamples) noexcept;

    // Message thread. Setters force the next process() to refresh the panel
    // immediately instead of waiting out the ~0.5 s throttle.
    void setSource (Source s)            { if (source != s) panelHold = 0; source = s; }
    void setPosition (Position p)        { if (position != p) panelHold = 0; position = p; }
    void setBandsPerOctave (int bpo);    // 3, 6 or 12
    void setAveraging (bool slow)        { averaging = slow; }
    void setHoldEnabled (bool on);
    void process();                      // drain fifo, run due FFTs, refresh outputs

    const std::vector<Band>& getBands() const  { return bands; }
    const std::vector<Issue>& getIssues() const { return issues; }
    Diagnosis getDiagnosis() const   { return diagnosis; }
    float getWideCorrelation() const { return wideCorr; }
    float getLowCorrelation() const  { return lowCorr; }
    int   getScore() const           { return score; }
    bool  hasSignal() const          { return signalSeen; }

    static const char* suspectFor (float fc, Position pos) noexcept;

private:
    void rebuildBands();
    void runFft();
    void refreshOutputs();

    double sr = 48000.0;
    Source source = Source::stereoLR;
    Position position = Position::master;
    int bandsPerOctave = 6;
    bool averaging = true;
    bool holdEnabled = true;

    juce::dsp::FFT fft { fftOrder };
    std::vector<float> window;

    // audio -> analysis handoff
    juce::AbstractFifo fifo { 1 << 16 };
    std::vector<float> fifoL, fifoR;

    // rolling input for overlapped FFTs
    std::vector<float> ringL, ringR;
    int ringPos = 0;
    juce::int64 totalIn = 0, nextFftAt = 0;

    std::vector<float> fftL, fftR; // 2 * fftSize scratch each

    // per-bin smoothed spectra
    std::vector<float> sxx, syy, sxyRe, sxyIm;

    int panelHold = 0;   // process() calls until the next panel refresh

    std::vector<Band> bands;
    std::vector<std::pair<int, int>> bandBins; // [first, last] bin per band
    std::vector<Issue> issues;
    Diagnosis diagnosis;
    float wideCorr = 0, lowCorr = 0;
    int score = 100;
    bool signalSeen = false;
};
} // namespace rotor
