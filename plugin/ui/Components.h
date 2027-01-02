#pragma once

#include <functional>
#include <memory>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "../PluginProcessor.h"
#include "../player/VideoCapture.h"
#include "CameraWindow.h"
#include "DrumEditor.h"
#include "Theme.h"
#include "VideoThumbs.h"

namespace ampsurd::ui
{

// ---------------------------------------------------------------------------------------------
// Filename typography: ONE fixed font size for every slot; long names wrap over several
// centred lines at natural break points (after _ - . and spaces); characters are never changed,
// no hyphens are inserted. If it still does not fit, the last line is truncated with "...".
struct FilenameLayout
{
    static constexpr float kFontSize = 21.0f;
    static constexpr float kLineHeight = 27.0f;
    static constexpr int kMaxLines = 4;

    static juce::StringArray wrap(const juce::String& text, const juce::Font& font, float maxWidth, int maxLines,
                                  bool& truncated);
    static void draw(juce::Graphics&, const juce::String& text, juce::Rectangle<float> area, juce::Colour colour);
    // how draw() lays a name out in `area`: the lines, the font size it chose, whether it still had to cut
    struct Fit { juce::StringArray lines; float size = kFontSize, lineHeight = kLineHeight; bool truncated = false; };
    static Fit fit(const juce::String& text, juce::Rectangle<float> area);
};

// ---------------------------------------------------------------------------------------------
// Vertical mixer-style fader showing the slot's share of the blend. Linked: moving it rescales
// the other loaded slots so the stored mix always totals 100 %.
class MixFader final : public juce::Component
{
public:
    MixFader(AmpsurdProcessor&, int slot);
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    float valueFromY(float y) const;
    juce::Rectangle<float> trackArea() const;

private:
    AmpsurdProcessor& proc;
    int slot;
    bool dragging = false;
};

// ---------------------------------------------------------------------------------------------
// SAVE TONE on a slot (owner 2026-12-25: "not obvious that a tone can be saved from the slot"): a small disk icon
class DiskButton final : public juce::TextButton
{
public:
    void paintButton(juce::Graphics&, bool highlighted, bool down) override;
};


class SlotComponent final : public juce::Component,
                            public juce::FileDragAndDropTarget,
                            public juce::DragAndDropTarget,
                            public juce::SettableTooltipClient
{
public:
    // pedals before this amp, for the stacked frames behind the slot: [0] = the one next to the amp; 0 none, 1 on, 2 bypassed
    std::array<int, AmpsurdProcessor::kNumPedals> getPedalLayers() const { return pedalLayers; }
    SlotComponent(AmpsurdProcessor&, int slot);
    ~SlotComponent() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseUp(const juce::MouseEvent&) override;

    bool isInterestedInFileDrag(const juce::StringArray&) override;
    void fileDragEnter(const juce::StringArray&, int, int) override { dragHover = true; repaint(); }
    void fileDragExit(const juce::StringArray&) override { dragHover = false; repaint(); }
    void filesDropped(const juce::StringArray&, int, int) override;

    // drag an amp onto another slot (grab it by its name / number): the two slots swap
    void mouseDrag(const juce::MouseEvent&) override;
    bool isInterestedInDragSource(const SourceDetails&) override;
    void itemDragEnter(const SourceDetails&) override { dragHover = true; repaint(); }
    void itemDragExit(const SourceDetails&) override { dragHover = false; repaint(); }
    void itemDropped(const SourceDetails&) override;

    void refresh(bool isSelected, bool irEditorOpen = false);
    bool isSelected() const { return selected; } // the editor fills a selected slot (under the dragon)
    std::function<void(int)> onEditClicked, onIrClicked;

private:
    void chooseFile();
    juce::Rectangle<int> nameArea() const;

    AmpsurdProcessor& proc;
    const int slot;
    juce::TextButton loadButton { "LOAD NAM" }, editButton { "EDIT" }, irButton { "ADD IR" },
                     soloButton { "SOLO" }, muteButton { "MUTE" }, removeButton { "REMOVE" }, ecoButton { "ECO" },
                     gateButton { "GATE" }; // this amp's own noise gate: lit = on (owner 2026-11-12)
    DiskButton saveToneButton;    // SAVE TONE (disk icon, loaded slots)
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> ecoAtt, gateAtt, playerAtt;
    juce::TextButton playerButton { "P1" }; // TWO PLAYERS: whose amp (P1 / P2), shown only while TWO PLAYERS is on
    double removeArmedAt = -1.0; // REMOVE needs a second click within 3 s
    AmpsurdProcessor::IrStatus irStatus;
    juce::String pedalLine; // "lstm  >" when pedal captures play before this amp
    std::array<int, AmpsurdProcessor::kNumPedals> pedalLayers {}; // [0] = pedal next to the amp: 0 none, 1 on, 2 bypassed
    bool irOn = true;
    // PEDAL 1 / PEDAL 2: turn the pedals before this amp on / off right on the slot (owner 2026-11-06);
    // only the loaded ones are shown, lit = on
    std::array<juce::TextButton, AmpsurdProcessor::kNumPedals> pedalButtons;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>, AmpsurdProcessor::kNumPedals> pedalAtt;
    std::array<bool, AmpsurdProcessor::kNumPedals> pedalShown {};
    bool anyPedalShown() const { for (bool b : pedalShown) if (b) return true; return false; }
    juce::Rectangle<int> pedalButtonArea() const;
    void layoutPedalButtons();
    MixFader fader;
    juce::Slider panSlider;   // per-amp PAN (stereo width)
    // AMPSURD amp (.ampsurdamp): GAIN, BASS, MID, TREBLE knobs under the name (the tone knobs only if it has them)
    std::array<juce::Slider, 4> ampKnobs;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, 4> ampKnobAtt;
    bool ampShown = false;
    int toneMaskShown = 0;
    double gainMinShown = 0.0, gainMaxShown = 10.0;
    // AMPSURD amp: the name is short above the knobs - hovering it shows the whole name over the knobs (owner 2026-11-01)
    bool nameExpanded = false;
    void setNameExpanded(bool on);
public:
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    bool isNameExpanded() const { return nameExpanded; }
    juce::Rectangle<int> getNameArea() const { return nameArea(); } // tests
    int getSlotIndex() const { return slot; }
    juce::TextButton* getPedalButton(int k) { return pedalShown[(size_t) k] ? &pedalButtons[(size_t) k] : nullptr; } // tests
    // no tooltip over the expanded name (it covered the name it was showing, owner 2026-11-06)
    juce::String getTooltip() override { return nameExpanded ? juce::String() : juce::SettableTooltipClient::getTooltip(); }
private:
    juce::Rectangle<int> ampKnobArea() const;
    juce::Label panValue;     // C / L35 / R20 - click and type a value
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> soloAtt, muteAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> panAtt;
    juce::Rectangle<int> panArea() const;
    void updatePanText();
    juce::Rectangle<int> irLineArea() const;
    juce::String panText;
    std::unique_ptr<juce::FileChooser> chooser;

    AmpsurdProcessor::SlotStatus status;
    float effective = 0.0f;
    bool audible = false, selected = false, dragHover = false;
    juce::String lastTooltip;
};

// ---------------------------------------------------------------------------------------------
// COPY / CANCEL COPY / PASTE / SURE? button of an EQ (amp EQ, IR EQ, Global EQ). The clipboard lives in the
// processor (session only), so every EQ's button knows what is copied. PASTE needs a second click
// within 3 s (SURE?); a click anywhere else cancels SURE?.
class EqCopyButton final : public juce::TextButton, private juce::Timer
{
public:
    explicit EqCopyButton(AmpsurdProcessor&);
    ~EqCopyButton() override;
    void setTarget(int t) { target = t; armedAt = -1.0; update(); }
    void clicked() override;
    void update(); // also from tests

private:
    void timerCallback() override { update(); }
    struct ClickWatcher final : juce::MouseListener // a click anywhere else cancels SURE?
    {
        explicit ClickWatcher(EqCopyButton& b) : owner(b) {}
        void mouseDown(const juce::MouseEvent& e) override
        {
            if (e.eventComponent != &owner && owner.armedAt > 0.0) { owner.armedAt = -1.0; owner.update(); }
        }
        EqCopyButton& owner;
    };
    AmpsurdProcessor& proc;
    int target = -1;
    double armedAt = -1.0;
    ClickWatcher watcher { *this };
};

// ---------------------------------------------------------------------------------------------
// 10-band parametric EQ graph, monochrome. Drag a node: horizontal = frequency, vertical = gain.
// Mouse wheel = Q. Double-click a node = reset that band. VOLUME fader at the right: the whole curve up / down.
class EqGraph final : public juce::Component
{
public:
    explicit EqGraph(AmpsurdProcessor&);
    void setSlot(int s);
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    // repaint only when something visible changed
    void refreshIfChanged();

private:
    juce::Rectangle<float> plotArea() const;
    float xForFreq(float f) const;
    float freqForX(float x) const;
    float yForGain(float g) const;
    float gainForY(float y) const;
    static constexpr float kGrabRadius = 14.0f;
    // nearest point within maxDistance (pixels); maxDistance < 0 = nearest point anywhere
    int bandAt(juce::Point<float>, float maxDistance) const;
    juce::Point<float> nodePos(int band, const std::array<ampsurd::EqBand, ampsurd::ParametricEq::kNumBands>&) const;
    std::array<ampsurd::EqBand, ampsurd::ParametricEq::kNumBands> bands() const;
    juce::RangedAudioParameter* bandParam(int band, const char* name) const;

