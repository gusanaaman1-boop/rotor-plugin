#include "PluginEditor.h"

namespace rotor
{
namespace
{
namespace col
{
const juce::Colour bg       { 0xff0a0d12 };
const juce::Colour panelBg  { 0xff0b0f15 };
const juce::Colour strip    { 0xff080b10 };
const juce::Colour header   { 0xff0d1218 };
const juce::Colour line     { 0xff1d242d };
const juce::Colour grid     { 0xff131a22 };
const juce::Colour gridSoft { 0xff10161d };
const juce::Colour zero     { 0xff232d38 };
const juce::Colour text     { 0xffdde4ec };
const juce::Colour dim      { 0xff6f7c8a };
const juce::Colour faint    { 0xff3a4550 };
const juce::Colour az       { 0xff3fa9ff };
const juce::Colour azDim    { 0xff123049 };
const juce::Colour red      { 0xffff3d51 };
const juce::Colour redDim   { 0xff3d141b };
const juce::Colour amber    { 0xffffb84d };
const juce::Colour green    { 0xff3fd98c };
} // namespace col

constexpr int editorW = 1180, editorH = 596;
constexpr int headerH = 46, readoutH = 30, graphH = 430, metersH = 62, footerH = 28;
constexpr int sideW = 288;
constexpr int padL = 10, padR = 42, padT = 14, padB = 26;
constexpr float fMin = 20.0f, fMax = 20000.0f;

juce::Font mono (float height, bool bold = false)
{
    return juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(),
                                          height,
                                          bold ? juce::Font::bold : juce::Font::plain));
}

juce::String fmtCorr (float v)
{
    return (v >= 0 ? "+" : "") + juce::String (v, 2);
}

juce::String noteName (float hz)
{
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F",
                                   "F#", "G", "G#", "A", "A#", "B" };
    const int midi = (int) std::round (69.0 + 12.0 * std::log2 (hz / 440.0));
    if (midi < 0 || midi > 127)
        return {};
    return juce::String (names[midi % 12]) + juce::String (midi / 12 - 1);
}

juce::String fmtFreq (float f)
{
    if (f >= 10000.0f) return juce::String (f / 1000.0f, 1) + " kHz";
    if (f >= 1000.0f)  return juce::String (f / 1000.0f, 2) + " kHz";
    return juce::String ((int) std::round (f)) + " Hz";
}

void drawChip (juce::Graphics& g, juce::Rectangle<int> r, bool on,
               const juce::String& label, const juce::String& value)
{
    g.setColour (on ? juce::Colour (0xff0a141c) : juce::Colour (0xff0b1016));
    g.fillRoundedRectangle (r.toFloat(), 4.0f);
    g.setColour (on ? col::azDim : col::line);
    g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 4.0f, 1.0f);

    auto area = r.reduced (9, 0);
    if (value.isEmpty())   // toggle: one centred label, coloured by state
    {
        g.setColour (on ? col::az : col::dim);
        g.setFont (mono (9.5f, true));
        g.drawText (label, r, juce::Justification::centred);
        return;
    }
    g.setColour (col::dim);
    g.setFont (mono (9.0f));
    g.drawText (label, area.removeFromLeft (8 + 6 * label.length()),
                juce::Justification::centredLeft);
    g.setColour (on ? col::az : col::text);
    g.setFont (mono (10.0f, true));
    g.drawText (value, area, juce::Justification::centredLeft);
}
} // namespace

