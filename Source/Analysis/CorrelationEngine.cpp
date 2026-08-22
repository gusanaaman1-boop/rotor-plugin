#include "CorrelationEngine.h"

#include <array>

namespace rotor
{
namespace
{
constexpr float fMin = 20.0f, fMax = 20000.0f;
constexpr float silenceFloor = 1.0e-10f;   // per-band smoothed power below this = silent
constexpr float sevMinor = 0.5f, sevCheck = 0.9f, sevSevere = 2.2f;

float monoLossDbFor (float pxx, float pyy, float re) noexcept
{
    // mono = (L+R)/2 against the average per-channel power
    const float mono = pxx + pyy + 2.0f * re;
    const float ref  = 2.0f * (pxx + pyy);
    if (ref <= 0.0f)
        return 0.0f;
    return 10.0f * std::log10 (juce::jlimit (1.0e-4f, 1.0f, mono / ref));
}
} // namespace

CorrelationEngine::CorrelationEngine()
{
    window.resize ((size_t) fftSize);
    juce::dsp::WindowingFunction<float>::fillWindowingTables (
        window.data(), (size_t) fftSize,
        juce::dsp::WindowingFunction<float>::hann, false);
    lowWindow.resize ((size_t) lowFftSize);
    juce::dsp::WindowingFunction<float>::fillWindowingTables (
        lowWindow.data(), (size_t) lowFftSize,
        juce::dsp::WindowingFunction<float>::hann, false);

    fifoL.assign ((size_t) fifo.getTotalSize(), 0.0f);
    fifoR.assign ((size_t) fifo.getTotalSize(), 0.0f);
    ringL.assign ((size_t) lowFftSize, 0.0f);
    ringR.assign ((size_t) lowFftSize, 0.0f);
    fftL.assign ((size_t) fftSize * 2, 0.0f);
    fftR.assign ((size_t) fftSize * 2, 0.0f);
    lowFftL.assign ((size_t) lowFftSize * 2, 0.0f);
    lowFftR.assign ((size_t) lowFftSize * 2, 0.0f);
    sxx.assign ((size_t) fftSize / 2, 0.0f);
    syy.assign ((size_t) fftSize / 2, 0.0f);
    sxyRe.assign ((size_t) fftSize / 2, 0.0f);
    sxyIm.assign ((size_t) fftSize / 2, 0.0f);
    // only bins up to ~300 Hz are ever read from the long FFT
    const size_t lowBins = 512;
    lxx.assign (lowBins, 0.0f);
    lyy.assign (lowBins, 0.0f);
    lxyRe.assign (lowBins, 0.0f);
    lxyIm.assign (lowBins, 0.0f);

    rebuildBands();
}

void CorrelationEngine::prepare (double sampleRate)
{
    sr = sampleRate;
    reset();
}

void CorrelationEngine::reset()
{
    fifo.reset();
    std::fill (ringL.begin(), ringL.end(), 0.0f);
    std::fill (ringR.begin(), ringR.end(), 0.0f);
    std::fill (sxx.begin(), sxx.end(), 0.0f);
    std::fill (syy.begin(), syy.end(), 0.0f);
    std::fill (sxyRe.begin(), sxyRe.end(), 0.0f);
    std::fill (sxyIm.begin(), sxyIm.end(), 0.0f);
    std::fill (lxx.begin(), lxx.end(), 0.0f);
    std::fill (lyy.begin(), lyy.end(), 0.0f);
    std::fill (lxyRe.begin(), lxyRe.end(), 0.0f);
    std::fill (lxyIm.begin(), lxyIm.end(), 0.0f);
    lowBands.clear();
    ringPos = 0;
    totalIn = 0;
    nextFftAt = fftSize;
    nextLowFftAt = lowFftSize;
    panelHold = 0;
    signalSeen = false;
    issues.clear();
    diagnosis = {};
    wideCorr = lowCorr = 0;
    score = 100;
    rebuildBands();
}

void CorrelationEngine::setBandsPerOctave (int bpo)
{
    if (bpo != bandsPerOctave && (bpo == 3 || bpo == 6 || bpo == 12))
    {
        bandsPerOctave = bpo;
        panelHold = 0;
        rebuildBands();
    }
}

void CorrelationEngine::setHoldEnabled (bool on)
{
    if (on && ! holdEnabled)
        for (auto& b : bands)
            b.hold = b.corr;
    holdEnabled = on;
}

void CorrelationEngine::rebuildBands()
{
    const int numBands = (int) std::round (
        (float) bandsPerOctave * std::log2 (fMax / fMin));

    bands.assign ((size_t) numBands, {});
    bandBins.assign ((size_t) numBands, { 0, 0 });

    const int numBins = fftSize / 2;
    const double binHz = sr / (double) fftSize;

    for (int i = 0; i < numBands; ++i)
    {
        auto& b = bands[(size_t) i];
        b.f0 = fMin * std::pow (fMax / fMin, (float) i / (float) numBands);
        b.f1 = fMin * std::pow (fMax / fMin, (float) (i + 1) / (float) numBands);
        b.fc = std::sqrt (b.f0 * b.f1);
        b.hold = 1.0f;

        int first = (int) std::ceil (b.f0 / binHz);
        int last  = (int) std::floor (b.f1 / binHz);
        // narrow low bands can fall between bins — take the nearest one
        if (last < first)
            first = last = juce::jlimit (1, numBins - 1,
                                         (int) std::round (b.fc / binHz));
        bandBins[(size_t) i] = { juce::jlimit (1, numBins - 1, first),
                                 juce::jlimit (1, numBins - 1, last) };
    }
}

void CorrelationEngine::push (const float* left, const float* right, int numSamples) noexcept
{
    int start1, size1, start2, size2;
    fifo.prepareToWrite (numSamples, start1, size1, start2, size2);
    if (size1 > 0)
    {
        std::memcpy (fifoL.data() + start1, left, (size_t) size1 * sizeof (float));
        std::memcpy (fifoR.data() + start1, right, (size_t) size1 * sizeof (float));
    }
    if (size2 > 0)
    {
        std::memcpy (fifoL.data() + start2, left + size1, (size_t) size2 * sizeof (float));
        std::memcpy (fifoR.data() + start2, right + size1, (size_t) size2 * sizeof (float));
    }
    fifo.finishedWrite (size1 + size2);
}

void CorrelationEngine::process()
{
    int start1, size1, start2, size2;
    fifo.prepareToRead (fifo.getNumReady(), start1, size1, start2, size2);

    auto consume = [this] (int start, int size)
    {
        for (int i = 0; i < size; ++i)
        {
            ringL[(size_t) ringPos] = fifoL[(size_t) (start + i)];
            ringR[(size_t) ringPos] = fifoR[(size_t) (start + i)];
            ringPos = (ringPos + 1) % lowFftSize;
            ++totalIn;
            if (totalIn >= nextFftAt)
            {
                runFft();
                nextFftAt += hopSize;
            }
            if (totalIn >= nextLowFftAt)
            {
                runLowFft();
                nextLowFftAt += lowHopSize;
            }
        }
    };
    consume (start1, size1);
    consume (start2, size2);
    fifo.finishedRead (size1 + size2);

    refreshOutputs();
}

void CorrelationEngine::runFft()
{
    // unroll the LAST fftSize samples of the (longer) ring, window, transform
    const bool ms = source == Source::midSide;
    const int startIdx = (ringPos + lowFftSize - fftSize) % lowFftSize;
    for (int i = 0; i < fftSize; ++i)
    {
        const int idx = (startIdx + i) % lowFftSize;
        float a = ringL[(size_t) idx];
        float b = ringR[(size_t) idx];
        if (ms)
        {
            const float m = 0.5f * (a + b), s = 0.5f * (a - b);
            a = m; b = s;
        }
        fftL[(size_t) i] = a * window[(size_t) i];
        fftR[(size_t) i] = b * window[(size_t) i];
    }
    std::fill (fftL.begin() + fftSize, fftL.end(), 0.0f);
    std::fill (fftR.begin() + fftSize, fftR.end(), 0.0f);

    fft.performRealOnlyForwardTransform (fftL.data(), true);
    fft.performRealOnlyForwardTransform (fftR.data(), true);

    // exponential averaging in FFT frames: AVG on = 500 ms, off = 120 ms
    const float frameRate = (float) (sr / (double) hopSize);
    const float tau = averaging ? 0.5f : 0.12f;
    const float alpha = 1.0f - std::exp (-1.0f / (tau * frameRate));

    for (int k = 1; k < fftSize / 2; ++k)
    {
        const float lr = fftL[(size_t) (2 * k)],     li = fftL[(size_t) (2 * k + 1)];
        const float rr = fftR[(size_t) (2 * k)],     ri = fftR[(size_t) (2 * k + 1)];
        const float pxx = lr * lr + li * li;
        const float pyy = rr * rr + ri * ri;
        const float re  = lr * rr + li * ri;   // Re(L * conj(R))
        const float im  = li * rr - lr * ri;   // Im(L * conj(R))
        const size_t i = (size_t) k;
        sxx[i]   += alpha * (pxx - sxx[i]);
        syy[i]   += alpha * (pyy - syy[i]);
        sxyRe[i] += alpha * (re - sxyRe[i]);
        sxyIm[i] += alpha * (im - sxyIm[i]);
    }
}

void CorrelationEngine::runLowFft()
{
    const bool ms = source == Source::midSide;
    for (int i = 0; i < lowFftSize; ++i)
    {
        const int idx = (ringPos + i) % lowFftSize;
        float a = ringL[(size_t) idx];
        float b = ringR[(size_t) idx];
        if (ms)
        {
            const float m = 0.5f * (a + b), s = 0.5f * (a - b);
            a = m; b = s;
        }
        lowFftL[(size_t) i] = a * lowWindow[(size_t) i];
        lowFftR[(size_t) i] = b * lowWindow[(size_t) i];
    }
    std::fill (lowFftL.begin() + lowFftSize, lowFftL.end(), 0.0f);
    std::fill (lowFftR.begin() + lowFftSize, lowFftR.end(), 0.0f);

    lowFft.performRealOnlyForwardTransform (lowFftL.data(), true);
    lowFft.performRealOnlyForwardTransform (lowFftR.data(), true);

    const float frameRate = (float) (sr / (double) lowHopSize);
    const float tau = averaging ? 0.5f : 0.12f;
    const float alpha = 1.0f - std::exp (-1.0f / (tau * frameRate));

    const int maxBin = juce::jmin ((int) lxx.size(), lowFftSize / 2);
    for (int k = 1; k < maxBin; ++k)
    {
        const float lr = lowFftL[(size_t) (2 * k)], li = lowFftL[(size_t) (2 * k + 1)];
        const float rr = lowFftR[(size_t) (2 * k)], ri = lowFftR[(size_t) (2 * k + 1)];
        const size_t i = (size_t) k;
        lxx[i]   += alpha * (lr * lr + li * li - lxx[i]);
        lyy[i]   += alpha * (rr * rr + ri * ri - lyy[i]);
        lxyRe[i] += alpha * (lr * rr + li * ri - lxyRe[i]);
        lxyIm[i] += alpha * (li * rr - lr * ri - lxyIm[i]);
    }
}

void CorrelationEngine::refreshOutputs()
{
    // ---- per-band state -------------------------------------------------------
    // first pass: raw band power, so the activity threshold can be relative
    float maxEnergy = 0.0f;
    std::vector<std::array<float, 4>> sums (bands.size());
    for (size_t bi = 0; bi < bands.size(); ++bi)
    {
        auto [first, last] = bandBins[bi];
        float pxx = 0, pyy = 0, re = 0, im = 0;
        for (int k = first; k <= last; ++k)
        {
            pxx += sxx[(size_t) k];
            pyy += syy[(size_t) k];
            re  += sxyRe[(size_t) k];
            im  += sxyIm[(size_t) k];
        }
        sums[bi] = { pxx, pyy, re, im };
        maxEnergy = std::max (maxEnergy, pxx + pyy);
    }

    // a band counts as silent below -50 dB relative to the loudest band —
    // keeps window leakage skirts from reading as full-scale correlation
    const float activeFloor = std::max (silenceFloor, maxEnergy * 1.0e-5f);

    for (size_t bi = 0; bi < bands.size(); ++bi)
    {
        const auto [pxx, pyy, re, im] = sums[bi];
        auto& b = bands[bi];
        const float denom = std::sqrt (pxx * pyy);
        b.active = pxx + pyy > activeFloor;
        if (b.active)
        {
            b.corr = denom > 0.0f ? juce::jlimit (-1.0f, 1.0f, re / denom) : 0.0f;
            b.coh  = pxx * pyy > 0.0f
                       ? juce::jlimit (0.0f, 1.0f, (re * re + im * im) / (pxx * pyy))
                       : 0.0f;
            b.lossDb = monoLossDbFor (pxx, pyy, re);
        }
        b.energy = pxx + pyy;

        if (holdEnabled && b.active)
        {
            const float releasePerRefresh = 0.011f;    // ~ full range in 6 s at 30 Hz
            b.hold = std::min (b.hold + releasePerRefresh, b.corr);
            b.hold = std::min (b.hold, b.corr);
        }
        else
            b.hold = b.corr;
    }

    if (maxEnergy > 0.0f)
        for (auto& b : bands)
            b.energy /= maxEnergy;

    signalSeen = maxEnergy > silenceFloor;

    // ---- LOW ZOOM bars: one per long-FFT bin, 20..120 Hz ----------------------
    {
        const double binHz = sr / (double) lowFftSize;
        const int kMin = juce::jmax (1, (int) std::round (lowViewMin / binHz));
        const int kMax = juce::jmin ((int) lxx.size() - 1,
                                     (int) std::round (lowViewMax / binHz));
        const size_t n = (size_t) juce::jmax (0, kMax - kMin + 1);
        if (lowBands.size() != n)
        {
            lowBands.assign (n, {});
            for (auto& b : lowBands)
                b.hold = 1.0f;
        }

        float maxLowE = 0.0f;
        for (size_t i = 0; i < n; ++i)
            maxLowE = std::max (maxLowE, lxx[(size_t) kMin + i] + lyy[(size_t) kMin + i]);
        const float lowFloor = std::max (silenceFloor, maxLowE * 1.0e-5f);

        for (size_t i = 0; i < n; ++i)
        {
            const size_t k = (size_t) kMin + i;
            auto& b = lowBands[i];
            b.f0 = (float) (((double) k - 0.5) * binHz);
            b.f1 = (float) (((double) k + 0.5) * binHz);
            b.fc = (float) ((double) k * binHz);
            const float pxx = lxx[k], pyy = lyy[k], re = lxyRe[k], im = lxyIm[k];
            b.energy = maxLowE > 0.0f ? (pxx + pyy) / maxLowE : 0.0f;
            b.active = pxx + pyy > lowFloor;
            if (b.active)
            {
                const float denom = std::sqrt (pxx * pyy);
                b.corr = denom > 0.0f ? juce::jlimit (-1.0f, 1.0f, re / denom) : 0.0f;
                b.coh  = pxx * pyy > 0.0f
                           ? juce::jlimit (0.0f, 1.0f, (re * re + im * im) / (pxx * pyy))
                           : 0.0f;
                b.lossDb = monoLossDbFor (pxx, pyy, re);
            }
            if (holdEnabled && b.active)
            {
                b.hold = std::min (b.hold + 0.011f, b.corr);
                b.hold = std::min (b.hold, b.corr);
            }
            else
                b.hold = b.corr;
        }
    }

    // ---- wide + low correlation (energy-weighted over bins) -------------------
    auto corrOver = [this] (float lo, float hi)
    {
        const double binHz = sr / (double) fftSize;
        const int first = juce::jlimit (1, fftSize / 2 - 1, (int) std::ceil (lo / binHz));
        const int last  = juce::jlimit (1, fftSize / 2 - 1, (int) std::floor (hi / binHz));
        float pxx = 0, pyy = 0, re = 0;
        for (int k = first; k <= last; ++k)
        {
            pxx += sxx[(size_t) k];
            pyy += syy[(size_t) k];
            re  += sxyRe[(size_t) k];
        }
        const float denom = std::sqrt (pxx * pyy);
        return denom > 0.0f ? juce::jlimit (-1.0f, 1.0f, re / denom) : 0.0f;
    };
    wideCorr = corrOver (fMin, fMax);
    lowCorr  = corrOver (fMin, 200.0f);

    // The panel (diagnosis, issues, score) refreshes ~2x/s, not every tick:
    // a ranking that reshuffles 30 times a second reads as flicker, and the
    // numbers were never meaningful at that rate anyway. The bars above still
    // update on every call.
    if (--panelHold > 0)
        return;
    panelHold = 15;

    // ---- low-band diagnosis: polarity vs time offset --------------------------
    // Computed before the issue cards so a detected global time offset can
    // overrule the per-band "flip polarity" guess: a lag makes single bands
    // look inverted (cos goes negative around 1/(2*lag)) when the real fix
    // is a nudge.
    // Weighted straight-line fit of the cross-spectrum phase over 30..250 Hz.
    // phase(f) = a + b*f ; b = 2*pi*tau where positive tau means R lags L.
    diagnosis = {};
    {
        const double binHz = sr / (double) fftSize;
        const int first = juce::jlimit (1, fftSize / 2 - 1, (int) std::ceil (30.0 / binHz));
        const int last  = juce::jlimit (1, fftSize / 2 - 1, (int) std::floor (250.0 / binHz));

        double sw = 0, swx = 0, swy = 0, swxx = 0, swxy = 0, swyy = 0, swAnti = 0;
        float prevPhase = 0;
        bool started = false;
        for (int k = first; k <= last; ++k)
        {
            const size_t i = (size_t) k;
            const float pxx = sxx[i], pyy = syy[i];
            if (pxx * pyy <= 0.0f)
                continue;
            const float coh = (sxyRe[i] * sxyRe[i] + sxyIm[i] * sxyIm[i]) / (pxx * pyy);
            if (coh < 0.5f || pxx + pyy < silenceFloor)
                continue;

            float phase = std::atan2 (sxyIm[i], sxyRe[i]);
            if (started)   // unwrap against the previous accepted bin
                while (phase - prevPhase > juce::MathConstants<float>::pi)  phase -= juce::MathConstants<float>::twoPi;
            while (started && prevPhase - phase > juce::MathConstants<float>::pi) phase += juce::MathConstants<float>::twoPi;
            prevPhase = phase;
            started = true;

            const double w = (double) ((pxx + pyy) * coh);
            const double f = (double) k * binHz;
            sw += w; swx += w * f; swy += w * phase;
            swxx += w * f * f; swxy += w * f * phase;
            swyy += w * phase * phase;
            if (sxyRe[i] < 0.0f)
                swAnti += w;
        }

        if (sw > 0 && (sw * swxx - swx * swx) > 1.0e-9)
        {
            const double slope = (sw * swxy - swx * swy) / (sw * swxx - swx * swx);
            const double intercept = (swy - slope * swx) / sw;
            const double tauMs = slope / juce::MathConstants<double>::twoPi * 1000.0;
            double a = std::fmod (intercept, (double) juce::MathConstants<float>::twoPi);
            if (a > juce::MathConstants<double>::pi)  a -= 2.0 * juce::MathConstants<double>::pi;
            if (a < -juce::MathConstants<double>::pi) a += 2.0 * juce::MathConstants<double>::pi;

            // fit residual: a straight line only describes a *single* offset.
            // When aligned and inverted layers coexist the fit is meaningless —
            // fall back to whichever condition carries most of the energy.
            const double res2 = std::max (0.0,
                (swyy - 2.0 * intercept * swy - 2.0 * slope * swxy
                 + intercept * intercept * sw + 2.0 * intercept * slope * swx
                 + slope * slope * swxx) / sw);
            const bool fitTrustworthy = std::sqrt (res2) < 0.8;

            if (! fitTrustworthy)
                diagnosis.type = swAnti / sw > 0.5 ? Diagnosis::polarity : Diagnosis::ok;
            else if (std::abs (a) > 2.5)
                diagnosis.type = Diagnosis::polarity;
            else if (std::abs (tauMs) > 0.05 && std::abs (tauMs) < 5.0)
            {
                diagnosis.type = Diagnosis::timing;
                diagnosis.lagMs = (float) tauMs;
            }
            else
                diagnosis.type = Diagnosis::ok;
        }
    }

    // Coherence discounts a reading only ABOVE the low band. Below ~300 Hz,
    // decorrelation (unison bass, wide 808s) is not "intended width to leave
    // alone" — it is exactly the mono damage this plug-in exists to flag.
    auto cohWeight = [] (const Band& b)
    { return b.fc < 300.0f ? 1.0f : 0.3f + 0.7f * b.coh; };

    // ---- issues: severity, then merge adjacent flagged bands ------------------
    issues.clear();
    struct Cluster { size_t first, last, worst; float sev; };
    std::vector<Cluster> clusters;
    std::vector<float> sev (bands.size(), 0.0f);

    for (size_t i = 0; i < bands.size(); ++i)
    {
        const auto& b = bands[i];
        if (! b.active)
            continue;
        sev[i] = b.energy * (-b.lossDb) * cohWeight (b);
        if (sev[i] > sevMinor)
        {
            if (! clusters.empty() && clusters.back().last == i - 1)
            {
                auto& c = clusters.back();
                c.last = i;
                if (sev[i] > c.sev) { c.sev = sev[i]; c.worst = i; }
            }
            else
                clusters.push_back ({ i, i, i, sev[i] });
        }
    }
    std::sort (clusters.begin(), clusters.end(),
               [] (const Cluster& a, const Cluster& b) { return a.sev > b.sev; });

    for (size_t c = 0; c < clusters.size() && issues.size() < 3; ++c)
    {
        const auto& cl = clusters[c];
        const auto& wb = bands[cl.worst];
        Issue is;
        is.f0 = bands[cl.first].f0;
        is.f1 = bands[cl.last].f1;
        is.fc = wb.fc;
        is.lossDb = -wb.lossDb;
        is.severity = cl.sev;
        is.level = cl.sev > sevSevere ? 2 : (cl.sev > sevCheck ? 1 : 0);
        is.intendedWidth = wb.coh < 0.55f && wb.fc >= 300.0f;
        is.suspect = suspectFor (wb.fc, position);
        if (is.intendedWidth)
            is.action = "LIKELY INTENDED WIDTH - LEAVE IT";
        else if (wb.coh < 0.55f)   // wide LOWS: unison bass, wide 808 — real mono damage
            is.action = "FIX: MONO-IZE THE LOWS / NARROW UNISON";
        else if (diagnosis.type == Diagnosis::timing)
            is.action = "FIX: NUDGE TIMING - SEE DIAGNOSIS";   // a lag fakes per-band inversions
        else if (wb.corr < -0.6f)
            is.action = "FIX: FLIP POLARITY";
        else if (wb.fc < 300.0f)
            is.action = "FIX: NUDGE TIMING / MONO-IZE";
        else
            is.action = "FIX: CHECK LAYER PHASE";
        issues.push_back (is);
    }

    // ---- health score ---------------------------------------------------------
    float totE = 0, wLoss = 0;
    for (size_t i = 0; i < bands.size(); ++i)
    {
        const auto& b = bands[i];
        if (! b.active)
            continue;
        totE += b.energy;
        wLoss += b.energy * (-b.lossDb) * cohWeight (b);
    }
    score = totE > 0.0f
              ? juce::jlimit (0, 100, (int) std::round (100.0f - 22.0f * wLoss / totE))
              : 100;

}

const char* CorrelationEngine::suspectFor (float fc, Position pos) noexcept
{
    if (pos == Position::lowGroup)
    {
        if (fc < 45)   return "SUB / 808 TAIL";
        if (fc < 110)  return "KICK vs BASS";
        if (fc < 300)  return "BASS BODY vs KICK KNOCK";
        return "GROUP SPILL (HP THIS?)";
    }
    if (fc < 45)    return "SUB / 808";
    if (fc < 110)   return "KICK vs BASS";
    if (fc < 300)   return "BASS BODY / SNARE BODY";
    if (fc < 900)   return "GUITARS / SYNTH BODY";
    if (fc < 4500)  return "VOCAL / LEADS / VERB";
    return "HATS / AIR / WIDENER";
}
} // namespace rotor