    AmpsurdProcessor& proc;
    int slot = -1;
    int hoverBand = -1, activeBand = -1;
    std::array<float, 3 * ampsurd::ParametricEq::kNumBands + 3> lastSeen {};
    std::array<float, 3 * ampsurd::ParametricEq::kNumBands + 1> lastGlobal {};
    juce::ComboBox bandsBox; // how many bands this EQ shows (2 ... 10)
    float controlsTrim(juce::Rectangle<float> plot) const;
    juce::TextButton presetsButton { "EQ PRESETS" }; // factory curves, the user's own, save as (owner 2026-10-28)
    // VOLUME (owner 2026-12-16): a fader at the right that raises / lowers the whole curve
    juce::Slider volume;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> volumeAtt;
    float outDb() const;
public:
    juce::Slider& getVolumeFader() { return volume; } // tests
private:
    void showPresetMenu();
    void saveAsDialog();
};

// ---------------------------------------------------------------------------------------------
class AlignPanel final : public juce::Component
{
public:
    explicit AlignPanel(AmpsurdProcessor&);
    void setSlot(int s);
    void paint(juce::Graphics&) override;
    void resized() override;
    void refresh();

private:
    AmpsurdProcessor& proc;
    int slot = -1;
    juce::TextButton autoButton { "AUTO" }, freeButton { "FREE" }, resetButton { "RESET" };
    juce::Slider timeSlider, phaseSlider;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> timeAtt, phaseAtt;
    juce::String line1, line2;
};

// ---------------------------------------------------------------------------------------------
// Per-amp INPUT (drive, loudness kept automatically) and OUTPUT (level in the mix).
class LevelPanel final : public juce::Component
{
public:
    explicit LevelPanel(AmpsurdProcessor&);
    void setSlot(int s);
    void paint(juce::Graphics&) override;
    void resized() override;
    void refresh();

private:
    AmpsurdProcessor& proc;
    int slot = -1;
    juce::Slider inputSlider, outputSlider;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> inputAtt, outputAtt;
    juce::String info;
};

// ---------------------------------------------------------------------------------------------
// Pedal captures BEFORE the amp (serial chain, owner 2026-10-28), in EDIT: PEDAL 1 -> PEDAL 2 -> AMP.
// Each block: its capture (click: load / remove; or drop a .nam on it), ON, LEVEL into the next block.
class PedalChain final : public juce::Component, public juce::FileDragAndDropTarget
{
public:
    static constexpr int kRow = 28, kGap = 6, kHeight = kRow * 2 + kGap; // two rows
    explicit PedalChain(AmpsurdProcessor&);
    void setSlot(int s);
    void refresh();
    void paint(juce::Graphics&) override;
    void resized() override;
    bool isInterestedInFileDrag(const juce::StringArray&) override;
    void filesDropped(const juce::StringArray&, int x, int y) override;
    void chooseFile(int k);

private:
    struct Block
    {
        juce::TextButton name, on { "ON" };
        juce::Slider level;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> onAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> levelAtt;
        juce::Rectangle<int> area;
    };
    AmpsurdProcessor& proc;
    int slot = -1;
    std::array<Block, AmpsurdProcessor::kNumPedals> blocks;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::String shown;
    // after the amp: its own noise gate (owner 2026-11-12) - GATE on / off, THRESHOLD, DECAY
    juce::TextButton gateButton { "GATE" };
    juce::Slider gateThreshold, gateDecay;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> gateAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> gateThrAtt, gateDecayAtt;
    juce::Rectangle<int> ampLabel;
};

// ---------------------------------------------------------------------------------------------
class EditPanel final : public juce::Component
{
public:
    explicit EditPanel(AmpsurdProcessor&);
    void setSlot(int s);
    int getSlot() const { return slot; }
    void paint(juce::Graphics&) override;
    void resized() override;
    void refresh();
    std::function<void()> onClose;

private:
    AmpsurdProcessor& proc;
    int slot = -1;
    EqGraph graph;
    AlignPanel align;
    LevelPanel level;
    PedalChain pedals;
    juce::TextButton eqOnButton { "EQ ON" }, flatButton { "FLAT" }, removeButton { "REMOVE" }, closeButton { "CLOSE" },
                     toneButton { "TONES" };
    EqCopyButton copyButton;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> eqOnAtt;
    juce::String title;
};

// ---------------------------------------------------------------------------------------------
// Global EQ: same EQ as the amps, applied to the complete blend. Replaces the gate + tuner while open.
// Effects after the gate: selector (DELAY 1 / DELAY 2 / REVERB / FLANGER, lit while on) and the
// controls of the selected effect. Every value can be typed (click it).
class FxSection final : public juce::Component
{
public:
    explicit FxSection(AmpsurdProcessor&);
    void paint(juce::Graphics&) override;
    void resized() override;
    void refresh();
    void select(int which);
    int getSelected() const { return selected; }

private:
    struct Row
    {
        juce::String label;
        std::unique_ptr<juce::Slider> slider;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
    };
    Row makeRow(const juce::String& label, const juce::String& paramId);
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> attachButton(juce::Button&, const juce::String& id);
    void tap();