RotorEditor::RotorEditor (RotorProcessor& p)
    : AudioProcessorEditor (p), proc (p)
{
    setSize (editorW, editorH);
    setOpaque (true);

    lnf.setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff0b1016));
    lnf.setColour (juce::PopupMenu::textColourId, col::dim);
    lnf.setColour (juce::PopupMenu::highlightedBackgroundColourId, col::azDim);
    lnf.setColour (juce::PopupMenu::highlightedTextColourId, col::az);
    setLookAndFeel (&lnf);

    // header chips
    int x = 196;
    auto chip = [&x] (int w) { auto r = juce::Rectangle<int> (x, 11, w, 24); x += w + 8; return r; };
    rPosition = chip (160);
    rSource   = chip (140);
    rBands    = chip (130);
    x += 8;
    rAvg     = chip (48);
    rHold    = chip (56);
    rFreeze  = chip (70);
    rCohDim  = chip (78);
    rLowZoom = chip (52);

    const int mainY = headerH + readoutH;
    rGraph = { 0, mainY, editorW - sideW, graphH };
    rSide  = { editorW - sideW, mainY, sideW, graphH };

    const int metersY = mainY + graphH;
    const int mw = (editorW - 16 * 2 - 18) / 2;
    rWideMeter = { 16, metersY + 20, mw, 10 };
    rLowMeter  = { 16 + mw + 18, metersY + 20, mw, 10 };

    startTimerHz (30);
}

RotorEditor::~RotorEditor()
{
    setLookAndFeel (nullptr);
}

void RotorEditor::timerCallback()
{
    syncEngine();
    if (! frozen)
        proc.engine.process();

    // ease the bars toward the measured values — time-based, so the motion
    // stays even when the timer stutters under host load
    const double now = juce::Time::getMillisecondCounterHiRes();
    const double dt = lastTickMs > 0.0 ? juce::jlimit (0.0, 0.2, (now - lastTickMs) / 1000.0)
                                       : 1.0 / 30.0;
    lastTickMs = now;

    const auto& bands = shownBands();
    if (easedCorr.size() != bands.size())
    {
        easedCorr.resize (bands.size());
        for (size_t i = 0; i < bands.size(); ++i)
            easedCorr[i] = bands[i].corr;
    }
    if (! frozen)
    {
        const float k = 1.0f - std::exp ((float) (-dt / 0.15));
        for (size_t i = 0; i < bands.size(); ++i)
            easedCorr[i] += (bands[i].corr - easedCorr[i]) * k;
    }

    repaint();
}

void RotorEditor::syncEngine()
{
    auto& e = proc.engine;
    e.setPosition (choice (id::position) == 1 ? CorrelationEngine::Position::lowGroup
                                              : CorrelationEngine::Position::master);
    e.setSource (choice (id::source) == 1 ? CorrelationEngine::Source::midSide
                                          : CorrelationEngine::Source::stereoLR);
    e.setBandsPerOctave (choice (id::bands) == 0 ? 3 : choice (id::bands) == 1 ? 6 : 12);
    e.setAveraging (toggle (id::avg));
    e.setHoldEnabled (toggle (id::hold));
}

const std::vector<CorrelationEngine::Band>& RotorEditor::shownBands() const
{
    return toggle (id::lowZoom) ? proc.engine.getLowBands() : proc.engine.getBands();
}

int RotorEditor::choice (const char* paramId) const
{
    if (auto* p = dynamic_cast<juce::AudioParameterChoice*> (proc.apvts.getParameter (paramId)))
        return p->getIndex();
    return 0;
}

bool RotorEditor::toggle (const char* paramId) const
{
    if (auto* p = dynamic_cast<juce::AudioParameterBool*> (proc.apvts.getParameter (paramId)))
        return p->get();
    return false;
}

void RotorEditor::setChoice (const char* paramId, int value)
{
    if (auto* p = proc.apvts.getParameter (paramId))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 ((float) value));
        p->endChangeGesture();
    }
}

void RotorEditor::setToggle (const char* paramId, bool value)
{
    setChoice (paramId, value ? 1 : 0);
}

float RotorEditor::xForFreq (float hz) const
{
    const float gx = (float) rGraph.getX() + padL;
    const float gw = (float) rGraph.getWidth() - padL - padR;
    return gx + gw * std::log (hz / fMin) / std::log (fMax / fMin);
}

int RotorEditor::bandAt (juce::Point<float> pos) const
{
    if (! rGraph.toFloat().contains (pos))
        return -1;
    const auto& bands = shownBands();
    if (bands.empty())
        return -1;
    const float gx = (float) rGraph.getX() + padL;
    const float gw = (float) rGraph.getWidth() - padL - padR;
    const int i = (int) std::floor ((pos.x - gx) / gw * (float) bands.size());
    return i >= 0 && i < (int) bands.size() ? i : -1;
}

