// Real-example player: loops one or more WAVs through the real RotorProcessor
// in real time — several files are summed like layers in a project — with the
// real editor open in a window on screen and the processed (untouched) audio
// playing through the default output device. Writes UI snapshots and a text
// report of everything ROTOR concluded about the material.
//
//     build/RotorDemo_artefacts/Release/RotorDemo <file.wav...> [seconds] [outDir]

#include <juce_audio_utils/juce_audio_utils.h>

#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace juce;
using namespace rotor;

namespace
{
void pump (int ms) { MessageManager::getInstance()->runDispatchLoopUntil (ms); }

void snapshot (Component& c, const File& file)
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

// One looping layer: file reader + transport (the transport resamples the
// file to the device rate) + optional deliberate damage on the right channel
// (--flipnext / --lagnext=N before the file), for demonstrating what ROTOR
// catches without hunting for a genuinely broken session.
struct Layer : AudioSource
{
    void prepareToPlay (int samplesPerBlock, double sampleRate) override
    {
        transport.prepareToPlay (samplesPerBlock, sampleRate);
        dline.assign ((size_t) jmax (1, lagSamples), 0.0f);
        dpos = 0;
    }

    void releaseResources() override { transport.releaseResources(); }

    void getNextAudioBlock (const AudioSourceChannelInfo& info) override
    {
        transport.getNextAudioBlock (info);
        if (info.buffer->getNumChannels() < 2)
            return;
        auto* r = info.buffer->getWritePointer (1, info.startSample);
        if (lagSamples > 0)
            for (int i = 0; i < info.numSamples; ++i)
            {
                const float in = r[i];
                r[i] = dline[(size_t) dpos];
                dline[(size_t) dpos] = in;
                dpos = (dpos + 1) % lagSamples;
            }
        if (flipRight)
            FloatVectorOperations::negate (r, r, info.numSamples);
    }

    std::unique_ptr<AudioFormatReader> reader;
    std::unique_ptr<AudioFormatReaderSource> source;
    AudioTransportSource transport;
    bool flipRight = false;
    int lagSamples = 0;
    std::vector<float> dline;
    int dpos = 0;
};

// Pulls the summed layers and pushes every block through the plugin's
// processBlock, exactly as a host would.
struct ThroughProcessor : AudioSource
{
    ThroughProcessor (RotorProcessor& p, AudioSource& s, float g)
        : proc (p), mix (s), gain (g) {}

    void prepareToPlay (int samplesPerBlock, double sampleRate) override
    {
        mix.prepareToPlay (samplesPerBlock, sampleRate);
        proc.setPlayConfigDetails (2, 2, sampleRate, samplesPerBlock);
        proc.prepareToPlay (sampleRate, samplesPerBlock);
    }

    void releaseResources() override { mix.releaseResources(); }

    void getNextAudioBlock (const AudioSourceChannelInfo& info) override
    {
        mix.getNextAudioBlock (info);
        AudioBuffer<float> block (info.buffer->getArrayOfWritePointers(),
                                  info.buffer->getNumChannels(),
                                  info.startSample, info.numSamples);
        block.applyGain (gain);   // headroom when several layers sum
        MidiBuffer midi;
        proc.processBlock (block, midi);
    }

    RotorProcessor& proc;
    AudioSource& mix;
    float gain;
};

String report (const RotorProcessor& proc, const String& fileName)
{
    const auto& e = proc.engine;
    String out;
    out << "ROTOR report on: " << fileName << "\n";
    out << "----------------------------------------\n";
    out << "MONO HEALTH   : " << e.getScore() << " / 100\n";
    out << "WIDE CORR     : " << String (e.getWideCorrelation(), 2) << "\n";
    out << "LOW <200Hz    : " << String (e.getLowCorrelation(), 2) << "\n";

    const auto d = e.getDiagnosis();
    out << "DIAGNOSIS     : ";
    switch (d.type)
    {
        case CorrelationEngine::Diagnosis::silent:   out << "no signal\n"; break;
        case CorrelationEngine::Diagnosis::ok:       out << "ALIGNED - polarity ok, no offset\n"; break;
        case CorrelationEngine::Diagnosis::polarity: out << "POLARITY INVERTED - flip one layer\n"; break;
        case CorrelationEngine::Diagnosis::timing:
            out << "TIME OFFSET - " << (d.lagMs >= 0 ? "R" : "L") << " lags "
                << String (std::abs (d.lagMs), 2) << " ms - nudge, don't flip\n";
            break;
    }

    const auto& issues = e.getIssues();
    if (issues.empty())
        out << "TOP ISSUES    : nothing worth flagging\n";
    for (size_t i = 0; i < issues.size(); ++i)
    {
        const auto& is = issues[i];
        const char* level = is.level == 2 ? "SEVERE" : is.level == 1 ? "CHECK" : "MINOR";
        out << "ISSUE #" << (int) (i + 1) << "      : "
            << String (is.f0, 0) << "-" << String (is.f1, 0) << " Hz  -"
            << String (is.lossDb, 1) << " dB mono  [" << level << "]  suspect: "
            << is.suspect << "  ->  " << is.action << "\n";
    }
    return out;
}
} // namespace

