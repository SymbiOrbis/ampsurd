#pragma once

// ENHANCE panel (owner 2026-12-02, docs/ENHANCE.md), shown in the centre area while open.
// Left: ON (switches all three parts on at once) and what it does. Middle: AMOUNT and the three parts, each with its
// own on / off button and strength. Right: what each part is doing right now.

#include <array>
#include <functional>
#include <memory>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "../PluginProcessor.h"

namespace ampsurd::ui
{
class EnhancePanel final : public juce::Component
{
public:
    explicit EnhancePanel(AmpsurdProcessor&);
    void paint(juce::Graphics&) override;
    void resized() override;
    void refresh();
    std::function<void()> onClose;

private:
    struct Row
    {
        juce::String label;                     // AMOUNT (no button)
        std::unique_ptr<juce::TextButton> button; // SPARKLE / PICK / MUD: the part on / off
        std::unique_ptr<juce::Slider> slider;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> buttonAtt;
    };
    Row makeRow(const juce::String& label, const juce::String& paramId, const juce::String& onParamId, const juce::String& tip);
    juce::Rectangle<int> rowsArea() const;
    juce::Rectangle<int> meterArea() const;

    AmpsurdProcessor& proc;
    juce::TextButton onButton { "ON" }, closeButton { "CLOSE" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> onAtt;
    std::array<Row, 4> rows; // AMOUNT, SPARKLE, PICK, MUD
    // what the parts do now (shown with a slow fall): added harmonics vs. the sound (dB), attack lift (dB), low-mid cut (dB)
    float shownSparkle = -100.0f, shownPick = 0.0f, shownMud = 0.0f;
    bool shownOn = false;
    std::array<bool, 3> shownParts { true, true, true };
};
} // namespace ampsurd::ui