void RotorEditor::mouseMove (const juce::MouseEvent& e)
{
    const int b = bandAt (e.position);
    if (b != hoverBand)
    {
        hoverBand = b;
        repaint();
    }

    const auto p = e.getPosition();
    const bool overControl = rPosition.contains (p) || rSource.contains (p)
                          || rBands.contains (p) || rAvg.contains (p) || rHold.contains (p)
                          || rFreeze.contains (p) || rCohDim.contains (p) || rLowZoom.contains (p);
    setMouseCursor (overControl ? juce::MouseCursor::PointingHandCursor
                                : (b >= 0 ? juce::MouseCursor::CrosshairCursor
                                          : juce::MouseCursor::NormalCursor));
}

void RotorEditor::mouseExit (const juce::MouseEvent&)
{
    if (hoverBand != -1)
    {
        hoverBand = -1;
        repaint();
    }
}

void RotorEditor::mouseDown (const juce::MouseEvent& e)
{
    const auto p = e.getPosition();

    auto choiceMenu = [this] (const char* paramId, std::initializer_list<const char*> items,
                              juce::Rectangle<int> anchor)
    {
        juce::PopupMenu m;
        m.setLookAndFeel (&getLookAndFeel());
        const int current = choice (paramId);
        int idx = 0;
        for (auto* item : items)
        {
            m.addItem (idx + 1, item, true, idx == current);
            ++idx;
        }
        m.showMenuAsync (juce::PopupMenu::Options()
                             .withTargetComponent (this)
                             .withTargetScreenArea (localAreaToGlobal (anchor)),
                         [this, paramId] (int result)
                         {
                             if (result > 0)
                                 setChoice (paramId, result - 1);
                         });
    };

    if (rPosition.contains (p))
        choiceMenu (id::position, { "MASTER", "KICK+BASS GROUP" }, rPosition);
    else if (rSource.contains (p))
        choiceMenu (id::source, { "STEREO L/R", "MID / SIDE" }, rSource);
    else if (rBands.contains (p))
        choiceMenu (id::bands, { "1/3 OCT - 30", "1/6 OCT - 60", "1/12 OCT - 120" }, rBands);
    else if (rAvg.contains (p))
        setToggle (id::avg, ! toggle (id::avg));
    else if (rHold.contains (p))
        setToggle (id::hold, ! toggle (id::hold));
    else if (rFreeze.contains (p))
        frozen = ! frozen;
    else if (rCohDim.contains (p))
        setToggle (id::cohDim, ! toggle (id::cohDim));
    else if (rLowZoom.contains (p))
        setToggle (id::lowZoom, ! toggle (id::lowZoom));
}

void RotorEditor::paint (juce::Graphics& g)
{
    g.fillAll (col::bg);
    paintHeader (g);
    paintReadouts (g);
    paintGraph (g);
    paintSidePanel (g);
    paintMeters (g);
    paintFooter (g);
}

