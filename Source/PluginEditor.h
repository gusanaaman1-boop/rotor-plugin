#pragma once

#include "PluginProcessor.h"

namespace rotor
{
// The whole interface is drawn by this one component: a header with dropdown
// chips and toggles, the per-band bar graph, the intelligence side panel and
// the wideband meters. Layout mirrors design/wireframe.html.
class RotorEditor : public juce::AudioProcessorEditor,
                    private juce::Timer
{
public:
    explicit RotorEditor (RotorProcessor&);
    ~RotorEditor() override;

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    void syncEngine();

    void paintHeader (juce::Graphics&);
    void paintReadouts (juce::Graphics&);
    void paintGraph (juce::Graphics&);
    void paintSidePanel (juce::Graphics&);
    void paintMeters (juce::Graphics&);
    void paintFooter (juce::Graphics&);

    const std::vector<CorrelationEngine::Band>& shownBands() const;
    int   choice (const char* paramId) const;
    bool  toggle (const char* paramId) const;
    void  setChoice (const char* paramId, int value);
    void  setToggle (const char* paramId, bool value);
    float xForFreq (float hz) const;
    int   bandAt (juce::Point<float>) const;

    RotorProcessor& proc;
    juce::LookAndFeel_V4 lnf;   // dark popup menus matching the theme

    // hit rectangles, laid out once in the constructor
    juce::Rectangle<int> rPosition, rSource, rBands, rAvg, rHold, rFreeze, rCohDim, rLowZoom;
    juce::Rectangle<int> rGraph, rSide, rWideMeter, rLowMeter;

    bool frozen = false;
    int hoverBand = -1;

    // display ballistics: bars ease toward the engine value instead of jumping
    std::vector<float> easedCorr;
    double lastTickMs = 0;

    juce::Image gridCache;      // static grid + axis labels, drawn once
    juce::Image gridCacheLow;   // same, for the LOW ZOOM view

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RotorEditor)
};
} // namespace rotor
