#include "EnhancePanel.h"

#include <cmath>

#include "Theme.h"

namespace ampsurd::ui
{
using namespace colours;

namespace
{
void label(juce::Graphics& g, const juce::String& t, juce::Rectangle<int> r, juce::Colour c,
           juce::Justification j = juce::Justification::centredLeft, float size = 11.0f)
{
    g.setColour(c);
    g.setFont(Fonts::get().label(size));
    g.drawText(t, r, j, false);
}

constexpr int kRowH = 38;
constexpr int kLeftW = 250;
constexpr int kMeterW = 300;
} // namespace

EnhancePanel::Row EnhancePanel::makeRow(const juce::String& text, const juce::String& paramId, const juce::String& onParamId,
                                        const juce::String& tip)
{
    Row r;
    r.label = text;
    if (onParamId.isNotEmpty())
    {
        r.button = std::make_unique<juce::TextButton>(text);
        r.button->setClickingTogglesState(true);
        r.button->setTooltip(tip + " Lit = on.");
        addAndMakeVisible(*r.button);
        r.buttonAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc.params, onParamId, *r.button);
    }
    r.slider = std::make_unique<juce::Slider>(juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight);
    r.slider->setTextBoxStyle(juce::Slider::TextBoxRight, false, 64, 22);
    r.slider->setTextBoxIsEditable(true);
    r.slider->setTooltip(tip);
    r.slider->setDoubleClickReturnValue(true, 70.0);
    addAndMakeVisible(*r.slider);
    r.att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.params, paramId, *r.slider);
    return r;
}

EnhancePanel::EnhancePanel(AmpsurdProcessor& p) : proc(p)
{
    onButton.setClickingTogglesState(true);
    for (auto* b : { &onButton, &closeButton })
        addAndMakeVisible(*b);
    onAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc.params, "enhOn", onButton);
    onButton.setTooltip("ENHANCE on / off - all three parts at once. Off: AMPSURD sounds exactly as without it");
    closeButton.setTooltip("Close ENHANCE (it keeps working if it is ON)");
    closeButton.getProperties().set("redAlways", true);
    closeButton.onClick = [this] { if (onClose) onClose(); };
    rows[0] = makeRow("AMOUNT", "enhAmount", {}, "AMOUNT: how strong all three parts are together (double click: 70 %)");
    rows[1] = makeRow("SPARKLE", "enhSparkle", "enhSparkleOn",
                      "SPARKLE: new high harmonics and a little air - a dull tone sounds open. On very high gain keep it low (fizz).");
    rows[2] = makeRow("PICK", "enhPick", "enhPickOn",
                      "PICK: the pick attack clearer - the presence is raised only at the start of each note.");
    rows[3] = makeRow("MUD", "enhMud", "enhMudOn",
                      "MUD: the boomy low-mids (around 300 Hz) turned down - a little when the tone is muddy, more while chords build them up.");
}

juce::Rectangle<int> EnhancePanel::rowsArea() const
{
    auto r = getLocalBounds().reduced(16, 12);
    r.removeFromTop(36);
    r.removeFromLeft(kLeftW + 20);
    r.removeFromRight(kMeterW + 20);
    return r;
}

juce::Rectangle<int> EnhancePanel::meterArea() const
{
    auto r = getLocalBounds().reduced(16, 12);
    r.removeFromTop(36);
    return r.removeFromRight(kMeterW);
}

void EnhancePanel::resized()
{
    auto r = getLocalBounds().reduced(16, 12);
    auto header = r.removeFromTop(26);
    closeButton.setBounds(header.removeFromRight(72));
    r.removeFromTop(10);
    onButton.setBounds(r.withWidth(64).withHeight(30));

    auto rowsR = rowsArea();
    for (auto& row : rows)
    {
        auto line = rowsR.removeFromTop(kRowH).withSizeKeepingCentre(rowsR.getWidth(), 28);
        auto lab = line.removeFromLeft(96);
        if (row.button) row.button->setBounds(lab);
        line.removeFromLeft(12);
        row.slider->setBounds(line.withSizeKeepingCentre(line.getWidth(), 24));
    }
}