void RotorEditor::paintHeader (juce::Graphics& g)
{
    g.setColour (col::header);
    g.fillRect (0, 0, editorW, headerH);
    g.setColour (col::line);
    g.fillRect (0, headerH - 1, editorW, 1);

    // brand: ROTOR with the O in azure
    g.setFont (mono (17.0f, true));
    int bx = 16;
    const juce::String letters ("ROTOR");
    for (int i = 0; i < letters.length(); ++i)
    {
        g.setColour (i == 3 ? col::az : col::text);
        g.drawText (letters.substring (i, i + 1), bx, 6, 16, 20, juce::Justification::centredLeft);
        bx += 15;
    }
    g.setColour (col::dim);
    g.setFont (mono (7.0f));
    g.drawText ("PER-BAND PHASE CORRELATION", 16, 28, 200, 10, juce::Justification::centredLeft);

    g.setColour (col::line);
    g.fillRect (186, 12, 1, 22);

    drawChip (g, rPosition, false, "POSITION",
              choice (id::position) == 0 ? "MASTER" : "KICK+BASS GRP");
    drawChip (g, rSource, false, "SOURCE",
              choice (id::source) == 0 ? "STEREO L/R" : "MID / SIDE");
    drawChip (g, rBands, false, "BANDS",
              choice (id::bands) == 0 ? "1/3 OCT" : choice (id::bands) == 1 ? "1/6 OCT" : "1/12 OCT");

    drawChip (g, rAvg, toggle (id::avg), "AVG", {});
    drawChip (g, rHold, toggle (id::hold), "HOLD", {});
    drawChip (g, rFreeze, frozen, "FREEZE", {});
    drawChip (g, rCohDim, toggle (id::cohDim), "COH DIM", {});
    drawChip (g, rLowZoom, toggle (id::lowZoom), "LOW", {});

    // phase-2 placeholder
    juce::Rectangle<int> ph (editorW - 172, 11, 156, 24);
    g.setColour (juce::Colour (0xff2a3340));
    const float dash[] = { 3.0f, 3.0f };
    juce::Path pth;
    pth.addRoundedRectangle (ph.toFloat().reduced (0.5f), 4.0f);
    juce::PathStrokeType (1.0f).createDashedStroke (pth, pth, dash, 2);
    g.strokePath (pth, juce::PathStrokeType (1.0f));
    g.setColour (col::faint);
    g.setFont (mono (9.0f));
    g.drawText (juce::String (juce::CharPointer_UTF8 ("\xe2\x9f\xb3")) + " ROTATE - PHASE 2",
                ph, juce::Justification::centred);
}

void RotorEditor::paintReadouts (juce::Graphics& g)
{
    auto area = juce::Rectangle<int> (0, headerH, editorW, readoutH);
    g.setColour (col::strip);
    g.fillRect (area);
    g.setColour (col::line);
    g.fillRect (0, headerH + readoutH - 1, editorW, 1);

    const auto& e = proc.engine;
    auto r = area.reduced (16, 0);

    auto item = [&] (const juce::String& label, const juce::String& value, juce::Colour vc)
    {
        g.setFont (mono (9.0f));
        g.setColour (col::dim);
        const int lw = 6 * label.length() + 6;
        g.drawText (label, r.removeFromLeft (lw), juce::Justification::centredLeft);
        g.setFont (mono (9.5f, true));
        g.setColour (vc);
        const int vw = 6 * value.length() + 14;
        g.drawText (value, r.removeFromLeft (vw), juce::Justification::centredLeft);
        r.removeFromLeft (8);
    };

    item ("WIDE", fmtCorr (e.getWideCorrelation()),
          e.getWideCorrelation() < 0 ? col::red : col::az);
    item ("LOW <200Hz", fmtCorr (e.getLowCorrelation()),
          e.getLowCorrelation() < 0 ? col::red : col::az);

    const auto& issues = e.getIssues();
    if (! issues.empty())
        item ("WORST MONO LOSS",
              "-" + juce::String (issues.front().lossDb, 1) + " dB @ " + fmtFreq (issues.front().fc),
              issues.front().lossDb > 3.0f ? col::red : col::az);
    else
        item ("WORST MONO LOSS", e.hasSignal() ? "NONE" : "--", col::dim);

    // hover readout, right-aligned
    juce::String hov = "hover a band for details";
    juce::Colour hc = col::faint;
    const auto& bands = shownBands();
    if (hoverBand >= 0 && hoverBand < (int) bands.size())
    {
        const auto& b = bands[(size_t) hoverBand];
        const bool low = toggle (id::lowZoom);
        hov = (low ? "BIN " + juce::String (b.fc, 1) + " Hz (" + noteName (b.fc) + ")"
                   : "BAND " + fmtFreq (b.f0) + " - " + fmtFreq (b.f1))
            + "  CORR " + fmtCorr (b.corr)
            + "  COH " + juce::String (b.coh, 2)
            + "  MONO " + juce::String (b.lossDb, 1) + " dB";
        hc = col::dim;
    }
    g.setFont (mono (9.0f));
    g.setColour (hc);
    g.drawText (hov, r, juce::Justification::centredRight);
}