    AmpsurdProcessor& proc;
    int selected = 0;
    std::array<juce::TextButton, 6> selector;
    // delay 1 / 2
    std::array<juce::TextButton, 2> dOn, dSync, dPing;
    std::array<juce::ComboBox, 2> dNote;
    std::array<std::array<Row, 4>, 2> dRows;   // TIME, FEEDBACK, LEVEL, TONE
    Row tempoRow;
    juce::TextButton tapButton { "TAP" };
    std::vector<double> taps;
    // reverb
    juce::TextButton rOn { "ON" };
    std::array<juce::TextButton, 5> rType;
    std::array<Row, 5> rRows;                   // DECAY, PRE-DELAY, TONE, LOW CUT, LEVEL
    // flanger
    juce::TextButton fOn { "ON" };
    std::array<Row, 4> fRows;                   // RATE, DEPTH, FEEDBACK, MIX
    // pitch (tunes the guitar before the amps)
    juce::TextButton pOn { "ON" };
    std::array<Row, 2> pRows;                   // SEMITONES, CENTS
    std::array<juce::TextButton, 4> pPreset;    // quick tunings
    // LOW END (HiMMP study, owner 2026-12-25): TIGHT LOW (the low band down on palm mutes) and LOW MONO (the output's lows)
    juce::TextButton tlOn { "TIGHT LOW" }, lmOn { "LOW MONO" };
    std::array<Row, 4> lRows;                   // AMOUNT, FREQ, SENS (TIGHT LOW), MONO BELOW (LOW MONO)
    float tlShown = 0.0f;                       // the reduction, falling slowly (the meter)
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>> buttonAtts;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>, 2> noteAtts;
    juce::String syncInfo;
};

// Chromatic tuner on the clean DI - the left column of the GLOBAL section.
class TunerPanel final : public juce::Component
{
public:
    explicit TunerPanel(AmpsurdProcessor&);
    void paint(juce::Graphics&) override;
    void resized() override;
    void refresh();

private:
    AmpsurdProcessor& proc;
    juce::TextButton muteButton { "MUTE OUTPUT" };
    juce::TextButton playerButton { "P1" }; // TWO PLAYERS: whose guitar the tuner listens to (P1 / P2)
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> muteAtt;
    ampsurd::PitchDetector::Result shown;
    std::array<double, 5> recentCents {};
    int recentCount = 0, lastNote = -1;
    double lastValidMs = 0.0;
};

class GlobalEqPanel final : public juce::Component
{
public:
    explicit GlobalEqPanel(AmpsurdProcessor&);
    void selectFx(int which) { fx.select(which); }
    void paint(juce::Graphics&) override;
    void resized() override;
    void refresh();
    std::function<void()> onClose;

private:
    AmpsurdProcessor& proc;
    TunerPanel tuner;
    EqGraph graph;
    FxSection fx;
    juce::TextButton eqOnButton { "EQ ON" }, flatButton { "FLAT" }, closeButton { "CLOSE" };
    EqCopyButton copyButton;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> eqOnAtt;

public:
    // CLOSE only when there is something to return to (Frankenstein)
    void setCloseVisible(bool v) { closeButton.setVisible(v); }
};

// IR editor for one slot: left = the cabinet IR (load / replace, IR ON, remove, file info),
// right = the IR's own 10-band EQ (same EQ as everywhere else, drawn a bit smaller).
class IrPanel final : public juce::Component, public juce::FileDragAndDropTarget
{
public:
    explicit IrPanel(AmpsurdProcessor&);
    void setSlot(int s);
    int getSlot() const { return slot; }
    void paint(juce::Graphics&) override;
    void resized() override;
    void refresh();
    std::function<void()> onClose;
    std::function<void(int)> onAmpsurdIrs;
    juce::Slider& getAttackKnob() { return attackKnob; }      // tests
    juce::TextButton& getExportButton() { return exportButton; } // AMPSURD IRs: the editor shows the IR map for this amp

