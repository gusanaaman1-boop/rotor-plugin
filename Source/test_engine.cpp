// Engine test: synthesises stereo signals with known phase relationships and
// checks correlation, coherence, mono loss, issue ranking, score and the
// polarity/timing diagnosis.
//
//     build/RotorTest_artefacts/Release/RotorTest

#include <JuceHeader.h>
#include "Analysis/CorrelationEngine.h"

using namespace rotor;

namespace
{
int checks = 0, failures = 0;

void expect (bool ok, const juce::String& what)
{
    ++checks;
    if (! ok)
    {
        ++failures;
        std::cout << "FAIL: " << what << "\n";
    }
}

void expectNear (float value, float target, float tol, const juce::String& what)
{
    expect (std::abs (value - target) <= tol,
            what + " (got " + juce::String (value, 3) + ", wanted "
                 + juce::String (target, 3) + " +/- " + juce::String (tol, 3) + ")");
}

constexpr double rate = 48000.0;

// deterministic noise so runs are reproducible
struct Noise
{
    juce::Random rng { 0x526f746f };
    float next() { return rng.nextFloat() * 2.0f - 1.0f; }
};

std::vector<float> sines (double seconds, std::initializer_list<double> freqs, float gain)
{
    std::vector<float> out ((size_t) (seconds * rate), 0.0f);
    for (double f : freqs)
        for (size_t i = 0; i < out.size(); ++i)
            out[i] += gain * (float) std::sin (2.0 * juce::MathConstants<double>::pi
                                               * f * (double) i / rate);
    return out;
}

void feed (CorrelationEngine& e, const std::vector<float>& l, const std::vector<float>& r)
{
    const int block = 512;
    for (size_t pos = 0; pos < l.size(); pos += (size_t) block)
    {
        const int n = (int) std::min ((size_t) block, l.size() - pos);
        e.push (l.data() + pos, r.data() + pos, n);
        e.process();
    }
}

const CorrelationEngine::Band* bandAt (const CorrelationEngine& e, float hz)
{
    for (const auto& b : e.getBands())
        if (hz >= b.f0 && hz < b.f1)
            return &b;
    return nullptr;
}
} // namespace