void RotorEditor::paintGraph (juce::Graphics& g)
{
    const float gx = (float) rGraph.getX() + padL;
    const float gy = (float) rGraph.getY() + padT;
    const float gw = (float) rGraph.getWidth() - padL - padR;
    const float gh = (float) rGraph.getHeight() - padT - padB;
    auto yFor = [gy, gh] (float c) { return gy + gh * (1.0f - (c + 1.0f) * 0.5f); };
    const float y0 = yFor (0.0f);

    // The grid never changes — render it once (at 2x for retina) and blit.
    // Redrawing it 30 times a second was most of the paint cost.
    const bool low = toggle (id::lowZoom);
    juce::Image& cache = low ? gridCacheLow : gridCache;
    if (cache.isNull())
    {
        const int scale = 2;
        juce::Image img (juce::Image::ARGB,
                         rGraph.getWidth() * scale, rGraph.getHeight() * scale, true);
        juce::Graphics gg (img);
        gg.addTransform (juce::AffineTransform::scale ((float) scale));
        gg.addTransform (juce::AffineTransform::translation ((float) -rGraph.getX(),
                                                             (float) -rGraph.getY()));
        gg.setColour (juce::Colour (0xff070a0e));
        gg.fillRect (rGraph);

        gg.setFont (mono (8.0f));
        for (float c : { 1.0f, 0.5f, 0.0f, -0.5f, -1.0f })
        {
            const float y = std::round (yFor (c)) + 0.5f;
            gg.setColour (col::grid);
            gg.drawLine (gx, y, gx + gw, y, 1.0f);
            gg.setColour (col::faint);
            gg.drawText (c == 0 ? "0" : fmtCorr (c).replace (".00", "").replace ("0.50", "0.5"),
                         (int) (gx + gw + 8), (int) y - 5, 30, 10, juce::Justification::left);
        }

        if (low)
        {
            // linear 20..120 Hz axis. Hz ticks below, note names above — bass
            // players think in notes, not hertz.
            const float f0v = CorrelationEngine::lowViewMin, f1v = CorrelationEngine::lowViewMax;
            auto xLin = [gx, gw, f0v, f1v] (float f) { return gx + gw * (f - f0v) / (f1v - f0v); };
            for (float f = 30.0f; f <= 110.0f; f += 10.0f)
            {
                const float x = std::round (xLin (f)) + 0.5f;
                gg.setColour (col::gridSoft);
                gg.drawLine (x, gy, x, gy + gh, 1.0f);
                gg.setColour (col::faint);
                if ((int) f % 20 == 0)
                    gg.drawText (juce::String ((int) f) + " Hz",
                                 (int) x - 24, rGraph.getBottom() - 18, 48, 10,
                                 juce::Justification::centred);
            }
            for (float f : { 27.5f, 32.7f, 41.2f, 49.0f, 55.0f, 65.4f, 82.4f, 98.0f, 110.0f })
            {
                const float x = std::round (xLin (f)) + 0.5f;
                gg.setColour (col::azDim);
                gg.drawLine (x, gy, x, gy + gh, 1.0f);
                gg.setColour (col::az.withAlpha (0.75f));
                gg.drawText (noteName (f), (int) x - 14, (int) gy + 2, 28, 10,
                             juce::Justification::centred);
            }
        }
        else
        {
            for (float f : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f, 20000.0f })
            {
                const float x = std::round (xForFreq (f)) + 0.5f;
                gg.setColour (col::gridSoft);
                gg.drawLine (x, gy, x, gy + gh, 1.0f);
                gg.setColour (col::faint);
                gg.drawText (f >= 1000.0f ? juce::String ((int) (f / 1000.0f)) + " kHz"
                                          : juce::String ((int) f) + " Hz",
                             (int) x - 24, rGraph.getBottom() - 18, 48, 10, juce::Justification::centred);
            }
        }
        gg.setColour (col::zero);
        gg.drawLine (gx, std::round (y0) + 0.5f, gx + gw, std::round (y0) + 0.5f, 1.0f);

        cache = img;
    }
    g.drawImage (cache, rGraph.toFloat());

    // bars — flat fills, no per-bar gradients, positions from the eased values
    const auto& bands = shownBands();
    if (bands.empty())
        return;
    const bool dim = toggle (id::cohDim);
    const bool hold = toggle (id::hold);
    const float bw = gw / (float) bands.size();

    for (size_t i = 0; i < bands.size(); ++i)
    {
        const auto& b = bands[i];
        const float shown = i < easedCorr.size() ? easedCorr[i] : b.corr;
        const float x = gx + bw * (float) i + 1.0f;
        const float w = std::max (1.0f, bw - 2.0f);
        const float a = (dim ? 0.2f + 0.8f * b.coh : 1.0f) * (b.active ? 1.0f : 0.25f);

        if (shown >= 0)
        {
            g.setColour (col::az.withAlpha (0.85f * a));
            g.fillRect (x, yFor (shown), w, y0 - yFor (shown));
        }
        else
        {
            g.setColour (col::red.withAlpha (0.85f * a));
            g.fillRect (x, y0, w, yFor (shown) - y0);
        }

        if (hold && b.active && b.hold < shown - 0.02f)
        {
            const float y = std::round (yFor (b.hold)) + 0.5f;
            g.setColour (b.hold < 0 ? col::red.withAlpha (0.9f) : col::text.withAlpha (0.55f));
            g.drawLine (x, y, x + w, y, 1.0f);
        }

        if ((int) i == hoverBand)
        {
            g.setColour (col::text);
            g.drawRect (juce::Rectangle<float> (x - 0.5f, gy + 0.5f, w + 1.0f, gh - 1.0f), 1.0f);
        }
    }
}