    bool isInterestedInFileDrag(const juce::StringArray&) override;
    void filesDropped(const juce::StringArray&, int, int) override;

private:
    void chooseFile();
    AmpsurdProcessor& proc;
    int slot = -1;
    EqGraph graph;
    void exportIr();
    juce::TextButton ampsurdIrsButton { "AMPSURD IRs" }, loadButton { "LOAD IR" }, irOnButton { "IR ON" }, removeButton { "REMOVE IR" },
                     eqOnButton { "EQ ON" }, flatButton { "FLAT" }, closeButton { "CLOSE" }, exportButton { "EXPORT IR" };
    EqCopyButton copyButton;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> irOnAtt, eqOnAtt;
    // IR ATTACK (owner 2026-12-15): 0 = the IR as it is ... 5 ms = a softer pick attack
    juce::Slider attackKnob;
    // the knob shows the attack (owner 2026-12-16): right = 0 ms (full attack, the default), left = 5 ms (softest);
    // its value is 5 - ms, linked to the irAttack parameter by hand
    std::unique_ptr<juce::ParameterAttachment> attackAtt;
    double attackMs() const;
    juce::String exportMessage;
    std::unique_ptr<juce::FileChooser> chooser;
    AmpsurdProcessor::IrStatus shown;
    juce::String namName;
};

// Vertical GLOBAL EQ button at the right of the centre area; lit while the Global EQ is on.
class GlobalEqButton final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit GlobalEqButton(AmpsurdProcessor&);
    void paint(juce::Graphics&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseEnter(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }
    void refresh();
    std::function<void()> onClick;

private:
    AmpsurdProcessor& proc;
    bool shownOn = false, shownFlat = true;
    juce::String shownFx;
};

// ---------------------------------------------------------------------------------------------
// Noise gate (NS-2 style) - shown in the centre area while no amp is being edited.
class GatePanel final : public juce::Component
{
public:
    explicit GatePanel(AmpsurdProcessor&);
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void refresh();

private:
    juce::Rectangle<float> meterArea() const;
    float xForDb(float db) const;
    float dbForX(float x) const;

    AmpsurdProcessor& proc;
    juce::Slider thresholdSlider, decaySlider;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> thrAtt, decAtt;
    float level = 0.0f;
    float gain = 1.0f;
    bool draggingThreshold = false;
};

// "Create Frankenstein": the spectrum as a map of sections, each played by one amp.
class FrankensteinPanel final : public juce::Component
{
public:
    explicit FrankensteinPanel(AmpsurdProcessor&);
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void refresh();

private:
    int availableAmps = 0; // loaded + unmuted amps (limits the SECTIONS buttons)
    juce::Rectangle<float> mapArea() const;
    juce::Rectangle<float> bandArea() const;     // live note band under the map
    float xForHz(double hz) const;
    double hzForX(float x) const;
    int dividerAt(juce::Point<float>) const;     // visible divider index or -1
    void chooseAmpForSection(int visibleIndex);

    AmpsurdProcessor& proc;
    std::array<juce::TextButton, 4> sectionButtons { juce::TextButton { "2" }, juce::TextButton { "3" },
                                                     juce::TextButton { "4" }, juce::TextButton { "5" } };
    juce::TextButton exitButton { "EXIT" }, toneButton { "TONE" }, notesButton { "NOTES" };
    juce::Slider widthSlider;
    std::vector<float> spectrum;  // dB per column of the note band
    float noteHz = 0.0f;
    juce::String noteName;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> widthAtt;
    ampsurd::FrankensteinLayout layout;
    int dragDivider = -1, dragParam = -1, hoverDivider = -1;
};



// ---------------------------------------------------------------------------------------------
class LevelMeter final : public juce::Component, public juce::SettableTooltipClient
{
public:
    void setPeak(float linear);
    void paint(juce::Graphics&) override;

private:
    float level = 0.0f, hold = 0.0f;
    int holdCount = 0;
};

// Master section (bottom): NOISE GATE strip on top (always visible), then INPUT / OUTPUT / LIMIT and the
// FRANKENSTEIN / ROOT / DOUBLER / ENHANCE / GATE / BYPASS / MUTE buttons.
class MasterPanel final : public juce::Component
{
public:
    static constexpr int kGateRowH = 40;
    explicit MasterPanel(AmpsurdProcessor&);
    void paint(juce::Graphics&) override;
    void resized() override;
    void refresh();

private:
    AmpsurdProcessor& proc;
    juce::Slider inputSlider, outputSlider;
    juce::TextButton bypassButton { "BYPASS" }, gateButton { "GATE" }, frankButton { "FRANKENSTEIN" };
    juce::TextButton muteButton { "MUTE" }; // the whole output to silence; red when on
    juce::TextButton rootButton { "ROOT" }; // experimental module (only with AMPSURD_ROOT)
    juce::TextButton doublerButton { "DOUBLER" }; // experimental module (only with AMPSURD_DOUBLER)
    juce::TextButton enhanceButton { "ENHANCE" }; // quick help for a dull tone (owner 2026-12-02)
    juce::TextButton monoButton { "MONO" };       // checking the mix in mono (HiMMP study, owner 2026-12-25): not saved

public:
    std::function<void()> onRootClick; // the editor opens / closes the ROOT panel
    std::function<void()> onDoublerClick; // ... the DOUBLER panel
    std::function<void()> onEnhanceClick; // ... the ENHANCE panel
    std::function<void()> onFrankClick;   // the editor shows / switches FRANKENSTEIN (2026-10-28: a click while another view
                                          // was open only toggled it invisibly - a tester pressed it ~5x)

private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> gateAtt;
    LevelMeter inMeter, outMeterL, outMeterR; // output: left and right channel
    GatePanel gate;
    juce::Rectangle<int> controlsRow() const { return getLocalBounds().withTrimmedTop(kGateRowH); }
    // shown when only the OTHER interface input has a signal (guitar plugged into input 2, e.g.
    // the instrument jack of a Scarlett Solo): one click switches the guitar input
    juce::TextButton inputHint;
    int otherInputOnly = 0; // refresh ticks (30 Hz) with signal only on the other input
    int shownGuitarInput = -1;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> inAtt, outAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAtt;
    float limitDb = 0.0f;
    int limitHold = 0;
};

// ---------------------------------------------------------------------------------------------
// Undo / redo button: the usual curved arrow instead of text (same frame as the other buttons).
class ArrowButton final : public juce::TextButton
{
public:
    explicit ArrowButton(bool redoArrow) : redo(redoArrow) {}
    void paintButton(juce::Graphics&, bool highlighted, bool down) override;

private:
    bool redo;
};

class HeaderBar final : public juce::Component
{
public:
    explicit HeaderBar(AmpsurdProcessor&);
    void paint(juce::Graphics&) override;
    void resized() override;
    void refresh();
    std::function<void()> onShowLog; // settings menu -> Show log...
    std::function<void()> onToggleFullScreen; // settings menu -> Full screen (standalone app only; null in a DAW)
    std::function<void()> onToggleTwoPlayers; // settings menu -> Two players
    std::function<bool()> isFullScreen;
    std::function<void()> onMatchTone; // MATCH TONE: opens its window

