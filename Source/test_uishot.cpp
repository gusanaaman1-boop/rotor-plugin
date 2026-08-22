// Offline UI screenshot tool: builds the processor and editor with no window,
// feeds a synthetic "mix" with known phase problems through processBlock,
// pumps the message loop so the editor's timer runs the analysis, and writes
// PNGs.
//
//     build/RotorUiShot_artefacts/Release/RotorUiShot ui-shots

#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace juce;
using namespace rotor;

namespace
{
void pump (int ms) { MessageManager::getInstance()->runDispatchLoopUntil (ms); }

void save (Component& c, const File& file)
{
    const auto image = c.createComponentSnapshot (c.getLocalBounds(), true);
    file.getParentDirectory().createDirectory();
    file.deleteFile();

    FileOutputStream stream (file);
    if (stream.openedOk())
    {
        PNGImageFormat png;
        png.writeImageToStream (image, stream);
        std::cout << "wrote " << file.getFullPathName() << "\n";
    }
}

enum class Scene { demoMix, healthy, timingLag };

// demoMix: coherent but colliding lows, wide reverb around 2 kHz, moderate highs.
// healthy: a mono-compatible mix — aligned lows, gentle width only up top.
// timingLag: the same healthy lows but the whole right channel runs 25 samples
//            (0.52 ms) late — the classic "recorded through two paths" problem.
void synthesiseScene (Scene scene, AudioBuffer<float>& buffer, double rate,
                      int64& sampleClock, Random& rng)
{
    if (scene != Scene::demoMix)
    {
        const int n = buffer.getNumSamples();
        auto* l = buffer.getWritePointer (0);
        auto* r = buffer.getWritePointer (1);
        const double lag = scene == Scene::timingLag ? 25.0 / rate : 0.0;

        for (int i = 0; i < n; ++i)
        {
            const double t = (double) (sampleClock + i) / rate;
            const double tR = t - lag;
            auto tone = [] (double f, double at)
            { return std::sin (2.0 * MathConstants<double>::pi * f * at); };

            auto voice = [&tone] (double at)
            {
                return 0.4f * (float) tone (55.0, at) + 0.3f * (float) tone (100.0, at)
                     + 0.2f * (float) tone (220.0, at)
                     + 0.15f * (float) (tone (440.0, at) + 0.6 * tone (880.0, at))
                     + 0.08f * (float) tone (3200.0, at);
            };

            // gentle width: mostly shared hiss, a whisper of independence
            const float shared = 0.05f * (rng.nextFloat() * 2.0f - 1.0f);
            const float wl = 0.015f * (rng.nextFloat() * 2.0f - 1.0f);
            const float wr = 0.015f * (rng.nextFloat() * 2.0f - 1.0f);

            l[i] = voice (t) + shared + wl;
            r[i] = voice (tR) + shared + wr;
        }
        sampleClock += n;
        return;
    }
    const int n = buffer.getNumSamples();
    auto* l = buffer.getWritePointer (0);
    auto* r = buffer.getWritePointer (1);

    for (int i = 0; i < n; ++i)
    {
        const double t = (double) (sampleClock + i) / rate;
        auto tone = [t] (double f) { return std::sin (2.0 * MathConstants<double>::pi * f * t); };

        // kick+bass zone: the 65 Hz layer on the right sits ~125 degrees off
        const float low = 0.45f * (float) tone (65.0) + 0.3f * (float) tone (110.0);
        const float lowR = 0.45f * (float) std::sin (2.0 * MathConstants<double>::pi * 65.0 * t + 2.2)
                         + 0.3f * (float) tone (110.0);

        // mids: mono-ish body
        const float mid = 0.18f * (float) (tone (440.0) + 0.6 * tone (880.0));

        // "reverb": independent noise band around 2 kHz (simple filtered noise)
        const float verbL = 0.12f * (rng.nextFloat() * 2.0f - 1.0f) * (float) tone (2000.0 + 300.0 * tone (3.0));
        const float verbR = 0.12f * (rng.nextFloat() * 2.0f - 1.0f) * (float) tone (2100.0 + 300.0 * tone (2.7));

        // highs: correlated hats with a touch of width
        const float hat = 0.05f * (rng.nextFloat() * 2.0f - 1.0f);

        l[i] = low + mid + verbL + hat;
        r[i] = lowR + mid + verbR + hat * 0.8f;
    }
    sampleClock += n;
}

void setParam (RotorProcessor& proc, const char* paramId, float value)
{
    if (auto* p = proc.apvts.getParameter (paramId))
        p->setValueNotifyingHost (p->convertTo0to1 (value));
}

void feedSeconds (RotorProcessor& proc, double rate, double seconds,
                  int64& sampleClock, Random& rng, Scene scene = Scene::demoMix)
{
    AudioBuffer<float> buffer (2, 512);
    MidiBuffer midi;
    const int blocks = (int) (seconds * rate / 512.0);
    for (int b = 0; b < blocks; ++b)
    {
        synthesiseScene (scene, buffer, rate, sampleClock, rng);
        proc.processBlock (buffer, midi);
        if (b % 8 == 0)
            pump (5);   // let the editor timer drain and analyse as a host would
    }
    pump (200);
}

// A fresh processor+editor per scene so nothing leaks between examples.
void shootScene (Scene scene, double rate, const File& outFile, Random& rng)
{
    RotorProcessor proc;
    proc.setPlayConfigDetails (2, 2, rate, 512);
    proc.prepareToPlay (rate, 512);
    std::unique_ptr<AudioProcessorEditor> editor (proc.createEditor());
    editor->setVisible (true);
    pump (200);

    int64 clock = 0;
    feedSeconds (proc, rate, 3.0, clock, rng, scene);
    save (*editor, outFile);
}
} // namespace