int main()
{
    juce::ScopedJuceInitialiser_GUI juceInit;

    // ---- 1. identical channels: full correlation, no mono loss ----------------
    {
        CorrelationEngine e;
        e.prepare (rate);
        auto sig = sines (2.5, { 60.0, 220.0, 1000.0, 4000.0 }, 0.2f);
        feed (e, sig, sig);

        for (double f : { 60.0, 220.0, 1000.0, 4000.0 })
        {
            const auto* b = bandAt (e, (float) f);
            expect (b != nullptr && b->active, "band active at " + juce::String (f));
            expectNear (b->corr, 1.0f, 0.02f, "identical: corr at " + juce::String (f));
            expectNear (b->lossDb, 0.0f, 0.2f, "identical: mono loss at " + juce::String (f));
        }
        expect (e.getScore() >= 95, "identical: score high");
        expect (e.getIssues().empty(), "identical: no issues");
        expectNear (e.getWideCorrelation(), 1.0f, 0.02f, "identical: wide corr");
        expect (e.getDiagnosis().type == CorrelationEngine::Diagnosis::ok,
                "identical: diagnosis ok");
    }

    // ---- 2. inverted right: corr -1, polarity diagnosis -----------------------
    {
        CorrelationEngine e;
        e.prepare (rate);
        auto l = sines (2.5, { 60.0, 110.0, 500.0 }, 0.25f);
        auto r = l;
        for (auto& s : r)
            s = -s;
        feed (e, l, r);

        const auto* b = bandAt (e, 60.0f);
        expectNear (b->corr, -1.0f, 0.02f, "inverted: corr at 60");
        expect (b->lossDb < -20.0f, "inverted: massive mono loss");
        expect (e.getScore() < 60, "inverted: score low");
        expect (e.getDiagnosis().type == CorrelationEngine::Diagnosis::polarity,
                "inverted: polarity diagnosis");
        expect (! e.getIssues().empty(), "inverted: issues raised");
        if (! e.getIssues().empty())
        {
            const auto& top = e.getIssues().front();
            expect (juce::String (top.action).contains ("POLARITY"),
                    "inverted: action suggests polarity flip");
        }
    }

    // ---- 3. delayed right: timing diagnosis with the right lag ----------------
    {
        CorrelationEngine e;
        e.prepare (rate);
        const int lag = 20;                      // 20 / 48000 = 0.417 ms
        // 1200 Hz sits at 1/(2*lag): the delay makes that band read as inverted
        auto l = sines (2.5, { 50.0, 80.0, 120.0, 180.0, 1200.0 }, 0.2f);
        std::vector<float> r (l.size(), 0.0f);
        for (size_t i = (size_t) lag; i < l.size(); ++i)
            r[i] = l[i - (size_t) lag];
        feed (e, l, r);

        const auto d = e.getDiagnosis();
        expect (d.type == CorrelationEngine::Diagnosis::timing, "delayed: timing diagnosis");
        expectNear (d.lagMs, 1000.0f * (float) lag / (float) rate, 0.06f,
                    "delayed: lag estimate");
        expect (d.lagMs > 0, "delayed: right lags");

        // the fake inversion at 1200 Hz must NOT be blamed on polarity —
        // the timing diagnosis overrules the per-band guess
        const auto* nulled = bandAt (e, 1200.0f);
        expect (nulled != nullptr && nulled->corr < -0.8f, "delayed: 1200 Hz reads inverted");
        expect (! e.getIssues().empty(), "delayed: nulled band raises an issue");
        for (const auto& is : e.getIssues())
            expect (! juce::String (is.action).contains ("POLARITY"),
                    "delayed: no polarity advice under a timing diagnosis");
    }

    // ---- 4. independent noise: low correlation, low coherence -----------------
    {
        CorrelationEngine e;
        e.prepare (rate);
        Noise n;
        std::vector<float> l ((size_t) (2.5 * rate)), r (l.size());
        for (size_t i = 0; i < l.size(); ++i)
        {
            l[i] = 0.2f * n.next();
            r[i] = 0.2f * n.next();
        }
        feed (e, l, r);

        const auto* b = bandAt (e, 1000.0f);
        expect (std::abs (b->corr) < 0.35f, "noise: corr near zero at 1k");
        expect (b->coh < 0.4f, "noise: coherence low at 1k");
    }

    // ---- 5. silence: no signal, no NaN ----------------------------------------
    {
        CorrelationEngine e;
        e.prepare (rate);
        std::vector<float> z ((size_t) rate, 0.0f);
        feed (e, z, z);

        expect (! e.hasSignal(), "silence: no signal flag");
        expect (e.getIssues().empty(), "silence: no issues");
        for (const auto& b : e.getBands())
        {
            expect (! std::isnan (b.corr) && ! std::isnan (b.coh) && ! std::isnan (b.lossDb),
                    "silence: no NaN");
            expect (! b.active, "silence: bands inactive");
        }
    }

    // ---- 6. ranking: a coherent low collision beats wide highs ----------------
    {
        CorrelationEngine e;
        e.prepare (rate);
        Noise n;
        auto l = sines (2.5, { 70.0 }, 0.5f);            // loud low tone...
        auto r = sines (2.5, { 70.0 }, 0.5f);
        for (auto& s : r)
            s = -s;                                      // ...fully colliding
        for (size_t i = 0; i < l.size(); ++i)            // plus quiet independent hiss
        {
            l[i] += 0.03f * n.next();
            r[i] += 0.03f * n.next();
        }
        feed (e, l, r);

        expect (! e.getIssues().empty(), "ranking: issue found");
        if (! e.getIssues().empty())
        {
            const auto& top = e.getIssues().front();
            expect (top.fc < 110.0f, "ranking: top issue in the lows");
            expect (juce::String (top.suspect).contains ("KICK"),
                    "ranking: low suspect label");
            expect (top.level == 2, "ranking: severe level");
        }

        e.setPosition (CorrelationEngine::Position::lowGroup);
        e.process();
        if (! e.getIssues().empty())
            expect (juce::String (e.getIssues().front().suspect).contains ("KICK"),
                    "ranking: group-mode suspect");
    }

    // ---- 7. mid/side mode runs clean ------------------------------------------
    {
        CorrelationEngine e;
        e.prepare (rate);
        e.setSource (CorrelationEngine::Source::midSide);
        auto sig = sines (1.5, { 100.0, 1000.0 }, 0.2f);
        feed (e, sig, sig);                              // pure mono: side is silent
        for (const auto& b : e.getBands())
            expect (! std::isnan (b.corr) && ! std::isnan (b.coh),
                    "mid/side: no NaN");
    }

    // ---- 8. unison bass: wide LOWS are mono damage, never "intended width" ----
    {
        CorrelationEngine e;
        e.prepare (rate);
        // detuned voices left vs right — the classic unison-spread bass.
        // Same bin, 2 Hz beat: correlation and coherence both collapse.
        auto l = sines (3.0, { 70.0 }, 0.4f);
        auto r = sines (3.0, { 72.0 }, 0.4f);
        feed (e, l, r);

        const auto* b = bandAt (e, 71.0f);
        expect (b != nullptr && b->coh < 0.6f, "unison: coherence low");
        expect (b->lossDb < -1.5f, "unison: real mono loss measured");

        expect (! e.getIssues().empty(), "unison: issue raised despite low coherence");
        if (! e.getIssues().empty())
        {
            const auto& top = e.getIssues().front();
            expect (top.fc < 120.0f, "unison: issue is in the lows");
            expect (! top.intendedWidth, "unison: lows never marked intended width");
            expect (juce::String (top.action).contains ("MONO-IZE"),
                    "unison: advice is to mono-ize / narrow");
            expect (top.level >= 1, "unison: at least CHECK level");
        }
        expect (e.getScore() < 85, "unison: score reflects the damage");
    }

    // ---- 9. LOW ZOOM: the long FFT resolves what the main one blurs -----------
    {
        CorrelationEngine e;
        e.prepare (rate);
        // 45 Hz in phase, 60 Hz inverted — 15 Hz apart, inside the main FFT's
        // ~23 Hz Hann mainlobe but cleanly separated at the long FFT's ~3 Hz bins
        auto s45 = sines (3.0, { 45.0 }, 0.3f);
        auto s60 = sines (3.0, { 60.0 }, 0.3f);
        std::vector<float> l (s45.size()), r (s45.size());
        for (size_t i = 0; i < l.size(); ++i)
        {
            l[i] = s45[i] + s60[i];
            r[i] = s45[i] - s60[i];
        }
        feed (e, l, r);

        const auto& lb = e.getLowBands();
        expect (! lb.empty(), "lowzoom: bands exist");
        const double binHz = rate / (double) CorrelationEngine::lowFftSize;
        if (lb.size() > 2)
            expectNear (lb[2].fc - lb[1].fc, (float) binHz, 0.01f,
                        "lowzoom: one bar per bin");

        const CorrelationEngine::Band* at45 = nullptr;
        const CorrelationEngine::Band* at60 = nullptr;
        for (const auto& b : lb)
        {
            if (std::abs (b.fc - 45.0f) <= (float) binHz * 0.6f) at45 = &b;
            if (std::abs (b.fc - 60.0f) <= (float) binHz * 0.6f) at60 = &b;
        }
        expect (at45 != nullptr && at45->active && at45->corr > 0.8f,
                "lowzoom: 45 Hz reads in phase");
        expect (at60 != nullptr && at60->active && at60->corr < -0.8f,
                "lowzoom: 60 Hz reads inverted");
    }

    // ---- 10. band layout switches ---------------------------------------------
    {
        CorrelationEngine e;
        e.prepare (rate);
        expect ((int) e.getBands().size() == 60, "layout: 1/6 oct default");
        e.setBandsPerOctave (3);
        expect ((int) e.getBands().size() == 30, "layout: 1/3 oct");
        e.setBandsPerOctave (12);
        expect ((int) e.getBands().size() == 120, "layout: 1/12 oct");
    }

    std::cout << checks << " checks, " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}