int main (int argc, char* argv[])
{
    ScopedJuceInitialiser_GUI juceInit;

    // args: any existing file is a layer, a bare number is the duration,
    // anything else is the output directory
    struct WavArg { File file; bool flip = false; int lag = 0; };
    std::vector<WavArg> wavs;
    int seconds = 60;
    File outDir = File::getCurrentWorkingDirectory().getChildFile ("ui-shots");
    bool pendingFlip = false;
    int pendingLag = 0;
    for (int i = 1; i < argc; ++i)
    {
        const String arg { CharPointer_UTF8 (argv[i]) };
        const File f { arg };
        if (arg == "--flipnext")
            pendingFlip = true;
        else if (arg.startsWith ("--lagnext="))
            pendingLag = jlimit (0, 4800, arg.fromFirstOccurrenceOf ("=", false, false).getIntValue());
        else if (f.existsAsFile())
        {
            wavs.push_back ({ f, pendingFlip, pendingLag });
            pendingFlip = false;
            pendingLag = 0;
        }
        else if (arg.containsOnly ("0123456789"))
            seconds = jlimit (5, 3600, arg.getIntValue());
        else
            outDir = f;
    }
    if (wavs.empty())
    {
        std::cout << "usage: RotorDemo <file.wav...> [seconds] [outDir]\n";
        return 1;
    }
    outDir.createDirectory();

    AudioFormatManager formats;
    formats.registerBasicFormats();

    std::vector<std::unique_ptr<Layer>> layers;
    MixerAudioSource mixer;
    String title;
    for (const auto& wav : wavs)
    {
        auto layer = std::make_unique<Layer>();
        layer->reader.reset (formats.createReaderFor (wav.file));
        if (layer->reader == nullptr)
        {
            std::cout << "cannot read " << wav.file.getFullPathName() << "\n";
            return 1;
        }
        layer->source = std::make_unique<AudioFormatReaderSource> (layer->reader.get(), false);
        layer->source->setLooping (true);
        layer->transport.setSource (layer->source.get(), 0, nullptr, layer->reader->sampleRate);
        layer->flipRight = wav.flip;
        layer->lagSamples = wav.lag;
        mixer.addInputSource (layer.get(), false);
        title << (title.isEmpty() ? "" : " + ") << wav.file.getFileNameWithoutExtension();
        if (wav.flip) title << " [R FLIPPED]";
        if (wav.lag > 0) title << " [R +" << wav.lag << " smp]";
        layers.push_back (std::move (layer));
    }

    RotorProcessor proc;
    ThroughProcessor through (proc, mixer, layers.size() > 1 ? 0.5f : 1.0f);

    AudioDeviceManager devices;
    const auto err = devices.initialise (0, 2, nullptr, true);
    if (err.isNotEmpty())
        std::cout << "audio device warning: " << err << "\n";

    AudioSourcePlayer player;
    player.setSource (&through);
    devices.addAudioCallback (&player);

    std::unique_ptr<AudioProcessorEditor> editor (proc.createEditor());

    DocumentWindow window ("ROTOR - real example: " + title,
                           Colours::black, DocumentWindow::allButtons);
    window.setUsingNativeTitleBar (true);
    window.setContentNonOwned (editor.get(), true);
    window.centreWithSize (editor->getWidth(), editor->getHeight());
    window.setVisible (true);
    window.toFront (true);

    for (auto& layer : layers)
        layer->transport.start();
    std::cout << "playing " << title << " for " << seconds << "s...\n";

    const String stem = layers.size() > 1 ? "08-real-mix" : "07-real-example";

    // let the analysis settle, then capture what ROTOR wrote
    pump (10000);
    snapshot (*editor, outDir.getChildFile (stem + ".png"));
    const auto text = report (proc, title);
    std::cout << text;
    outDir.getChildFile (stem + "-report.txt").replaceWithText (text);

    for (int s = 10; s < seconds; ++s)
        pump (1000);

    devices.removeAudioCallback (&player);
    player.setSource (nullptr);
    for (auto& layer : layers)
        layer->transport.setSource (nullptr);
    return 0;
}