int main (int argc, char* argv[])
{
    ScopedJuceInitialiser_GUI juceInit;

    const File outDir = argc > 1 ? File (String (CharPointer_UTF8 (argv[1])))
                                 : File::getCurrentWorkingDirectory().getChildFile ("ui-shots");
    outDir.createDirectory();

    const double rate = 48000.0;
    Random rng (0x526f746f);
    int64 sampleClock = 0;

    RotorProcessor proc;
    proc.setPlayConfigDetails (2, 2, rate, 512);
    proc.prepareToPlay (rate, 512);

    std::unique_ptr<AudioProcessorEditor> editor (proc.createEditor());
    editor->setVisible (true);
    pump (300);

    // 1. no signal yet
    save (*editor, outDir.getChildFile ("01-empty.png"));

    // 2. the fake mix, default settings
    feedSeconds (proc, rate, 3.0, sampleClock, rng);
    save (*editor, outDir.getChildFile ("02-mix.png"));

    // 3. coherence dim on
    setParam (proc, id::cohDim, 1.0f);
    feedSeconds (proc, rate, 0.5, sampleClock, rng);
    save (*editor, outDir.getChildFile ("03-coh-dim.png"));

    // 4. kick+bass group mode, 1/12 octave
    setParam (proc, id::cohDim, 0.0f);
    setParam (proc, id::position, 1.0f);
    setParam (proc, id::bands, 2.0f);
    feedSeconds (proc, rate, 1.5, sampleClock, rng);
    save (*editor, outDir.getChildFile ("04-group-112.png"));
    editor = nullptr;

    // 5 + 6. controlled "known answer" scenes, each on a fresh instance
    shootScene (Scene::healthy, rate, outDir.getChildFile ("05-healthy.png"), rng);
    shootScene (Scene::timingLag, rate, outDir.getChildFile ("06-timing-lag.png"), rng);

    // 9. LOW ZOOM view on the demo mix (65 Hz collision, 110 Hz clean)
    {
        RotorProcessor p;
        p.setPlayConfigDetails (2, 2, rate, 512);
        p.prepareToPlay (rate, 512);
        setParam (p, id::lowZoom, 1.0f);
        std::unique_ptr<AudioProcessorEditor> ed (p.createEditor());
        ed->setVisible (true);
        pump (200);
        int64 clock = 0;
        feedSeconds (p, rate, 3.5, clock, rng, Scene::demoMix);
        save (*ed, outDir.getChildFile ("09-low-zoom.png"));
    }

    return 0;
}