void RotorEditor::paintSidePanel (juce::Graphics& g)
{
    g.setColour (col::panelBg);
    g.fillRect (rSide);
    g.setColour (col::line);
    g.fillRect (rSide.getX(), rSide.getY(), 1, rSide.getHeight());

    const auto& e = proc.engine;
    auto area = rSide.reduced (14, 0).withTrimmedTop (14).withTrimmedBottom (10);

    // ---- health score ---------------------------------------------------------
    g.setFont (mono (8.0f));
    g.setColour (col::dim);
    g.drawText ("MONO HEALTH", area.removeFromTop (12), juce::Justification::centredLeft);
    area.removeFromTop (6);

    auto scoreRow = area.removeFromTop (46);
    const int score = e.getScore();
    const juce::Colour sc = score >= 85 ? col::green : score >= 60 ? col::amber : col::red;
    g.setFont (mono (42.0f, true));
    g.setColour (e.hasSignal() ? sc : col::faint);
    g.drawText (e.hasSignal() ? juce::String (score) : juce::String ("--"),
                scoreRow.removeFromLeft (86), juce::Justification::centredLeft);

    const auto& issues = e.getIssues();
    int severe = 0;
    for (const auto& is : issues)
        if (is.level == 2)
            ++severe;
    juce::String cap1, cap2;
    if (! e.hasSignal())                { cap1 = "NO SIGNAL"; cap2 = "PLAY SOMETHING THROUGH IT"; }
    else if (score >= 85)               { cap1 = "MONO-SAFE"; cap2 = "NO REAL COLLISIONS"; }
    else if (score >= 60)               { cap1 = "MOSTLY MONO-SAFE";
                                          cap2 = juce::String (std::max (1, severe)) + " COLLISION TO CHECK"; }
    else                                { cap1 = "MONO TROUBLE";
                                          cap2 = juce::String (severe) + " SEVERE COLLISIONS"; }
    g.setFont (mono (8.0f, true));
    g.setColour (col::text);
    g.drawText (cap1, scoreRow.removeFromTop (22), juce::Justification::bottomLeft);
    g.setFont (mono (8.0f));
    g.setColour (col::dim);
    g.drawText (cap2, scoreRow, juce::Justification::topLeft);

    area.removeFromTop (12);
    g.setFont (mono (8.0f));
    g.setColour (col::dim);
    g.drawText ("TOP ISSUES - BY ENERGY x MONO LOSS", area.removeFromTop (12),
                juce::Justification::centredLeft);
    area.removeFromTop (6);

    // ---- issue cards ----------------------------------------------------------
    for (size_t i = 0; i < issues.size(); ++i)
    {
        const auto& is = issues[i];
        auto card = area.removeFromTop (62);
        area.removeFromTop (8);

        const juce::Colour border = is.level == 2 ? juce::Colour (0xff3d1b21)
                                  : is.level == 1 ? juce::Colour (0xff3a2f1c)
                                                  : col::line;
        const juce::Colour lossCol = is.level == 2 ? col::red
                                   : is.level == 1 ? col::amber
                                                   : col::dim;
        g.setColour (juce::Colour (0xff0a0e14));
        g.fillRoundedRectangle (card.toFloat(), 5.0f);
        g.setColour (border);
        g.drawRoundedRectangle (card.toFloat().reduced (0.5f), 5.0f, 1.0f);

        auto inner = card.reduced (10, 8);
        auto top = inner.removeFromTop (12);
        g.setFont (mono (8.0f));
        g.setColour (col::faint);
        g.drawText ("#" + juce::String ((int) i + 1), top.removeFromLeft (18),
                    juce::Justification::centredLeft);
        g.setFont (mono (9.0f, true));
        g.setColour (lossCol);
        const juce::String loss = "-" + juce::String (is.lossDb, 1) + " dB MONO";
        g.drawText (loss, top.removeFromRight (90), juce::Justification::centredRight);
        g.setColour (col::text);
        g.drawText (fmtFreq (is.f0) + " - " + fmtFreq (is.f1), top,
                    juce::Justification::centredLeft);

        inner.removeFromTop (5);
        g.setFont (mono (8.0f));
        g.setColour (col::dim);
        const juce::String tag = is.level == 2 ? "SEVERE" : is.level == 1 ? "CHECK" : "MINOR";
        g.drawText (tag + " - SUSPECT: " + juce::String (is.suspect),
                    inner.removeFromTop (11), juce::Justification::centredLeft);
        inner.removeFromTop (4);
        g.setColour (is.intendedWidth ? col::amber : lossCol);
        g.drawText (juce::String (is.action), inner.removeFromTop (11),
                    juce::Justification::centredLeft);
    }

    if (issues.empty() && e.hasSignal())
    {
        g.setFont (mono (8.5f));
        g.setColour (col::faint);
        g.drawText ("NOTHING WORTH FLAGGING", area.removeFromTop (30),
                    juce::Justification::centredLeft);
    }

    // ---- diagnosis, pinned to the bottom --------------------------------------
    auto diagArea = juce::Rectangle<int> (rSide.getX() + 14, rSide.getBottom() - 66,
                                          rSide.getWidth() - 28, 56);
    g.setColour (col::line);
    g.fillRect (diagArea.getX(), diagArea.getY() - 6, diagArea.getWidth(), 1);

    const auto d = e.getDiagnosis();
    g.setFont (mono (8.0f));
    g.setColour (col::dim);
    g.drawText ("LOW-BAND DIAGNOSIS", diagArea.removeFromTop (13),
                juce::Justification::centredLeft);

    juce::String l1, l2;
    juce::Colour c1 = col::text;
    switch (d.type)
    {
        case CorrelationEngine::Diagnosis::silent:
            l1 = "--"; c1 = col::faint; l2 = "WAITING FOR SIGNAL"; break;
        case CorrelationEngine::Diagnosis::ok:
            l1 = "ALIGNED"; c1 = col::green; l2 = "POLARITY OK - NO OFFSET"; break;
        case CorrelationEngine::Diagnosis::polarity:
            l1 = "POLARITY INVERTED"; c1 = col::red; l2 = "FIX: FLIP ONE LAYER"; break;
        case CorrelationEngine::Diagnosis::timing:
            l1 = juce::String ("TIME OFFSET - ") + (d.lagMs >= 0 ? "R" : "L")
               + " LAGS " + juce::String (std::abs (d.lagMs), 2) + " ms";
            c1 = col::amber;
            l2 = "FIX: NUDGE, DON'T FLIP";
            break;
    }
    g.setFont (mono (8.5f, true));
    g.setColour (c1);
    g.drawText (l1, diagArea.removeFromTop (15), juce::Justification::centredLeft);
    g.setFont (mono (8.0f));
    g.setColour (col::dim);
    g.drawText (l2, diagArea.removeFromTop (13), juce::Justification::centredLeft);
}