    // SAVE AS writes what the chosen file type says: .ampsurd = the preset, .ampsurdpack = a pack (preset +
    // the NAM / IR files it uses + README, the same as PRESET -> Export pack). Public for the tests.
    bool saveAsFile(const juce::File& f, juce::String& error);
    static constexpr const char* kSaveAsPatterns = "*.ampsurd;*.ampsurdpack";

    // the AMPSURD logo (assets/brand/ampsurd_logo.svg, owner 2026-11-07) - where it is drawn (tests)
    juce::Rectangle<float> logoArea() const;
    bool hasLogo() const { return logo != nullptr; }

private:
    std::unique_ptr<juce::Drawable> logo;
    void showPresetMenu();
    void save(bool saveAs);
    void showSettings();

    void exportPack();
    void buildAmpDialog(); // settings menu: an AMPSURD amp from recordings
    void importPack();

    AmpsurdProcessor& proc;
    juce::TextButton presetButton, saveButton { "SAVE" }, saveAsButton { "SAVE AS" }, settingsButton;
    ArrowButton undoButton { false }, redoButton { true };
    juce::TextButton aButton { "A" }, bButton { "B" }, copyAbButton;
    juce::TextButton matchButton { "MATCH TONE" };
    std::unique_ptr<juce::FileChooser> chooser;
    juce::String presetName, status;
};

// ---------------------------------------------------------------------------------------------
// Player / recorder (standalone app only): backing track, guitar take, transport, save, bounce.
// Timeline of the player / recorder: backing track waveform above the guitar track waveform, a ruler,
// the playhead and the clips (recorded corrections) with draggable start / end edges.
// Click = go there, mouse wheel = zoom around the mouse, Shift + wheel (or horizontal) = scroll.
// A square with an X: deletes the track next to it (asks first).
class DeleteBox final : public juce::Button
{
public:
    DeleteBox() : juce::Button("delete") {}
    void paintButton(juce::Graphics&, bool highlighted, bool down) override;
};

// ARM of a recording track: a round switch, red when armed (REC records the armed tracks)
class ArmButton final : public juce::Button
{
public:
    ArmButton() : juce::Button("arm") { setClickingTogglesState(false); setWantsKeyboardFocus(false); }
    void paintButton(juce::Graphics&, bool highlighted, bool down) override;
};

class Timeline final : public juce::Component, private juce::ScrollBar::Listener
{
public:
    explicit Timeline(PlayerRecorder&);
    // the X before each track: the panel deletes (backing: removeBacking, a recording track: clearTake(track) - UNDO brings it back)
    std::function<void()> onDeleteBacking;
    std::function<void()> onDeleteDrums;
    juce::Button& deleteDrumsBox() { return delDrums; }      // tests
    juce::Button& confirmDeleteButton() { return confirmYes; }
    std::function<void(int track)> onDeleteTrack;
    std::function<void(int track)> onArm;     // the ARM switch of a recording track was clicked (also while recording)
    std::function<void(int track)> onInputSource;        // a track's name was clicked: choose its interface input
    std::function<juce::String(int track)> inputSourceName; // the interface input a track records ("" = none chosen)
    std::function<float(int lane)> meterLevel; // 0 backing, 1 + track: the level (gain) for the strip's meter
    // CLICK track (owner 2026-12-14): a thin lane above BACKING with the metronome's beats; its button decides
    // whether the click is part of saved files (SAVE AS, videos)
    std::function<void(bool)> onClickInFiles;
    juce::Rectangle<int> clickLane() const;
    // DRUMS track (owner 2026-12-14): the bars with the pattern each one plays; EDIT DRUMS / a click on the lane opens
    // the drum editor (at that bar's pattern; -1 = no bar)
    std::function<void(int bar)> onEditDrums;
    juce::Rectangle<int> drumsLane() const;
    juce::TextButton& getClickFilesButton() { return clickFiles; }
    // TEMPO / METER CHANGES (owner 2026-12-15): the TEMPO button / a click on the CLICK lane = a menu (a change at that
    // bar, remove it, IMPORT MIDI, remove all); onImportMidi = the player panel's MIDI import
    std::function<void()> onImportMidi;
    std::function<void(const juce::String&)> onTempoMessage; // the status line
    void tempoMenu(int bar);
    void askTempoChange(int bar);
    juce::TextButton& getTempoButton() { return tempoButton; }
    // VIDEO lane (owner 2026-12-04): shown under the tracks when the take has a video. Drag across it = choose a part
    // to cut (picture + sound, or picture only); drag a cut's edges; right-click a cut = remove / change it.
    std::function<void(const juce::String&)> onVideoEdited; // a cut was made / changed / removed (the status text)
    // phases 2 + 3: RE-FILM a part (video punch-in; withSound = the armed tracks are punched in too), add a video
    // (phone...) lined up by its sound (to <= from: no part chosen - it is only added). Camera video time.
    std::function<void(double fromVideo, double toVideo, bool withSound)> onRefilm;
    std::function<void(double fromVideo, double toVideo)> onAddVideo;
    // the strip left of each track (owner 2026-11-12: knobs on every track): lane 0 = BACKING, 1 + track;
    // columns: 0 name / input, 1 VOL knob, 2 PAN knob, 3 meter, 4 button (LOAD / LISTEN), 5 ARM, 6 delete
    juce::Rectangle<int> stripCell(int lane, int column) const;
    void repaintStrips() { repaint(0, 0, kLabelW, getHeight()); }
    void refreshDeleteBoxes(bool recording); // ~30 Hz from the panel: enabled when there is something to delete
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void zoom(double factor, double aroundSeconds);
    void zoomIn() { zoom(0.5, centreSeconds()); }
    void zoomOut() { zoom(2.0, centreSeconds()); }
    void fit();
    void followPlayhead();

private:
    static constexpr int kTracks = PlayerRecorder::kTracks;
    struct EdgeHit { int track = 0, clip = -1; bool start = true; };
    EdgeHit hitEdge(juce::Point<int>) const;
    double xToTime(float x) const { return viewStart + (double) (x - (float) laneArea().getX()) * secondsPerPixel; }
    float timeToX(double t) const { return (float) laneArea().getX() + (float) ((t - viewStart) / secondsPerPixel); }
    double centreSeconds() const { return viewStart + 0.5 * secondsPerPixel * laneArea().getWidth(); }
    static constexpr int kBoxW = 22;   // the delete box right before each track
    static constexpr int kLabelW = 332; // left column: the strips (name / input, VOL, PAN, meter, button, REAMP / PRINT, ARM, delete)
    juce::Rectangle<int> laneRect(int lane) const { return lane == 0 ? backingLane() : trackLane(lane - 1); }
    void askDelete(int which);         // 0 backing, 1 + track, kConfirmDrums: shows DELETE / CANCEL over that track
    static constexpr int kConfirmDrums = 100;
    juce::Rectangle<int> confirmLane() const;
    juce::Rectangle<int> laneArea() const { return getLocalBounds().withTrimmedLeft(kLabelW).withTrimmedBottom(kScrollH + 4); }
    static constexpr int kScrollH = 8; // half of the first version (owner, 2026-10-22)
    void scrollBarMoved(juce::ScrollBar*, double newRangeStart) override;
    void updateScrollBar();
    juce::Rectangle<int> rulerArea() const { return laneArea().removeFromTop(16); }
    juce::Rectangle<int> backingLane() const;
    juce::Rectangle<int> trackLane(int track) const; // 0 GUITAR, 1 INPUT 2
    juce::Rectangle<int> nameArea(int track) const;  // the track's name in the left column (INPUT 2: click = choose the input)
    void clampView();
    juce::Rectangle<int> clipRemoveBox(int track, int clip) const; // the X that removes a correction (empty: too narrow)