void EnhancePanel::paint(juce::Graphics& g)
{
    const bool on = proc.isEnhanceOn();
    g.setColour(line);
    g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(sectionBorder * 0.5f), 3.0f, sectionBorder);
    auto r = getLocalBounds().reduced(16, 12);
    auto header = r.removeFromTop(26);
    label(g, "ENHANCE", header.removeFromLeft(84), accent);
    g.setColour(textDim);
    g.setFont(Fonts::get().regular(12.5f));
    g.drawText("Quick help for a dull tone: clearer highs, a clearer pick attack, less boom. No extra latency.",
               header.withTrimmedRight(90).withTrimmedLeft(10), juce::Justification::centredLeft, true);
    r.removeFromTop(10);

    auto left = r.removeFromLeft(kLeftW);
    left.removeFromTop(42);
    g.setColour(on ? textDim : textFaint);
    g.setFont(Fonts::get().regular(12.5f));
    g.drawFittedText("ON switches all three on. Switch off any part you do not want, or turn it down.\n"
                     "For finer work: the amp's EQ and the IR (AMPSURD IRs closer to the centre sound brighter).",
                     left.removeFromTop(110), juce::Justification::topLeft, 7, 0.9f);

    // AMOUNT has no button: its name where the others have theirs
    {
        auto rowsR = rowsArea();
        label(g, rows[0].label, rowsR.removeFromTop(kRowH).removeFromLeft(96), on ? text : textFaint, juce::Justification::centred);
    }

    // what each part does now
    auto m = meterArea();
    m.removeFromTop(kRowH); // the AMOUNT row
    struct Meter { juce::String name; float value; float max; juce::String text; bool partOn; };
    const Meter meters[3] = {
        { "SPARKLE", shownSparkle <= -60.0f ? 0.0f : (shownSparkle + 60.0f), 50.0f,
          shownSparkle <= -60.0f ? juce::String("new highs: -") : "new highs " + juce::String(juce::roundToInt(shownSparkle)) + " dB", shownParts[0] },
        { "PICK", shownPick, 9.0f, "attack +" + juce::String(juce::jmax(0.0f, shownPick), 1) + " dB", shownParts[1] },
        { "MUD", shownMud, 10.0f, "low-mids -" + juce::String(juce::jmax(0.0f, shownMud), 1) + " dB", shownParts[2] },
    };
    for (const auto& mt : meters)
    {
        auto line = m.removeFromTop(kRowH).withSizeKeepingCentre(kMeterW, 18);
        const bool live = on && mt.partOn;
        auto bar = line.removeFromLeft(150).withSizeKeepingCentre(150, 6);
        g.setColour(grid);
        g.fillRect(bar);
        if (live)
        {
            g.setColour(textDim);
            g.fillRect(bar.withWidth(juce::roundToInt((float) bar.getWidth() * juce::jlimit(0.0f, 1.0f, mt.value / mt.max))));
        }
        line.removeFromLeft(12);
        label(g, live ? mt.text : (on ? juce::String("off") : juce::String("-")), line, live ? textDim : textFaint,
              juce::Justification::centredLeft, 10.5f);
    }
}

void EnhancePanel::refresh()
{
    const bool on = proc.isEnhanceOn();
    // the meters: rise at once, fall slowly (about 10 dB a second at 30 Hz)
    const float sp = proc.getAndResetEnhanceSparkleDb(), pk = proc.getAndResetEnhancePickDb(), md = proc.getAndResetEnhanceMudDb();
    const auto fall = [](float shown, float now, float step) { return now >= shown ? now : juce::jmax(now, shown - step); };
    const float nsp = fall(shownSparkle, sp, 0.35f), npk = fall(shownPick, pk, 0.3f), nmd = fall(shownMud, md, 0.3f);
    const std::array<bool, 3> parts { proc.params.getRawParameterValue("enhSparkleOn")->load() > 0.5f,
                                      proc.params.getRawParameterValue("enhPickOn")->load() > 0.5f,
                                      proc.params.getRawParameterValue("enhMudOn")->load() > 0.5f };
    const bool changed = on != shownOn || parts != shownParts || std::abs(nsp - shownSparkle) > 0.05f || std::abs(npk - shownPick) > 0.02f
                         || std::abs(nmd - shownMud) > 0.02f;
    shownSparkle = nsp;
    shownPick = npk;
    shownMud = nmd;
    shownOn = on;
    shownParts = parts;
    for (auto& row : rows)
        row.slider->setAlpha(on ? 1.0f : 0.5f);
    if (changed) repaint();
}
} // namespace ampsurd::ui
