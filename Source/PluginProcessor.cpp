#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace rotor
{
RotorProcessor::RotorProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "state", makeLayout())
{
}

juce::AudioProcessorValueTreeState::ParameterLayout RotorProcessor::makeLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    layout.add (std::make_unique<AudioParameterChoice> (
        ParameterID { id::position, 1 }, "Position",
        StringArray { "Master", "Kick+Bass Group" }, 0));
    layout.add (std::make_unique<AudioParameterChoice> (
        ParameterID { id::source, 1 }, "Source",
        StringArray { "Stereo L/R", "Mid/Side" }, 0));
    layout.add (std::make_unique<AudioParameterChoice> (
        ParameterID { id::bands, 1 }, "Bands",
        StringArray { "1/3 Octave", "1/6 Octave", "1/12 Octave" }, 1));
    layout.add (std::make_unique<AudioParameterBool> (
        ParameterID { id::avg, 1 }, "Average", true));
    layout.add (std::make_unique<AudioParameterBool> (
        ParameterID { id::hold, 1 }, "Hold", true));
    layout.add (std::make_unique<AudioParameterBool> (
        ParameterID { id::cohDim, 1 }, "Coherence Dim", false));
    layout.add (std::make_unique<AudioParameterBool> (
        ParameterID { id::lowZoom, 1 }, "Low Zoom", false));
    return layout;
}

void RotorProcessor::prepareToPlay (double sampleRate, int)
{
    engine.prepare (sampleRate);
}

bool RotorProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();
    if (in != out)
        return false;
    return in == juce::AudioChannelSet::stereo() || in == juce::AudioChannelSet::mono();
}

void RotorProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    // analysis tap only — the audio passes through untouched
    const auto* left = buffer.getReadPointer (0);
    const auto* right = buffer.getNumChannels() > 1 ? buffer.getReadPointer (1) : left;
    engine.push (left, right, buffer.getNumSamples());
}

juce::AudioProcessorEditor* RotorProcessor::createEditor()
{
    return new RotorEditor (*this);
}

void RotorProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, dest);
}

void RotorProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}
} // namespace rotor

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new rotor::RotorProcessor();
}