    PlayerRecorder& player;
    juce::ScrollBar scroll { false }; // wide horizontal bar under the tracks: drag to move along the song
    std::array<juce::Slider, kTracks> pans; // PAN of each recording track (knob in its strip)
    juce::Slider backPan;                   // the backing's balance
    juce::TextButton clickFiles { "NOT IN FILES" }; // the CLICK track: part of saved files or not
    static constexpr int kClickLaneH = 15, kDrumsLaneH = 15; // thin: the audio tracks keep their room
    juce::TextButton drumsEdit { "EDIT DRUMS" };
    juce::TextButton tempoButton { "TEMPO" };
    std::unique_ptr<juce::AlertWindow> tempoDialog;
    juce::String drumsShown;           // what the DRUMS lane shows (repaint when it changes)
    juce::String clickShown;
    juce::Rectangle<int> audioLanesArea() const; // under the ruler and the CLICK lane: BACKING, the tracks
    std::array<ArmButton, kTracks> arms;
    std::array<juce::TextButton, kTracks> reampButtons, printButtons; // REAMP / PRINT (owner 2026-12-30)
public:
    std::function<void(int track)> onReamp, onPrint;
    juce::TextButton& reampButtonForTest(int t) { return reampButtons[(size_t) t]; }
private:
    DeleteBox delBacking, delDrums; // delDrums: the whole drum track (patterns + song; the tempo changes stay)
    std::array<DeleteBox, kTracks> delTracks;
    juce::TextButton confirmYes { "DELETE" }, confirmNo { "CANCEL" };
    int confirming = -1;              // which track asks "delete?" (-1 none)
    double viewStart = 0.0, secondsPerPixel = 0.02;
    bool fitted = false;
    EdgeHit hover, drag;
    double dragTime = 0.0;
    // the VIDEO lane
    static constexpr int kVideoLaneH = 30; // pictures of the video in it (the audio lanes keep most of the room)
    bool videoLaneShown = false;
    juce::Rectangle<int> videoLane() const { return laneArea().removeFromBottom(kVideoLaneH); }
    struct CutHit { int index = -1; bool start = true; };
    CutHit hitCut(juce::Point<int>) const;
    CutHit cutHover, cutDrag;
    double cutDragTime = 0.0;          // video time of the dragged edge
    bool selecting = false;
    double selFrom = 0.0, selTo = 0.0; // the part being chosen (song seconds)
    // REPEAT (owner 2027-01-02): drag on the ruler = the part that repeats; a click there = go there as before
    bool loopDragging = false;
    double loopDragFrom = 0.0, loopDragTo = 0.0;
public:
    std::function<void()> onLoopChanged; // the panel: REPEAT's text / status
private:
    void videoRangeMenu(double fromSong, double toSong);
    void cutMenu(int index);
    void applyCuts(std::vector<ampsurd::video::Cut> cuts, const juce::String& what);
    int hitUse(juce::Point<int>) const; // the other picture shown there (index into the uses, -1 none)
    void useMenu(int index);
    void laneMenu();                    // right-click on the lane where nothing is
    void applyPictures(std::vector<ampsurd::video::Angle> angles, std::vector<ampsurd::video::Use> uses, const juce::String& what);
    VideoThumbs thumbs;
public:
    void updateVideoLane(); // ~30 Hz from the panel: the lane appears / goes with the take's video
};

class PlayerPanel final : public juce::Component
{
public:
    PlayerPanel(AmpsurdProcessor&, PlayerRecorder&);
    ~PlayerPanel() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void refresh();
    void twoPlayersChanged(bool on); // TWO PLAYERS switched: INPUT 2 = player 2 (asks for the input if none is chosen)
    std::function<void(bool)> onSetTwoPlayers; // INPUT 2's input menu: TWO PLAYERS on / off (the editor does it)
    void recordPressed(bool fromCameraWindow = false); // REC (player, camera window) and the R key: audio take / punch, or a VIDEO take (VIDEO on)
    std::function<void()> onClose;
    std::function<bool(const juce::KeyPress&)> onKey; // the main window's keys, also from the camera window
    bool keyPressed(const juce::KeyPress& k) override { return onKey && onKey(k); } // (also in the RECORDER window)
    // a video take that STOP (Space, the camera window) ended is finished and saved also while the player panel
    // is closed (owner 2026-11-29: a 25-minute take stopped with the panel closed kept the camera / screen
    // recording, and closing the app then lost it). The editor calls this every tick.
    void checkVideoTake();
    bool isVideoTakeRunning() const { return videoRecording; }
    void backgroundTick(); // the player panel is closed: keeps the video take and the camera window up to date
    // a video take is recording, or its video is still being made: the app must not quit yet
    float videoSaveProgress() const { return saveProgress != nullptr && videoSavesRunning > 0 ? saveProgress->load() : -2.0f; }
    bool videoWorkPending() const { return videoRecording || demoRecording || videoSavePending || videoCorrectionPending || videoMixing || videoSavesRunning > 0; }
    void endVideoTakeForQuit(); // quitting: a running video take ends (and is saved)

private:
    void loadBacking();
    void saveAs();
    void saveVideo();
    void setVideo(bool on);   // VIDEO on: camera window + camera; off: both closed
    void finishVideoTake();   // after a video take stopped: the camera file joins the take
    void startVideoTake();    // camera file + recording from STOP
    // SESSION RECORDING (owner 2027-01-01): REC SESSION films the screen (and / or the camera) with exactly what
    // AMPSURD plays - live, REAMP, jumps, tone changes - until STOP SESSION; tracks untouched; its own MP4
    void startDemoVideo();
    void finishDemoVideo();
    bool demoRecording = false;
    juce::TextButton sessionButton { "REC SESSION" };
    juce::TextButton repeatButton { "REPEAT" }; // owner 2027-01-02: REAPER's toggle repeat
    double sessionStartMs = 0.0;
    void setStatus(const juce::String& s);
    void armPressed(int track);        // the ARM switch of GUITAR / INPUT 2
    void chooseInput2(bool armAfter);  // which interface input INPUT 2 records (a menu)
    juce::String input2Name() const;   // its name, "" = none chosen / not available
    void chooseGuitarInput();          // which interface input the guitar (PLAYER 1) is on (a menu)
    juce::String guitarInputName() const;