void RotorEditor::paintMeters (juce::Graphics& g)
{
    const int metersY = headerH + readoutH + graphH;
    g.setColour (col::strip);
    g.fillRect (0, metersY, editorW, metersH);
    g.setColour (col::line);
    g.fillRect (0, metersY, editorW, 1);

    auto meter = [&g] (juce::Rectangle<int> track, const juce::String& label, float v)
    {
        g.setFont (mono (8.0f));
        g.setColour (col::dim);
        g.drawText (label, track.getX(), track.getY() - 15, track.getWidth() - 50, 10,
                    juce::Justification::centredLeft);
        g.setColour (col::text);
        g.setFont (mono (8.5f, true));
        g.drawText (fmtCorr (v), track.getX(), track.getY() - 15, track.getWidth(), 10,
                    juce::Justification::centredRight);

        g.setColour (juce::Colour (0xff05080c));
        g.fillRoundedRectangle (track.toFloat(), 5.0f);
        g.setColour (col::grid);
        g.drawRoundedRectangle (track.toFloat().reduced (0.5f), 5.0f, 1.0f);
        g.setColour (col::zero);
        g.fillRect (track.getCentreX(), track.getY(), 1, track.getHeight());

        const float half = (float) track.getWidth() * 0.5f - 1.0f;
        const float len = std::abs (v) * half;
        juce::Rectangle<float> fill;
        if (v >= 0)
            fill = { (float) track.getCentreX(), (float) track.getY() + 1.0f,
                     len, (float) track.getHeight() - 2.0f };
        else
            fill = { (float) track.getCentreX() - len, (float) track.getY() + 1.0f,
                     len, (float) track.getHeight() - 2.0f };
        g.setColour (v >= 0 ? col::az : col::red);
        g.fillRoundedRectangle (fill, 4.0f);

        // scale ticks
        g.setFont (mono (7.0f));
        g.setColour (col::faint);
        const char* ticks[] = { "-1", "-0.5", "0", "+0.5", "+1" };
        for (int i = 0; i < 5; ++i)
        {
            const int tx = track.getX() + track.getWidth() * i / 4;
            g.drawText (ticks[i], tx - 14, track.getBottom() + 3, 28, 9,
                        juce::Justification::centred);
        }
    };

    meter (rWideMeter, "WIDEBAND CORRELATION", proc.engine.getWideCorrelation());
    meter (rLowMeter, "LOW BAND <200Hz", proc.engine.getLowCorrelation());
}

void RotorEditor::paintFooter (juce::Graphics& g)
{
    const int y = editorH - footerH;
    g.setColour (col::header);
    g.fillRect (0, y, editorW, footerH);
    g.setColour (col::line);
    g.fillRect (0, y, editorW, 1);

    g.setFont (mono (8.0f));
    g.setColour (col::faint);
    g.drawText ("ROTOR v0.1 - ANALYSIS ONLY - ZERO LATENCY PASSTHROUGH",
                16, y, 500, footerH, juce::Justification::centredLeft);
    g.drawText ("FFT 4096 - HANN - 50% OVERLAP - LOW ZOOM: FFT 16384",
                editorW - 416, y, 400, footerH, juce::Justification::centredRight);
}
} // namespace rotor