    AmpsurdProcessor& proc;
    PlayerRecorder& player;
    Timeline timeline;
    juce::TextButton startButton { "|<" }, playButton { "PLAY" }, pauseButton { "PAUSE" }, stopButton { "STOP" }, recButton { "REC" },
                     zoomOutButton { "-" }, zoomInButton { "+" }, fitButton { "FIT" },
                     loadButton { "LOAD BACKING" }, removeButton { "REMOVE" }, saveButton { "SAVE AS..." }, bounceButton { "BOUNCE" },
                     closeButton { "CLOSE" };
    juce::Slider backVol, takeVol, input2Vol, offset;
    juce::ComboBox formatBox, rateBox, contentBox;
    // metronome row: CLICK, tempo (shared with delay SYNC), TAP, time signature, volume, count-in
    void applyMetronome();
    juce::TextButton clickButton { "CLICK" }, tapButton { "TAP" };
    juce::TextButton listenButton { "LISTEN" }; // INPUT 2 on the speakers or not (a mic would feed back)
    juce::TextButton twoPlayersButton { "2 PLAYERS" }; // TWO PLAYERS on / off, above the strips (owner 2026-11-12: easy to find)
    void setInput2Listen(bool on);
    juce::Slider bpmSlider, clickVol;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> bpmAtt;
    juce::ComboBox meterBox, countInBox, soundBox;
    // less dense (owner 2026-12-25): the metronome's settings and OFFSET in a sheet opened from the bottom row, the
    // file actions (SAVE AS with its format, BOUNCE, PROJECTS) in one FILE menu, the REC hint behind a "?"
    struct Sheet final : public juce::Component
    {
        std::function<void(juce::Graphics&)> painter;
        std::function<void()> layout;
        void paint(juce::Graphics& g) override { if (painter) painter(g); }
        void resized() override { if (layout) layout(); }
    };
    Sheet metroSheet;
    juce::TextButton dockButton;
public:
    // the recorder in its own window or in the centre of the main window (owner 2026-12-30)
    std::function<void()> onDockToggle;
    void setDocked(bool docked)
    {
        dockButton.setButtonText(docked ? "WINDOW" : "DOCK");
        dockButton.setTooltip(docked ? "Open the recorder in its own window (the amps and GLOBAL stay free in the main window)"
                                     : "Put the recorder back into the centre of the main window");
    }
private:
    juce::TextButton metroButton, fileButton { "FILE" }, helpButton { "?" }, sheetDoneButton { "DONE" };
    void showMetroSheet(bool on);
    void showFileMenu();
    void saveAsDialog(); // the format / rate / content, then the file
public:
    bool isMetroSheetOpen() const { return metroSheet.isVisible(); } // tests
    void openMetroSheetForTest(bool on) { showMetroSheet(on); }
private:
    std::vector<double> taps;
    juce::Rectangle<int> beatArea;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::String status;
    float backLevel = 0.0f, takeLevel = 0.0f, input2Level = 0.0f;
    juce::Rectangle<int> backMeter, takeMeter, input2Meter, statusArea, infoArea;
    int input2Check = 0;               // the INPUT 2 device input is checked about once a second
    // PROJECTS (owner 2026-12-09): the player's state is saved by itself (Recordings/Projects) - PROJECTS opens any of
    // them again, also after AMPSURD was closed
    juce::TextButton projectsButton { "PROJECTS" };
    juce::File projectFile;            // the project being saved to (none: a new one when something is recorded / loaded)
    juce::String lastProjectXml;       // what was saved last (unchanged = not written again)
    juce::StringArray lastProjectFiles;
    int projectCheck = 0;
    void autosaveProject();
    void showProjects();
    void openProjectFile(const juce::File& f);
    // VIDEO takes (camera in its own window)
    juce::TextButton videoButton { "VIDEO" };
    juce::TextButton editVideoButton { "EDIT VIDEO" }; // the video editor (camera window, EDIT tab)
    VideoCapture camera;
    VideoCapture camera2; // CAMERA 2 (phase 3): films with the first camera; on the VIDEO lane "Show CAM 2 here"
    // RE-FILM (video punch-in, phase 2): the take plays from 3 s before the part, the camera films it again
    struct Refilm
    {
        bool active = false;
        double from = 0.0, to = 0.0; // camera video time
        bool withSound = false, punched = false, punchedOut = false;
        double reached = -1.0;       // how far it played (camera video time)
    };
    Refilm refilm;
    void startRefilm(double fromVideo, double toVideo, bool withSound);
    void updateRefilm(); // ~30 Hz: punch in / out, the end
    void finishRefilm();
    void addVideo(double fromVideo, double toVideo); // a phone video, lined up by its sound
    bool addingVideo = false;
    ScreenCapture screenCap; // SCREEN BOX: the screen recorded with a video take
    juce::String screenProblem; // why the last video take has no screen (shown when it is saved)
    std::unique_ptr<CameraWindow> cameraWindow;
    std::unique_ptr<DrumWindow> drumWindow; // DRUMS (owner 2026-12-14)
    void openDrums(int bar);
    void importMidi(); // IMPORT MIDI (owner 2026-12-15): the tempo / meter changes of a MIDI file
    bool videoRecording = false;
    // saving a video take: the sound is mixed first (videoMixing: the take must stay as it is), then the MP4 is made
    // in the background - a new video take may start meanwhile (owner 2026-11-14: after a 24-minute take REC did
    // nothing for 4 minutes)
    bool videoMixing = false;
    bool videoSavePending = false; // the take ended, its save starts once the camera file is complete
    bool videoCorrectionPending = false; // a correction was punched into the video take: save the video again after STOP
    int videoSavesRunning = 0;
    std::shared_ptr<std::atomic<float>> saveProgress; // the newest save's MP4 progress (0..1, -1 = mixing the sound)
    int shownSaveProgress = -2;
    void showSaveProgress();
    juce::Array<juce::File> videosBeingSaved; // camera files of takes whose MP4 is being made
    int videoActivity = -1; // the log's "at the same time" for dropouts during a video take (camera / screen use the CPU)
    double replaceArmedAt = -1.0;
    juce::File lastSavedVideo;
    juce::File savedTakeVideo; // the take's camera file whose MP4 has been saved: a new video take needs no REPLACE?
};

// ---------------------------------------------------------------------------------------------
// The five-headed AMPSURD dragon drawn faintly behind the UI (concept: project doc DRAGON_BACKGROUND).
// Body layer + one head per slot: asleep (empty slot), awake (capture loaded), red eye (SOLO / EDIT).
// Composed once into a cached image; redrawn only when a head changes. Art: assets/dragon (2x).
class DragonLayer
{
public:
    enum HeadState { asleep = 0, awake = 1, redEye = 2 };
    DragonLayer();
    // true when something changed (the caller repaints)
    bool setStates(const std::array<int, 5>& states);
    void draw(juce::Graphics&, juce::Rectangle<float> area) const;     // lines (under everything)
    void drawEyes(juce::Graphics&, juce::Rectangle<float> area) const; // red eyes (SOLO / EDIT)
    static constexpr float kStrength = 0.095f; // white lines at ~10 % = the light grey ink of the concept

private:
    void rebuild();
    juce::Image body;
    std::array<std::array<juce::Image, 2>, 5> heads;
    juce::Image cache;
    std::array<int, 5> states { -1, -1, -1, -1, -1 };
};

// ---------------------------------------------------------------------------------------------
// "BROUGHT TO YOU BY" + three equal logo areas. Logos are read from the embedded assets
// plugin/assets/logos/logo_1|2|3.(svg|png); until they exist, clean placeholders are drawn.
class BrandingFooter final : public juce::Component, public juce::SettableTooltipClient
{
public:
    BrandingFooter();
    void paint(juce::Graphics&) override;
    void resized() override;
    void setCpuText(const juce::String& t) { if (t != cpuText) { cpuText = t; repaint(); } }
    std::function<void()> onCpuClicked; // DROPOUTS / CPU: opens the log
    void mouseUp(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;

    static constexpr const char* kShopUrl = "https://www.ampsurd.com/";

private:
    juce::Rectangle<int> logoArea() const; // "BROUGHT TO YOU BY" + the three logos
    std::array<std::unique_ptr<juce::Drawable>, 3> logos;
    juce::TextButton shopButton { "BUY AMPSURD AMP PACKS" };
    juce::String cpuText;
};

} // namespace ampsurd::ui
