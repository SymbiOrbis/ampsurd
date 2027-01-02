#include "Components.h"

#include "../AmpProfileFile.h"
#include "SaveDialog.h"

#include "BinaryData.h"
#include "../UpdateCheck.h"
#include "../player/VideoMux.h"
#include "../player/VideoTools.h"

#include <cstring>
#include <limits>

namespace ampsurd::ui
{
using namespace colours;

namespace
{
juce::RangedAudioParameter* param(AmpsurdProcessor& p, const juce::String& id) { return p.params.getParameter(id); }

float paramValue(AmpsurdProcessor& p, const juce::String& id)
{
    if (auto* v = p.params.getRawParameterValue(id)) return v->load();
    return 0.0f;
}

void setParamValue(AmpsurdProcessor& p, const juce::String& id, float value)
{
    if (auto* rp = param(p, id)) rp->setValueNotifyingHost(rp->convertTo0to1(value));
}

bool isLoadedState(AmpsurdProcessor::SlotState s)
{
    return s == AmpsurdProcessor::SlotState::loaded || s == AmpsurdProcessor::SlotState::loading;
}

void drawLabel(juce::Graphics& g, const juce::String& t, juce::Rectangle<int> r, juce::Colour c,
               juce::Justification j = juce::Justification::centredLeft, float size = 11.0f)
{
    g.setColour(c);
    g.setFont(Fonts::get().label(size));
    g.drawText(t, r, j, false);
}

// ---- AMPSURD tones (.ampsurdtone): one amp's sound, shared by the slot menu, LOAD NAM, drops and EDIT ----
void loadToneInto(AmpsurdProcessor& proc, int slot, const juce::File& f)
{
    juce::String err;
    if (!proc.loadTone(slot, f, err))
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Load tone", err);
}

// the system's save window: any folder / name (the system asks before replacing a file)
void saveToneAs(AmpsurdProcessor& proc, int slot, const juce::String& name)
{
    static std::unique_ptr<juce::FileChooser> chooser;
    AmpsurdProcessor::getToneFolder().createDirectory();
    const auto start = AmpsurdProcessor::getToneFolder().getChildFile((name.isNotEmpty() ? name : juce::String("Tone")) + ".ampsurdtone");
    chooser = std::make_unique<juce::FileChooser>("Save the tone of amp " + juce::String(slot + 1), start, "*.ampsurdtone");
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                             | juce::FileBrowserComponent::warnAboutOverwriting,
                         [&proc, slot](const juce::FileChooser& fc) {
                             auto f = fc.getResult();
                             if (f == juce::File()) return;
                             if (!f.hasFileExtension(".ampsurdtone")) f = f.withFileExtension(".ampsurdtone");
                             juce::String err;
                             if (!proc.saveTone(slot, f, err))
                                 juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Save tone", err);
                         });
}

void saveToneDialog(AmpsurdProcessor& proc, int slot, juce::Component* parent)
{
    auto* w = new juce::AlertWindow("Save tone", "Name of this tone (amp " + juce::String(slot + 1)
                                        + ": capture, pedals, IR, EQs, INPUT / OUTPUT):", juce::MessageBoxIconType::NoIcon, parent);
    w->addTextEditor("name", proc.getSlotStatus(slot).fileName);
    w->addButton("SAVE", 1, juce::KeyPress(juce::KeyPress::returnKey));
    // SAVE AS... (owner 2026-11-09): the user picks the folder and the name; SAVE = quickly into the Tones folder
    w->addButton("SAVE AS...", 2);
    w->addButton("CANCEL", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    w->enterModalState(true, juce::ModalCallbackFunction::create([&proc, slot, w, parent](int result) {
        if (result == 0) return;
        const auto name = juce::File::createLegalFileName(w->getTextEditorContents("name").trim());
        if (result == 2)
        {
            juce::Timer::callAfterDelay(150, [&proc, slot, name] { saveToneAs(proc, slot, name); });
            return;
        }
        if (name.isEmpty()) return;
        const auto f = AmpsurdProcessor::getToneFolder().getChildFile(name + ".ampsurdtone");
        auto doSave = [&proc, slot, f] {
            juce::String err;
            if (!proc.saveTone(slot, f, err))
                juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Save tone", err);
        };
        if (f.existsAsFile())
            juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::QuestionIcon, "Save tone", "\"" + name + "\" exists already. Replace it?",
                                               "REPLACE", "CANCEL", parent, juce::ModalCallbackFunction::create([doSave](int ok) { if (ok == 1) doSave(); }));
        else doSave();
    }), true);
}

void chooseToneFile(AmpsurdProcessor& proc, int slot)
{
    static std::unique_ptr<juce::FileChooser> chooser;
    AmpsurdProcessor::getToneFolder().createDirectory();
    chooser = std::make_unique<juce::FileChooser>("Load a tone into amp " + juce::String(slot + 1), AmpsurdProcessor::getToneFolder(), "*.ampsurdtone");
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [&proc, slot](const juce::FileChooser& fc) {
        const auto f = fc.getResult();
        if (f.existsAsFile()) loadToneInto(proc, slot, f);
    });
}

// the TONE menu: saved tones (click = load), save, load from a file, the folder
void showToneMenu(AmpsurdProcessor& proc, int slot, juce::Component* target)
{
    juce::PopupMenu m;
    const auto tones = AmpsurdProcessor::listTones();
    const bool hasCapture = proc.getSlotStatus(slot).state == AmpsurdProcessor::SlotState::loaded;
    m.addSectionHeader("TONES (load into amp " + juce::String(slot + 1) + ")");
    if (tones.isEmpty()) m.addItem(-1, "(none yet - save one below)", false);
    for (int i = 0; i < tones.size(); ++i) m.addItem(100 + i, tones[i].getFileNameWithoutExtension());
    m.addSeparator();
    m.addItem(1, "Save this amp's tone as...", hasCapture);
    m.addItem(2, "Load a tone from a file...");
    m.addItem(3, "Open the tones folder");
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(target),
                    [&proc, slot, tones, sp = juce::Component::SafePointer<juce::Component>(target)](int r) {
                        if (r >= 100 && r - 100 < tones.size()) loadToneInto(proc, slot, tones[r - 100]);
                        // dialogs a moment after the menu has closed (macOS)
                        else if (r == 1) juce::Timer::callAfterDelay(150, [&proc, slot, sp] { saveToneDialog(proc, slot, sp.getComponent()); });
                        else if (r == 2) juce::Timer::callAfterDelay(150, [&proc, slot] { chooseToneFile(proc, slot); });
                        else if (r == 3) { AmpsurdProcessor::getToneFolder().createDirectory(); AmpsurdProcessor::getToneFolder().revealToUser(); }
                    });
}
} // namespace

// =============================================================================================
// FilenameLayout
// =============================================================================================
juce::StringArray FilenameLayout::wrap(const juce::String& text, const juce::Font& font, float maxWidth, int maxLines,
                                       bool& truncated)
{
    truncated = false;
    auto width = [&](const juce::String& s) { return juce::GlyphArrangement::getStringWidth(font, s); };

    // tokens end after a natural break character; the characters themselves are kept unchanged
    juce::StringArray tokens;
    juce::String cur;
    for (auto c : text)
    {
        cur += juce::String::charToString(c);
        if (c == '_' || c == '-' || c == ' ' || c == '.' || c == '(' || c == ')')
        {
            tokens.add(cur);
            cur.clear();
        }
    }
    if (cur.isNotEmpty()) tokens.add(cur);

    juce::StringArray lines;
    juce::String line;
    auto pushLine = [&] { lines.add(line.trimEnd()); line.clear(); };

    for (auto tok : tokens)
    {
        if (width(line + tok) <= maxWidth || line.isEmpty())
        {
            if (line.isEmpty() && width(tok) > maxWidth)
            {
                // a single token wider than the line: break between characters
                for (auto c : tok)
                {
                    const auto ch = juce::String::charToString(c);
                    if (width(line + ch) > maxWidth && line.isNotEmpty()) pushLine();
                    line += ch;
                }
            }
            else
                line += tok;
        }
        else
        {
            pushLine();
            if (width(tok) > maxWidth)
            {
                for (auto c : tok)
                {
                    const auto ch = juce::String::charToString(c);
                    if (width(line + ch) > maxWidth && line.isNotEmpty()) pushLine();
                    line += ch;
                }
            }
            else
                line = tok;
        }
    }
    if (line.isNotEmpty()) pushLine();

    if (lines.size() > maxLines)
    {
        truncated = true;
        lines.removeRange(maxLines, lines.size() - maxLines);
        auto last = lines[maxLines - 1];
        const juce::String ell = juce::String::charToString((juce::juce_wchar) 0x2026);
        while (last.isNotEmpty() && width(last + ell) > maxWidth)
            last = last.dropLastCharacters(1);
        lines.set(maxLines - 1, last + ell);
    }
    return lines;
}

FilenameLayout::Fit FilenameLayout::fit(const juce::String& text, juce::Rectangle<float> area)
{
    // the whole name if at all possible (owner 2026-11-06): the font gets smaller (down to 13 pt) before anything is cut
    Fit f;
    for (float size = kFontSize;; size -= 1.0f)
    {
        f.size = size;
        f.lineHeight = kLineHeight * size / kFontSize;
        const int maxLines = juce::jmin(kMaxLines, juce::jmax(1, (int) (area.getHeight() / f.lineHeight)));
        f.lines = wrap(text, Fonts::get().semibold(size), area.getWidth(), maxLines, f.truncated);
        if (!f.truncated || size <= 13.0f) return f;
    }
}

void FilenameLayout::draw(juce::Graphics& g, const juce::String& text, juce::Rectangle<float> area, juce::Colour colour)
{
    const auto f = fit(text, area);
    const auto& lines = f.lines;
    const float lineH = f.lineHeight;
    const auto font = Fonts::get().semibold(f.size);
    const float blockH = (float) lines.size() * lineH;
    float y = area.getCentreY() - blockH * 0.5f;
    g.setFont(font);
    g.setColour(colour);
    for (const auto& l : lines)
    {
        g.drawText(l, juce::Rectangle<float>(area.getX(), y, area.getWidth(), lineH), juce::Justification::centred, false);
        y += lineH;
    }
}

// =============================================================================================
// MixFader
// =============================================================================================
MixFader::MixFader(AmpsurdProcessor& p, int s) : proc(p), slot(s) {}

juce::Rectangle<float> MixFader::trackArea() const
{
    return getLocalBounds().toFloat().reduced(0.0f, 8.0f);
}

float MixFader::valueFromY(float y) const
{
    const auto t = trackArea();
    return juce::jlimit(0.0f, 100.0f, (t.getBottom() - y) / t.getHeight() * 100.0f);
}

void MixFader::paint(juce::Graphics& g)
{
    const bool enabled = isEnabled();
    const auto t = trackArea();
    const float cx = t.getCentreX();
    const float v = enabled ? paramValue(proc, AmpsurdProcessor::slotParamId(slot, "mix")) : 0.0f;
    const float y = t.getBottom() - v / 100.0f * t.getHeight();

    // scale ticks every 25 %
    g.setColour(line);
    for (int i = 0; i <= 4; ++i)
    {
        const float ty = t.getBottom() - (float) i * t.getHeight() / 4.0f;
        g.fillRect(cx - 9.0f, ty - 0.5f, 4.0f, 1.0f);
        g.fillRect(cx + 5.0f, ty - 0.5f, 4.0f, 1.0f);
    }
    g.fillRect(cx - 0.5f, t.getY(), 1.0f, t.getHeight());
    if (!enabled)
        return;
    const bool muted = proc.isSlotMuted(slot); // MUTE: the fader sits at 0 % (dimmed) until un-muted
    g.setColour(textDim);
    g.fillRect(cx - 1.0f, y, 2.0f, t.getBottom() - y);
    g.setColour(muted ? textFaint : text);
    g.fillRoundedRectangle(cx - 12.0f, y - 4.0f, 24.0f, 8.0f, 1.5f);
    g.setColour(background);
    g.fillRect(cx - 8.0f, y - 0.5f, 16.0f, 1.0f);
}

void MixFader::mouseDown(const juce::MouseEvent& e)
{
    if (!isEnabled() || proc.isSlotMuted(slot)) return; // muted: un-mute to change the share
    dragging = true;
    proc.beginMixGesture(slot);
    proc.setMixLinked(slot, valueFromY((float) e.position.y));
    repaint();
}

void MixFader::mouseDrag(const juce::MouseEvent& e)
{
    if (!dragging) return;
    proc.setMixLinked(slot, valueFromY((float) e.position.y));
}

void MixFader::mouseUp(const juce::MouseEvent&)
{
    if (!dragging) return;
    dragging = false;
    proc.endMixGesture(slot);
}

void MixFader::mouseDoubleClick(const juce::MouseEvent&)
{
    if (!isEnabled() || proc.isSlotMuted(slot)) return; // muted: un-mute to change the share
    // equal share of all loaded slots
    int loaded = 0;
    for (int s = 0; s < AmpsurdProcessor::kNumSlots; ++s)
        if (isLoadedState(proc.getSlotStatus(s).state) && !proc.isSlotMuted(s)) ++loaded;
    proc.beginMixGesture(slot);
    proc.setMixLinked(slot, 100.0f / (float) juce::jmax(1, loaded));
    proc.endMixGesture(slot);
}

void MixFader::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    if (!isEnabled() || proc.isSlotMuted(slot)) return; // muted: un-mute to change the share
    const float v = paramValue(proc, AmpsurdProcessor::slotParamId(slot, "mix"));
    proc.beginMixGesture(slot);
    proc.setMixLinked(slot, v + (w.deltaY > 0 ? 1.0f : -1.0f));
    proc.endMixGesture(slot);
}

// =============================================================================================
// SlotComponent
// =============================================================================================
SlotComponent::SlotComponent(AmpsurdProcessor& p, int s) : proc(p), slot(s), fader(p, s)
{
    {
        const char* ids[4] { "ampGain", "ampBass", "ampMid", "ampTreble" };
        const char* tips[4] { "GAIN of this AMPSURD amp: moves between its gain captures, like the amp's own knob, shown as its clock position - it turns only over the recorded positions (e.g. 9:00 to 15:00). Double-click: 12:00",
                              "BASS of this AMPSURD amp: the amp's own tone control, measured (0-10, noon = 5). Double-click: 5",
                              "MID of this AMPSURD amp: the amp's own tone control, measured (0-10, noon = 5). Double-click: 5",
                              "TREBLE of this AMPSURD amp: the amp's own tone control, measured (0-10, noon = 5). Double-click: 5" };
        for (int k = 0; k < 4; ++k)
        {
            auto& kn = ampKnobs[(size_t) k];
            kn.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            kn.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
            kn.setPopupDisplayEnabled(true, true, nullptr);
            kn.setDoubleClickReturnValue(true, 5.0);
            kn.setWantsKeyboardFocus(false);
            kn.setTooltip(tips[k]);
            addChildComponent(kn);
            ampKnobAtt[(size_t) k] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(p.params, AmpsurdProcessor::slotParamId(s, ids[k]), kn);
        }
    }
    for (auto* b : { &loadButton, &editButton, &irButton, &soloButton, &muteButton, &removeButton })
        addAndMakeVisible(*b);
    addChildComponent(saveToneButton);
    saveToneButton.setWantsKeyboardFocus(false);
    saveToneButton.setTooltip("Save this amp as a tone (.ampsurdtone): capture, pedals, IR, EQs, INPUT / OUTPUT");
    saveToneButton.onClick = [this] { saveToneDialog(proc, slot, this); };
    // the part being edited (EDIT or IR open) is red like CLOSE, not white (owner 2026-12-18)
    editButton.getProperties().set("redWhenOn", true);
    irButton.getProperties().set("redWhenOn", true);
    irButton.onClick = [this] { if (onIrClicked) onIrClicked(slot); };
    irButton.setTooltip("Cabinet IR for this amp: load, bypass, IR EQ");
    removeButton.setTooltip("Remove the capture (and its IR) from this slot - click twice");
    removeButton.onClick = [this] {
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (removeArmedAt > 0.0 && now - removeArmedAt < 3000.0)
        {
            removeArmedAt = -1.0;
            removeButton.setButtonText("REMOVE");
            proc.unloadCapture(slot);
        }
        else
        {
            removeArmedAt = now;
            removeButton.setButtonText("SURE?");
        }
    };
    for (int k = 0; k < AmpsurdProcessor::kNumPedals; ++k)
    {
        auto& b = pedalButtons[(size_t) k];
        b.setButtonText("PEDAL " + juce::String(k + 1));
        b.setClickingTogglesState(true);
        b.setWantsKeyboardFocus(false);
        addChildComponent(b);
        pedalAtt[(size_t) k] = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
            p.params, AmpsurdProcessor::slotParamId(s, ("ped" + juce::String(k + 1) + "On").toRawUTF8()), b);
    }
    addAndMakeVisible(fader);
    soloButton.setClickingTogglesState(true);
    muteButton.setClickingTogglesState(true);
    soloAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.params, AmpsurdProcessor::slotParamId(s, "solo"), soloButton);
    muteAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.params, AmpsurdProcessor::slotParamId(s, "mute"), muteButton);
    loadButton.onClick = [this] { chooseFile(); };
    editButton.onClick = [this] { if (onEditClicked) onEditClicked(slot); };
    loadButton.setTooltip("Load a .nam capture (or drop a file onto this slot)");
    soloButton.setTooltip("Hear only the soloed amps");
    muteButton.setTooltip("Silence this amp: its fader goes to 0 % and the others show their real shares. "
                          "Un-muting brings its previous share back");
    editButton.setTooltip("Open EQ, alignment and INPUT / OUTPUT level for this amp");
    // ECO: run the A2 Lite model (less CPU) - only for captures that contain one
    addAndMakeVisible(ecoButton);
    ecoButton.setClickingTogglesState(true);
    ecoAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.params, AmpsurdProcessor::slotParamId(s, "eco"), ecoButton);
    ecoButton.setTooltip("ECO: play the A2 Lite version of this capture - less CPU, slightly less detail. "
                         "Available only for captures that contain a Lite model (slimmable A2).");
    // this amp's own noise gate: lit = on; THRESHOLD and DECAY in EDIT (after the amp)
    addAndMakeVisible(gateButton);
    gateButton.setClickingTogglesState(true);
    gateButton.setWantsKeyboardFocus(false);
    gateAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.params, AmpsurdProcessor::slotParamId(s, "gateOn"), gateButton);
    gateButton.setTooltip("GATE: this amp's own noise gate, lit = on (in addition to the NOISE GATE below, which works on the whole sound). "
                          "Its THRESHOLD and DECAY are in EDIT, after the amp");
    // TWO PLAYERS: whose amp this is (only shown while TWO PLAYERS is on)
    addChildComponent(playerButton);
    playerButton.setClickingTogglesState(true);
    playerButton.setWantsKeyboardFocus(false);
    playerAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.params, AmpsurdProcessor::slotParamId(s, "player2"), playerButton);
    playerButton.setTooltip("TWO PLAYERS: whose amp this is. P1 = player 1 (the guitar input), P2 = player 2 (input 2). "
                            "Click to switch. Each player hears only their own amps' sound");

    panSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    panSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    panSlider.setDoubleClickReturnValue(true, 0.0);
    panSlider.setTooltip("PAN: place this amp in the stereo field (double-click = centre)");
    panSlider.setMouseDragSensitivity(220);
    addAndMakeVisible(panSlider);
    panAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(p.params, AmpsurdProcessor::slotParamId(s, "pan"), panSlider);
    // the value can be typed: click it, enter L30 / R20 / C (or -30 / 20 / 0), Enter
    panValue.setEditable(true, true, false);
    panValue.setJustificationType(juce::Justification::centredRight);
    panValue.setFont(Fonts::get().medium(12.0f));
    panValue.setBorderSize({ 0, 0, 0, 0 });
    panValue.setTooltip("PAN value: click and type L30, R20 or C, then Enter");
    panValue.onTextChange = [this] {
        const auto t = panValue.getText().trim().toUpperCase();
        if (t.isEmpty()) { updatePanText(); return; }
        double v = 0.0;
        if (!t.startsWith("C"))
        {
            v = t.retainCharacters("0123456789.").getDoubleValue();
            if (t.containsChar('L') || t.startsWith("-")) v = -v;
        }
        panSlider.setValue(juce::jlimit(-100.0, 100.0, (double) juce::roundToInt(v)), juce::sendNotificationSync);
        updatePanText();
    };
    addAndMakeVisible(panValue);
    panSlider.onValueChange = [this] { updatePanText(); repaint(panArea()); };
    updatePanText();
}

void SlotComponent::updatePanText()
{
    const int v = juce::roundToInt(panSlider.getValue());
    panValue.setText(v == 0 ? juce::String("C") : (v < 0 ? "L" : "R") + juce::String(std::abs(v)), juce::dontSendNotification);
}

juce::Rectangle<int> SlotComponent::panArea() const
{
    // one row under the filename, left of the fader
    return { 14, getHeight() - 14 - 28 - 6 - 28 - 10 - 22, getWidth() - 14 - 14 - 44, 22 };
}

SlotComponent::~SlotComponent() = default;

// Slot layout (300 px high): number + % / filename (+ IR line) and fader / PAN / two button rows.
juce::Rectangle<int> SlotComponent::nameArea() const
{
    if (ampShown && !nameExpanded) return { 14, 40, getWidth() - 14 - 14 - 44, 52 }; // an AMPSURD amp: the knobs are under the name
    // pedals: their names and PEDAL buttons are under the name (an expanded amp name stops above the buttons)
    if (anyPedalShown()) return { 14, 40, getWidth() - 14 - 14 - 44, ampShown ? 106 : 90 };
    return { 14, 40, getWidth() - 14 - 14 - 44, 128 };
}

void SlotComponent::setNameExpanded(bool on)
{
    on = on && ampShown;
    if (on == nameExpanded) return;
    nameExpanded = on;
    ampKnobs[0].setVisible(ampShown && !on);
    for (int k = 1; k < 4; ++k) ampKnobs[(size_t) k].setVisible(ampShown && !on && (toneMaskShown & (1 << (k - 1))) != 0);
    repaint();
}

void SlotComponent::mouseMove(const juce::MouseEvent& e)
{
    // the short name's own area opens it; moving off it (e.g. down to the knobs) closes it again
    const juce::Rectangle<int> shortName { 14, 40, getWidth() - 14 - 14 - 44, 52 };
    setNameExpanded(shortName.contains(e.getPosition()));
}

void SlotComponent::mouseExit(const juce::MouseEvent&) { setNameExpanded(false); }

juce::Rectangle<int> SlotComponent::ampKnobArea() const
{
    return { 14, 96, getWidth() - 14 - 14 - 44, 50 };
}

juce::Rectangle<int> SlotComponent::irLineArea() const
{
    return { 14, 170, getWidth() - 14 - 14 - 44, 16 };
}

juce::Rectangle<int> SlotComponent::pedalButtonArea() const
{
    return { 14, 150, getWidth() - 14 - 14 - 44, 18 };
}

void SlotComponent::layoutPedalButtons()
{
    int n = 0;
    for (bool b : pedalShown) n += b ? 1 : 0;
    const int bw = 64, gap = 8;
    auto a = pedalButtonArea().withSizeKeepingCentre(juce::jmax(1, n) * bw + juce::jmax(0, n - 1) * gap, 18);
    for (int k = 0; k < AmpsurdProcessor::kNumPedals; ++k)
        if (pedalShown[(size_t) k])
        {
            pedalButtons[(size_t) k].setBounds(a.removeFromLeft(bw));
            a.removeFromLeft(gap);
        }
}

void SlotComponent::resized()
{
    layoutPedalButtons();
    auto r = getLocalBounds().reduced(14);
    auto buttons = r.removeFromBottom(62);
    auto row1 = buttons.removeFromTop(28), row2 = buttons.removeFromBottom(28);
    const int gap = 6, bw = (row1.getWidth() - 2 * gap) / 3;
    auto place = [&](juce::Rectangle<int>& row, juce::Button& b, bool last) {
        b.setBounds(last ? row : row.removeFromLeft(bw));
        if (!last) row.removeFromLeft(gap);
    };
    place(row1, loadButton, false); place(row1, editButton, false); place(row1, irButton, true);
    place(row2, soloButton, false); place(row2, muteButton, false); place(row2, removeButton, true);
    r.removeFromBottom(10);
    fader.setBounds(r.removeFromRight(40).withTrimmedTop(22));
    ecoButton.setBounds(38, 10, 42, 20);
    gateButton.setBounds(84, 10, 46, 20);
    saveToneButton.setBounds(134, 10, 24, 20);
    playerButton.setBounds(162, 10, 30, 20);
    {
        // the shown knobs side by side (GAIN alone, or GAIN + the measured tone knobs)
        auto ka = ampKnobArea();
        int shown = 0;
        for (auto& kn : ampKnobs) shown += kn.isVisible() ? 1 : 0;
        const int kw = ka.getWidth() / 4;
        ka = ka.withSizeKeepingCentre(kw * juce::jmax(1, shown), ka.getHeight());
        for (auto& kn : ampKnobs)
            if (kn.isVisible()) kn.setBounds(ka.removeFromLeft(kw).withHeight(38));
    }
    auto pa = panArea();
    pa.removeFromLeft(34);  // "PAN" label
    panValue.setBounds(pa.removeFromRight(34));
    panSlider.setBounds(pa);
}

void SlotComponent::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat().reduced(sectionBorder * 0.5f + 0.25f);
    // (the fill of a selected slot is painted by the editor, under the background dragon)
    g.setColour(selected ? lineStrong : (dragHover ? textDim : line));
    g.drawRoundedRectangle(bounds, 3.0f, selected ? sectionBorder + 0.5f : sectionBorder);

    // slot number + state
    g.setColour(isLoadedState(status.state) ? accent : accent.withAlpha(0.6f));
    g.setFont(Fonts::get().semibold(20.0f));
    g.drawText(juce::String(slot + 1), juce::Rectangle<int>(14, 7, 30, 26), juce::Justification::centredLeft, false);
    juce::String stateText;
    switch (status.state)
    {
        case AmpsurdProcessor::SlotState::loading: stateText = "LOADING"; break;
        case AmpsurdProcessor::SlotState::missing: stateText = "FILE MISSING"; break;
        case AmpsurdProcessor::SlotState::error:   stateText = "CANNOT LOAD"; break;
        case AmpsurdProcessor::SlotState::empty:
        case AmpsurdProcessor::SlotState::loaded:  break;
    }
    if (stateText.isNotEmpty())
        drawLabel(g, stateText, { 88, 11, getWidth() - 88 - 60, 18 }, textDim, juce::Justification::centred);

    // percentage = actual share of the blend (mute / solo aware)
    const bool loaded = isLoadedState(status.state);
    if (loaded)
    {
        g.setColour(audible ? text : textFaint);
        g.setFont(Fonts::get().medium(14.0f).withExtraKerningFactor(0.02f));
        g.drawText(juce::String(juce::roundToInt(effective)) + "%", juce::Rectangle<int>(getWidth() - 14 - 52, 10, 52, 20),
                   juce::Justification::centredRight, false);
    }

    // the filename - large, fixed size, wrapped, centred
    {
        // PAN row: label, centre tick behind the slider, value (C / L35 / R20)
        const bool loaded = isLoadedState(status.state) && panSlider.isEnabled(); // greyed while Frankenstein is on
        const auto pr = panArea();
        drawLabel(g, "PAN", pr.withWidth(32), loaded ? textDim : textFaint, juce::Justification::centredLeft);
        const auto sb = panSlider.getBounds();
        g.setColour(line);
        g.fillRect(sb.getCentreX(), sb.getY() + 3, 1, sb.getHeight() - 6);
        const int v = juce::roundToInt(panSlider.getValue());
        const auto c = loaded ? (v == 0 ? textDim : text) : textFaint;
        if (panValue.findColour(juce::Label::textColourId) != c) panValue.setColour(juce::Label::textColourId, c);
    }

    const auto area = nameArea().toFloat();
    if (status.state == AmpsurdProcessor::SlotState::empty)
    {
        drawLabel(g, "EMPTY", area.toNearestInt().withTrimmedBottom(18), textFaint, juce::Justification::centred, 11.0f);
        g.setColour(textFaint);
        g.setFont(Fonts::get().regular(12.0f));
        g.drawText("Load or drop a .nam file", area.toNearestInt().withTrimmedTop(22), juce::Justification::centred, false);
    }
    else
    {
        const bool dim = !audible || status.state != AmpsurdProcessor::SlotState::loaded;
        FilenameLayout::draw(g, status.fileName, area, dim ? textFaint : text);
    }

    // AMPSURD amp: the knobs' names
    if (ampShown)
    {
        const char* names[4] { "GAIN", "BASS", "MID", "TREBLE" };
        for (int k = 0; k < 4; ++k)
            if (ampKnobs[(size_t) k].isVisible())
            {
                const auto b = ampKnobs[(size_t) k].getBounds();
                drawLabel(g, names[k], { b.getX() - 6, b.getBottom(), b.getWidth() + 12, 12 }, textDim, juce::Justification::centred, 9.5f);
            }
    }

    // pedal captures before the amp: one quiet line above the IR line
    if (pedalLine.isNotEmpty() && !ampShown)
    {
        g.setColour(textDim);
        g.setFont(Fonts::get().regular(12.0f));
        g.drawFittedText(pedalLine, pedalButtonArea().translated(0, -18), juce::Justification::centred, 1, 0.9f);
    }

    // the cabinet IR, if any, in one quiet line under the capture name
    if (irStatus.state != AmpsurdProcessor::IrState::none)
    {
        juce::String t;
        switch (irStatus.state)
        {
            case AmpsurdProcessor::IrState::loading: t = "IR: loading..."; break;
            case AmpsurdProcessor::IrState::missing: t = "IR file missing: " + irStatus.fileName; break;
            case AmpsurdProcessor::IrState::error:   t = "IR cannot load: " + irStatus.fileName; break;
            default: t = (irOn ? "+ IR  " : "IR off  ") + irStatus.fileName; break;
        }
        g.setColour(irOn && irStatus.state == AmpsurdProcessor::IrState::loaded ? textDim : textFaint);
        g.setFont(Fonts::get().regular(12.0f));
        g.drawFittedText(t, irLineArea(), juce::Justification::centred, 1, 0.9f);
    }
}

void SlotComponent::refresh(bool isSelected, bool irEditorOpen)
{
    const auto st = proc.getSlotStatus(slot);
    const auto ir = proc.getIrStatus(slot);
    const bool on = proc.isIrOn(slot);
    const bool irChanged = ir.state != irStatus.state || ir.path != irStatus.path || on != irOn;
    irStatus = ir;
    irOn = on;
    juce::String pl;
    for (int k = 0; k < AmpsurdProcessor::kNumPedals; ++k)
    {
        const auto ps = proc.getPedalStatus(slot, k);
        if (ps.state == AmpsurdProcessor::SlotState::empty) continue;
        const bool pOn = proc.params.getRawParameterValue(AmpsurdProcessor::slotParamId(slot, ("ped" + juce::String(k + 1) + "On").toRawUTF8()))->load() > 0.5f;
        pl << (pl.isEmpty() ? "" : "  ") << (pOn ? "" : "(off) ") << ps.fileName << "  " << juce::String::charToString((juce::juce_wchar) 0x2192);
    }
    if (pl != pedalLine) { pedalLine = pl; repaint(); }
    {
        std::array<bool, AmpsurdProcessor::kNumPedals> shownNow {};
        for (int k = 0; k < AmpsurdProcessor::kNumPedals; ++k)
        {
            const auto ps = proc.getPedalStatus(slot, k);
            shownNow[(size_t) k] = ps.state != AmpsurdProcessor::SlotState::empty;
            auto& b = pedalButtons[(size_t) k];
            const auto tip = shownNow[(size_t) k] ? "PEDAL " + juce::String(k + 1) + ": " + ps.fileName
                                                        + " (before the amp) - click to turn it on / off. Load or change pedals in EDIT."
                                                  : juce::String();
            if (b.getTooltip() != tip) b.setTooltip(tip);
        }
        if (shownNow != pedalShown)
        {
            pedalShown = shownNow;
            for (int k = 0; k < AmpsurdProcessor::kNumPedals; ++k) pedalButtons[(size_t) k].setVisible(pedalShown[(size_t) k]);
            layoutPedalButtons();
            repaint();
        }
    }
    std::array<int, AmpsurdProcessor::kNumPedals> layers {};
    for (int k = 0; k < AmpsurdProcessor::kNumPedals; ++k)
    {
        const int chainPos = AmpsurdProcessor::kNumPedals - 1 - k; // the pedal next to the amp is the first frame
        const auto ps = proc.getPedalStatus(slot, chainPos);
        if (ps.state == AmpsurdProcessor::SlotState::empty) continue;
        const bool pOn = ps.state == AmpsurdProcessor::SlotState::loaded
                         && proc.params.getRawParameterValue(AmpsurdProcessor::slotParamId(slot, ("ped" + juce::String(chainPos + 1) + "On").toRawUTF8()))->load() > 0.5f;
        layers[(size_t) k] = pOn ? 1 : 2;
    }
    if (layers != pedalLayers)
    {
        pedalLayers = layers;
        if (auto* parent = getParentComponent()) parent->repaint(getBounds().expanded(12)); // the frames are painted behind the slot
    }
    const float eff = proc.getEffectivePercent(slot);
    const bool aud = proc.isSlotAudible(slot);
    const bool changed = st.state != status.state || st.path != status.path || std::abs(eff - effective) > 0.05f
                         || aud != audible || isSelected != selected;
    status = st;
    effective = eff;
    audible = aud;
    if (selected != isSelected && getParentComponent() != nullptr)
        getParentComponent()->repaint(getBounds()); // the selection fill is painted by the editor
    selected = isSelected;

    const bool loaded = isLoadedState(st.state);
    {
        const bool amp = st.state == AmpsurdProcessor::SlotState::loaded && st.isAmp;
        const int mask = amp ? st.toneMask : 0;
        // GAIN only moves over the recorded positions (e.g. 9:00 .. 3:00); a value outside is pulled in
        const double gMin = amp ? st.gainMin : 0.0, gMax = amp ? std::max(st.gainMax, st.gainMin + 0.01) : 10.0;
        if (gMin != gainMinShown || gMax != gainMaxShown)
        {
            gainMinShown = gMin;
            gainMaxShown = gMax;
            ampKnobs[0].setNormalisableRange({ gMin, gMax, 0.01 });
            ampKnobs[0].setValue(juce::jlimit(gMin, gMax, ampKnobs[0].getValue()), juce::sendNotificationSync);
        }
        if (amp != ampShown || mask != toneMaskShown)
        {
            ampShown = amp;
            toneMaskShown = mask;
            nameExpanded = false;
            ampKnobs[0].setVisible(amp);
            for (int k = 1; k < 4; ++k) ampKnobs[(size_t) k].setVisible(amp && (mask & (1 << (k - 1))) != 0); // only measured knobs
            resized();
            repaint();
        }
    }
    editButton.setEnabled(loaded);
    ecoButton.setEnabled(st.state == AmpsurdProcessor::SlotState::loaded && st.canEco);
    ecoButton.setVisible(st.state != AmpsurdProcessor::SlotState::empty);
    gateButton.setVisible(st.state != AmpsurdProcessor::SlotState::empty);
    gateButton.setEnabled(loaded);
    saveToneButton.setVisible(st.state == AmpsurdProcessor::SlotState::loaded);
    playerButton.setVisible(proc.isTwoPlayersOn());
    {
        const juce::String pt = playerButton.getToggleState() ? "P2" : "P1";
        if (playerButton.getButtonText() != pt) playerButton.setButtonText(pt);
    }
    soloButton.setEnabled(loaded);
    muteButton.setEnabled(loaded);
    fader.setEnabled(loaded && !proc.isFrankensteinOn()); // Frankenstein replaces the fader blend
    {
        // Create Frankenstein is mono: the amps' PAN has no effect while it plays - greyed out (kept for later)
        const bool panLive = loaded && !proc.isFrankensteinOn();
        if (panSlider.isEnabled() != panLive) repaint(panArea());
        panSlider.setEnabled(panLive);
        panValue.setEnabled(panLive);
        panSlider.setTooltip(proc.isFrankensteinOn() ? "PAN: no effect while Create Frankenstein is on (Frankenstein is mono) - "
                                                       "this setting comes back when you switch it off"
                                                     : "PAN: place this amp in the stereo field (double-click = centre)");
    }
    editButton.setToggleState(selected && !irEditorOpen, juce::dontSendNotification);

    // IR button: ADD IR / IR (lit = loaded and on) / IR OFF / IR ?
    juce::String irText = "ADD IR";
    bool lit = false;
    switch (ir.state)
    {
        case AmpsurdProcessor::IrState::none: break;
        case AmpsurdProcessor::IrState::loading: irText = "IR..."; break;
        case AmpsurdProcessor::IrState::loaded: irText = on ? "IR" : "IR OFF"; lit = on; break;
        case AmpsurdProcessor::IrState::missing:
        case AmpsurdProcessor::IrState::error: irText = "IR ?"; break;
    }
    if (irButton.getButtonText() != irText) irButton.setButtonText(irText);
    if ((bool) irButton.getProperties().getWithDefault("lit", false) != lit)
    {
        irButton.getProperties().set("lit", lit);
        irButton.repaint();
    }
    irButton.setEnabled(st.state != AmpsurdProcessor::SlotState::empty);
    irButton.setToggleState(irEditorOpen && selected, juce::dontSendNotification); // open = filled, like EDIT
    removeButton.setEnabled(st.state != AmpsurdProcessor::SlotState::empty);
    if (removeArmedAt > 0.0 && juce::Time::getMillisecondCounterHiRes() - removeArmedAt > 3000.0)
    {
        removeArmedAt = -1.0;
        removeButton.setButtonText("REMOVE");
    }

    juce::String tip = st.state == AmpsurdProcessor::SlotState::empty ? juce::String("Empty slot") : st.info;
    if (st.state != AmpsurdProcessor::SlotState::empty)
        tip = st.path + "\n" + st.info.fromFirstOccurrenceOf("\n", false, false) + "\nDrag by the name to move this amp to another slot";
    if (tip != lastTooltip) { setTooltip(tip); lastTooltip = tip; }

    fader.repaint();
    if (changed || irChanged) repaint();
}

void SlotComponent::chooseFile()
{
    auto start = juce::File(status.path).getParentDirectory();
    chooser = std::make_unique<juce::FileChooser>("Load a NAM capture, an AMPSURD amp or an AMPSURD tone into slot " + juce::String(slot + 1),
                                                  start.isDirectory() ? start : juce::File(), "*.nam;*.ampsurdamp;*.ampsurdtone");
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                         [this](const juce::FileChooser& fc) {
                             const auto f = fc.getResult();
                             if (!f.existsAsFile()) return;
                             if (f.hasFileExtension(".ampsurdtone")) loadToneInto(proc, slot, f);
                             else proc.loadCapture(slot, f);
                         });
}

void SlotComponent::mouseDrag(const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() || e.getDistanceFromDragStart() < 10 || status.state == AmpsurdProcessor::SlotState::empty) return;
    if (auto* c = juce::DragAndDropContainer::findParentDragContainerFor(this); c != nullptr && !c->isDragAndDropActive())
    {
        auto img = createComponentSnapshot(getLocalBounds()).rescaled(getWidth() / 2, getHeight() / 2);
        img.multiplyAllAlphas(0.7f);
        c->startDragging("ampsurdSlot:" + juce::String(slot), this, juce::ScaledImage(img), true);
    }
}

bool SlotComponent::isInterestedInDragSource(const SourceDetails& d)
{
    const auto desc = d.description.toString();
    return desc.startsWith("ampsurdSlot:") && desc.fromFirstOccurrenceOf(":", false, false).getIntValue() != slot;
}

void SlotComponent::itemDropped(const SourceDetails& d)
{
    dragHover = false;
    repaint();
    proc.swapSlots(d.description.toString().fromFirstOccurrenceOf(":", false, false).getIntValue(), slot);
}

void SlotComponent::mouseUp(const juce::MouseEvent& e)
{
    if (!e.mods.isPopupMenu() || e.mouseWasDraggedSinceMouseDown()) return;
    juce::PopupMenu m;
    m.addItem(1, "Load NAM...");
    m.addItem(2, "Remove NAM", status.state != AmpsurdProcessor::SlotState::empty);
    m.addItem(3, "Show file location", juce::File(status.path).exists());
    m.addSeparator();
    // copy / paste the whole tone (capture, pedals, IR, EQs, levels) to another slot (owner 2026-11-09)
    const bool loaded = status.state != AmpsurdProcessor::SlotState::empty;
    m.addItem(5, "Copy tone", loaded);
    const auto copied = AmpsurdProcessor::copiedToneName();
    m.addItem(6, AmpsurdProcessor::hasCopiedTone() ? "Paste tone" + (copied.isNotEmpty() ? " (" + copied + ")" : juce::String()) : "Paste tone",
              AmpsurdProcessor::hasCopiedTone());
    m.addSeparator();
    m.addItem(4, "Tones...");
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this), [this](int r) {
        if (r == 5 || r == 6)
        {
            juce::String err;
            const bool ok = r == 5 ? proc.copyTone(slot, err) : proc.pasteTone(slot, err);
            if (!ok) juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, r == 5 ? "Copy tone" : "Paste tone", err);
        }
        if (r == 4) juce::Timer::callAfterDelay(150, [sp = juce::Component::SafePointer<SlotComponent>(this)] {
            if (sp != nullptr) showToneMenu(sp->proc, sp->slot, sp.getComponent());
        });
        if (r == 1) // after the menu has closed (macOS: see HeaderBar::showPresetMenu)
            juce::Timer::callAfterDelay(150, [sp = juce::Component::SafePointer<SlotComponent>(this)] { if (sp != nullptr) sp->chooseFile(); });
        if (r == 2) proc.unloadCapture(slot);
        if (r == 3) juce::File(status.path).revealToUser();
    });
}

bool SlotComponent::isInterestedInFileDrag(const juce::StringArray& files)
{
    if (files.size() != 1) return false;
    const juce::File f(files[0]);
    return f.hasFileExtension(".nam;.ampsurdamp;.ampsurdtone")
        || (f.hasFileExtension(".wav;.aif;.aiff;.flac") && proc.getSlotStatus(slot).state != AmpsurdProcessor::SlotState::empty);
}

void SlotComponent::filesDropped(const juce::StringArray& files, int, int)
{
    dragHover = false;
    if (!files.isEmpty())
    {
        const juce::File f(files[0]);
        if (f.hasFileExtension(".nam;.ampsurdamp")) proc.loadCapture(slot, f);
        else if (f.hasFileExtension(".ampsurdtone")) loadToneInto(proc, slot, f);
        else proc.loadIr(slot, f); // an audio file dropped on a slot = its cabinet IR
    }
    repaint();
}

// =============================================================================================
// EqGraph
// =============================================================================================
namespace
{
constexpr float kGraphMinF = 20.0f, kGraphMaxF = 20000.0f, kGraphRangeDb = 20.0f;
}

EqGraph::EqGraph(AmpsurdProcessor& p) : proc(p)
{
    for (int n = 2; n <= ampsurd::ParametricEq::kNumBands; ++n)
        bandsBox.addItem(n == 2 ? juce::String("2 BANDS (CUTS)") : juce::String(n) + " BANDS", n);
    bandsBox.setTooltip("How many EQ bands to show: 2 = only low cut and high cut, 10 = all. Hidden bands are flat.");
    bandsBox.onChange = [this] {
        if (slot >= 0) proc.setEqBandCount(slot, bandsBox.getSelectedId());
        hoverBand = activeBand = -1;
        repaint();
    };
    addChildComponent(bandsBox);
    addChildComponent(presetsButton);
    presetsButton.setWantsKeyboardFocus(false);
    presetsButton.setTooltip("EQ presets: AMPSURD's curves and your own - load one, or save this EQ under any name");
    presetsButton.onClick = [this] { showPresetMenu(); };
    volume.setSliderStyle(juce::Slider::LinearVertical);
    volume.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    volume.setPopupDisplayEnabled(true, true, this);
    volume.setDoubleClickReturnValue(true, 0.0);
    volume.setWantsKeyboardFocus(false);
    volume.setTooltip("VOLUME: raises or lowers the whole EQ curve (-12 ... +12 dB, after AUTO LEVEL). Double-click: 0 dB");
    volume.onValueChange = [this] { repaint(); };
    addChildComponent(volume);
}

float EqGraph::outDb() const
{
    return slot >= 0 ? proc.getEqOutDb(slot) : 0.0f;
}

void EqGraph::showPresetMenu()
{
    if (slot < 0) return;
    juce::PopupMenu m;
    const auto factory = AmpsurdProcessor::listFactoryEqPresets();
    const auto mine = AmpsurdProcessor::listEqPresets();
    if (!factory.isEmpty())
    {
        m.addSectionHeader("AMPSURD");
        for (int i = 0; i < factory.size(); ++i) m.addItem(1000 + i, factory[i]);
    }
    m.addSectionHeader("YOUR EQ PRESETS");
    if (mine.isEmpty()) m.addItem(-1, "(none yet - save one below)", false);
    for (int i = 0; i < mine.size(); ++i) m.addItem(2000 + i, mine[i].getFileNameWithoutExtension());
    m.addSeparator();
    m.addItem(1, "Save this EQ as...");
    m.addItem(2, "Open EQ preset folder");
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&presetsButton), [this, factory, mine](int r) {
        if (slot < 0) return;
        if (r >= 1000 && r - 1000 < factory.size()) proc.loadFactoryEqPreset(slot, factory[r - 1000]);
        else if (r >= 2000 && r - 2000 < mine.size()) proc.loadEqPreset(slot, mine[r - 2000]);
        else if (r == 1) juce::Timer::callAfterDelay(150, [sp = juce::Component::SafePointer<EqGraph>(this)] { if (sp != nullptr) sp->saveAsDialog(); });
        else if (r == 2) { AmpsurdProcessor::getEqPresetFolder().createDirectory(); AmpsurdProcessor::getEqPresetFolder().revealToUser(); }
        if (bandsBox.getSelectedId() != proc.getEqBandCount(slot)) bandsBox.setSelectedId(proc.getEqBandCount(slot), juce::dontSendNotification);
        repaint();
    });
}

void EqGraph::saveAsDialog()
{
    if (slot < 0) return;
    auto* w = new juce::AlertWindow("Save EQ preset", "Name of this EQ curve:", juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor("name", "My EQ");
    w->addButton("SAVE", 1, juce::KeyPress(juce::KeyPress::returnKey));
    w->addButton("CANCEL", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    w->enterModalState(true, juce::ModalCallbackFunction::create([sp = juce::Component::SafePointer<EqGraph>(this), w](int result) {
        if (sp == nullptr || result != 1 || sp->slot < 0) return;
        const auto name = juce::File::createLegalFileName(w->getTextEditorContents("name").trim());
        if (name.isEmpty()) return;
        const auto f = AmpsurdProcessor::getEqPresetFolder().getChildFile(name + ".ampsurdeq");
        const int target = sp->slot;
        auto doSave = [sp, f, target] {
            if (sp == nullptr) return;
            juce::String err;
            if (!sp->proc.saveEqPreset(target, f, &err))
                juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Save EQ preset", err);
        };
        if (f.existsAsFile())
            juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::QuestionIcon, "Save EQ preset",
                                               "\"" + name + "\" exists already. Replace it?", "REPLACE", "CANCEL", sp.getComponent(),
                                               juce::ModalCallbackFunction::create([doSave](int ok) { if (ok == 1) doSave(); }));
        else doSave();
    }), true);
}

void EqGraph::setSlot(int s)
{
    slot = s;
    activeBand = hoverBand = -1;
    presetsButton.setVisible(s >= 0);
    bandsBox.setVisible(s >= 0);
    volumeAtt.reset();
    volume.setVisible(s >= 0);
    if (s >= 0)
    {
        volumeAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.params, AmpsurdProcessor::slotParamId(s, "eqOut"), volume);
        volume.textFromValueFunction = [](double v) { return "VOLUME " + juce::String(v > 0.0 ? "+" : "") + juce::String(v, 1) + " dB"; };
    }
    if (s >= 0) bandsBox.setSelectedId(proc.getEqBandCount(s), juce::dontSendNotification);
    repaint();
}

void EqGraph::resized()
{
    const auto r = plotArea();
    volume.setBounds((int) r.getRight() + 6, (int) r.getY() + 14, 26, (int) r.getHeight() - 14);
    bandsBox.setBounds((int) r.getRight() - 140, (int) r.getY() + 4, 132, 22); // top right: the readout is top left
    presetsButton.setBounds(bandsBox.getX() - 8 - 100, bandsBox.getY(), 100, 22);
}

juce::RangedAudioParameter* EqGraph::bandParam(int band, const char* name) const
{
    return proc.params.getParameter(AmpsurdProcessor::bandParamId(slot, band, name));
}

std::array<ampsurd::EqBand, ampsurd::ParametricEq::kNumBands> EqGraph::bands() const
{
    std::array<ampsurd::EqBand, ampsurd::ParametricEq::kNumBands> b {};
    if (slot < 0) return b;
    for (int i = 0; i < ampsurd::ParametricEq::kNumBands; ++i)
        b[(size_t) i] = { paramValue(proc, AmpsurdProcessor::bandParamId(slot, i, "freq")),
                          proc.isEqBandVisible(slot, i) ? paramValue(proc, AmpsurdProcessor::bandParamId(slot, i, "gain")) : 0.0f,
                          paramValue(proc, AmpsurdProcessor::bandParamId(slot, i, "q")) };
    return b;
}

juce::Rectangle<float> EqGraph::plotArea() const { return getLocalBounds().toFloat().reduced(1.0f).withTrimmedBottom(16.0f).withTrimmedRight(38.0f); }

float EqGraph::xForFreq(float f) const
{
    const auto r = plotArea();
    return r.getX() + r.getWidth() * std::log(f / kGraphMinF) / std::log(kGraphMaxF / kGraphMinF);
}

float EqGraph::freqForX(float x) const
{
    const auto r = plotArea();
    return kGraphMinF * std::pow(kGraphMaxF / kGraphMinF, juce::jlimit(0.0f, 1.0f, (x - r.getX()) / r.getWidth()));
}

float EqGraph::yForGain(float gdb) const
{
    const auto r = plotArea();
    return r.getCentreY() - gdb / kGraphRangeDb * r.getHeight() * 0.5f;
}

float EqGraph::gainForY(float y) const
{
    const auto r = plotArea();
    return (r.getCentreY() - y) / (r.getHeight() * 0.5f) * kGraphRangeDb;
}

juce::Point<float> EqGraph::nodePos(int i, const std::array<ampsurd::EqBand, ampsurd::ParametricEq::kNumBands>& b) const
{
    // cut bands have no gain: their point sits on the 0 dB line at the corner frequency
    const bool bell = ampsurd::ParametricEq::bandType(i) == ampsurd::ParametricEq::BandType::bell;
    return { xForFreq(b[(size_t) i].freqHz), yForGain((bell ? b[(size_t) i].gainDb : 0.0f) + outDb()) }; // VOLUME moves the whole curve
}

int EqGraph::bandAt(juce::Point<float> p, float maxDistance) const
{
    const auto b = bands();
    int best = -1;
    float bestD = maxDistance < 0.0f ? std::numeric_limits<float>::max() : maxDistance;
    for (int i = 0; i < ampsurd::ParametricEq::kNumBands; ++i)
    {
        if (!proc.isEqBandVisible(slot, i)) continue;
        const float d = p.getDistanceFrom(nodePos(i, b));
        if (d < bestD) { bestD = d; best = i; }
    }
    return best;
}

// how much of the plot's top row the EQ PRESETS button and the bands box take (from the right, plus a gap)
float EqGraph::controlsTrim(juce::Rectangle<float> r) const
{
    int left = (int) r.getRight();
    for (const juce::Component* c : { (const juce::Component*) &presetsButton, (const juce::Component*) &bandsBox })
        if (c->isVisible()) left = juce::jmin(left, c->getX());
    return juce::jmax(0.0f, r.reduced(10.0f, 0.0f).getRight() - (float) left + 10.0f);
}

void EqGraph::paint(juce::Graphics& g)
{
    const auto r = plotArea();
    g.setColour(line);
    g.drawRect(r, 1.0f);

    // grid
    g.setFont(Fonts::get().regular(11.5f));
    for (float f : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
    {
        const float x = xForFreq(f);
        g.setColour(grid);
        g.fillRect(x - 0.5f, r.getY() + 1.0f, 1.0f, r.getHeight() - 2.0f);
        g.setColour(textDim);
        const juce::String lbl = f >= 1000.0f ? juce::String((int) (f / 1000.0f)) + "k" : juce::String((int) f);
        g.drawText(lbl, juce::Rectangle<float>(x - 20.0f, r.getBottom() + 2.0f, 40.0f, 13.0f), juce::Justification::centred, false);
    }
    for (float db : { -12.0f, -6.0f, 6.0f, 12.0f })
    {
        g.setColour(grid);
        g.fillRect(r.getX() + 1.0f, yForGain(db) - 0.5f, r.getWidth() - 2.0f, 1.0f);
        g.setColour(textDim);
        g.drawText((db > 0 ? "+" : "") + juce::String((int) db), juce::Rectangle<float>(r.getX() + 4.0f, yForGain(db) - 7.0f, 30.0f, 14.0f),
                   juce::Justification::centredLeft, false);
    }
    g.setColour(line);
    g.fillRect(r.getX() + 1.0f, yForGain(0.0f) - 0.5f, r.getWidth() - 2.0f, 1.0f);
    g.setColour(textDim);
    g.drawText("0", juce::Rectangle<float>(r.getX() + 4.0f, yForGain(0.0f) - 7.0f, 30.0f, 14.0f), juce::Justification::centredLeft, false);

    if (slot < 0) return;

    // the VOLUME fader's column: VOL on top, its value under it while not 0
    {
        const float v = outDb();
        g.setColour(textDim);
        g.setFont(Fonts::get().semibold(10.0f));
        g.drawText("VOL", juce::Rectangle<float>(r.getRight() + 2.0f, r.getY(), 34.0f, 13.0f), juce::Justification::centred, false);
        g.setFont(Fonts::get().regular(10.0f));
        g.drawText(std::abs(v) < 0.05f ? juce::String("0 dB") : (v > 0.0f ? "+" : "") + juce::String(v, 1),
                   juce::Rectangle<float>(r.getRight() + 0.0f, r.getBottom() + 2.0f, 38.0f, 13.0f), juce::Justification::centred, false);
    }

    const auto b = bands();
    const bool eqOn = paramValue(proc, AmpsurdProcessor::slotParamId(slot, "eqOn")) > 0.5f;
    const double sr = juce::jmax(44100.0, proc.getSampleRateForUi());

    // Global EQ, shown behind an AMP's EQ for information only (never drawn with points, never
    // hit-tested): what will additionally happen to the complete blend later in the chain.
    if (slot < AmpsurdProcessor::kGlobalEq && proc.isGlobalEqOn())
    {
        const auto gb = proc.getEqBands(AmpsurdProcessor::kGlobalEq);
        if (!ampsurd::ParametricEq::isFlat(gb))
        {
            juce::Path bg;
            for (int i = 0; i <= (int) r.getWidth(); ++i)
            {
                const float x = r.getX() + (float) i;
                const float db = (float) ampsurd::ParametricEq::magnitudeDb(gb, freqForX(x), sr);
                const float y = juce::jlimit(r.getY(), r.getBottom(), yForGain(db));
                if (i == 0) bg.startNewSubPath(x, y); else bg.lineTo(x, y);
            }
            g.setColour(textFaint.withAlpha(0.75f));
            g.strokePath(bg, juce::PathStrokeType(1.0f));
            g.setFont(Fonts::get().regular(11.5f));
            g.drawText("grey line = GLOBAL EQ (applied after the blend, edit it in GLOBAL)",
                       r.reduced(10.0f, 6.0f).removeFromBottom(14.0f).withTrimmedLeft(30.0f), juce::Justification::centredRight, false);
        }
    }

    // curve (VOLUME included: the whole curve moves up / down)
    juce::Path curve;
    const int steps = (int) r.getWidth();
    const float vol = outDb();
    for (int i = 0; i <= steps; ++i)
    {
        const float x = r.getX() + (float) i;
        const float db = (float) ampsurd::ParametricEq::magnitudeDb(b, freqForX(x), sr) + vol;
        const float y = juce::jlimit(r.getY(), r.getBottom(), yForGain(db));
        if (i == 0) curve.startNewSubPath(x, y); else curve.lineTo(x, y);
    }
    g.setColour(eqOn ? text : textFaint);
    g.strokePath(curve, juce::PathStrokeType(1.5f));

    // AUTO LEVEL: the EQ keeps the loudness the same (boost -> turned down, cut -> turned up)
    if (eqOn)
    {
        const double lvl = ampsurd::ParametricEq::autoLevelDb(b, sr);
        if (std::abs(lvl) >= 0.05)
        {
            g.setColour(textDim);
            g.setFont(Fonts::get().regular(11.0f));
            g.drawText("AUTO LEVEL " + juce::String(lvl > 0 ? "+" : "") + juce::String(lvl, 1) + " dB",
                       juce::Rectangle<float>(r.getRight() - 208.0f, r.getY() + 30.0f, 200.0f, 14.0f), juce::Justification::centredRight, false);
        }
    }

    // nodes (only the bands this EQ shows)
    for (int i = 0; i < ampsurd::ParametricEq::kNumBands; ++i)
    {
        if (!proc.isEqBandVisible(slot, i)) continue;
        const auto pos = nodePos(i, b);
        const float x = pos.x, y = pos.y;
        const bool hot = i == hoverBand || i == activeBand;
        const bool bell = ampsurd::ParametricEq::bandType(i) == ampsurd::ParametricEq::BandType::bell;
        const bool used = bell ? b[(size_t) i].gainDb != 0.0f : ampsurd::ParametricEq::isCutActive(i, b[(size_t) i].freqHz);
        const float rad = hot ? 6.5f : 5.0f;
        g.setColour(background);
        g.fillEllipse(x - rad, y - rad, rad * 2, rad * 2);
        g.setColour(eqOn ? text : textDim);
        if (used || hot)
            g.fillEllipse(x - rad + 1.5f, y - rad + 1.5f, rad * 2 - 3.0f, rad * 2 - 3.0f);
        g.drawEllipse(x - rad, y - rad, rad * 2, rad * 2, 1.2f);
        if (hot)
        {
            g.setFont(Fonts::get().semibold(11.0f));
            g.drawText(juce::String(i + 1), juce::Rectangle<float>(x - 10.0f, y - rad - 15.0f, 20.0f, 12.0f), juce::Justification::centred, false);
        }
    }

    // readout
    const int shown = activeBand >= 0 ? activeBand : hoverBand;
    if (shown >= 0)
    {
        const auto& bb = b[(size_t) shown];
        const auto type = ampsurd::ParametricEq::bandType(shown);
        const juce::String f = bb.freqHz >= 1000.0f ? juce::String(bb.freqHz / 1000.0f, 2) + " kHz" : juce::String(juce::roundToInt(bb.freqHz)) + " Hz";
        juce::String t;
        if (type == ampsurd::ParametricEq::BandType::bell)
            t = "BAND " + juce::String(shown + 1) + "     " + f + "     " + (bb.gainDb >= 0 ? "+" : "")
                + juce::String(bb.gainDb, 1) + " dB     Q " + juce::String(bb.q, 2);
        else
        {
            const juce::String name = type == ampsurd::ParametricEq::BandType::lowCut ? "LOW CUT" : "HIGH CUT";
            const float q = juce::jlimit(ampsurd::ParametricEq::kMinCutQ, ampsurd::ParametricEq::kMaxCutQ, bb.q);
            t = ampsurd::ParametricEq::isCutActive(shown, bb.freqHz)
                    ? name + "     " + f + "     12 dB/oct     Q " + juce::String(q, 2)
                    : name + "     off  (drag " + juce::String(type == ampsurd::ParametricEq::BandType::lowCut ? "right" : "left") + " to use)";
        }
        g.setColour(text);
        g.setFont(Fonts::get().medium(12.0f));
        g.drawText(t, r.reduced(10.0f, 6.0f).removeFromTop(16.0f).withTrimmedLeft(30.0f).withTrimmedRight(controlsTrim(r) + (eqOn ? 0.0f : 64.0f)),
                   juce::Justification::centredLeft, true);
    }
    else if (eqOn || r.getWidth() > 900) // narrow and off: only "EQ OFF" (no overlap)
    {
        g.setColour(textDim);
        g.setFont(Fonts::get().regular(12.0f));
        g.drawText(r.getWidth() > 900 ? "Drag a point: left/right = frequency, up/down = gain.  Wheel = width (Q) of the nearest point.  Double-click = reset."
                   : r.getWidth() > 560 ? "Drag: frequency / gain.  Wheel: Q.  Double-click: reset."
                                        : "Drag a point.  Wheel: Q.",
                   r.reduced(10.0f, 6.0f).removeFromTop(16.0f).withTrimmedLeft(30.0f).withTrimmedRight(controlsTrim(r) + (eqOn ? 0.0f : 64.0f)),
                   juce::Justification::centredLeft, true);
    }
    if (!eqOn)
        drawLabel(g, "EQ OFF", r.reduced(10.0f, 6.0f).removeFromTop(16.0f).withTrimmedRight(controlsTrim(r)).toNearestInt(), textDim, juce::Justification::centredRight);
}

void EqGraph::refreshIfChanged()
{
    if (slot < 0) return;
    std::array<float, 3 * ampsurd::ParametricEq::kNumBands + 3> now {};
    const auto b = bands();
    for (int i = 0; i < ampsurd::ParametricEq::kNumBands; ++i)
    {
        now[(size_t) (3 * i)] = b[(size_t) i].freqHz;
        now[(size_t) (3 * i + 1)] = b[(size_t) i].gainDb;
        now[(size_t) (3 * i + 2)] = b[(size_t) i].q;
    }
    now[now.size() - 3] = outDb();
    now[now.size() - 2] = paramValue(proc, AmpsurdProcessor::slotParamId(slot, "eqOn"));
    now.back() = (float) proc.getEqBandCount(slot);
    if (bandsBox.getSelectedId() != proc.getEqBandCount(slot)) bandsBox.setSelectedId(proc.getEqBandCount(slot), juce::dontSendNotification);
    bool changed = now != lastSeen;
    if (slot < AmpsurdProcessor::kGlobalEq)
    {
        // the background Global EQ curve can change too (automation, preset)
        std::array<float, 3 * ampsurd::ParametricEq::kNumBands + 1> g {};
        const auto gb = proc.getEqBands(AmpsurdProcessor::kGlobalEq);
        for (int i = 0; i < ampsurd::ParametricEq::kNumBands; ++i)
        {
            g[(size_t) (3 * i)] = gb[(size_t) i].freqHz;
            g[(size_t) (3 * i + 1)] = gb[(size_t) i].gainDb;
            g[(size_t) (3 * i + 2)] = gb[(size_t) i].q;
        }
        g.back() = proc.isGlobalEqOn() ? 1.0f : 0.0f;
        changed = changed || g != lastGlobal;
        lastGlobal = g;
    }
    if (changed) { lastSeen = now; repaint(); }
}

void EqGraph::mouseMove(const juce::MouseEvent& e)
{
    // the nearest point is highlighted: it is the one the mouse wheel changes
    const int b = slot >= 0 ? bandAt(e.position, -1.0f) : -1;
    if (b != hoverBand) { hoverBand = b; repaint(); }
    setMouseCursor(bandAt(e.position, kGrabRadius) >= 0 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
}

void EqGraph::mouseExit(const juce::MouseEvent&)
{
    if (hoverBand >= 0) { hoverBand = -1; repaint(); }
}

void EqGraph::mouseDown(const juce::MouseEvent& e)
{
    if (slot < 0) return;
    activeBand = bandAt(e.position, kGrabRadius);
    if (activeBand < 0) return;
    if (auto* f = bandParam(activeBand, "freq")) f->beginChangeGesture();
    if (ampsurd::ParametricEq::bandType(activeBand) == ampsurd::ParametricEq::BandType::bell)
        if (auto* gp = bandParam(activeBand, "gain")) gp->beginChangeGesture();
    repaint();
}

void EqGraph::mouseDrag(const juce::MouseEvent& e)
{
    if (slot < 0 || activeBand < 0) return;
    const auto r = plotArea();
    const float x = juce::jlimit(r.getX(), r.getRight(), (float) e.position.x);
    const float y = juce::jlimit(r.getY(), r.getBottom(), (float) e.position.y);
    if (auto* f = bandParam(activeBand, "freq")) f->setValueNotifyingHost(f->convertTo0to1(freqForX(x)));
    if (ampsurd::ParametricEq::bandType(activeBand) != ampsurd::ParametricEq::BandType::bell)
    {
        repaint(); // cut bands: frequency only
        return;
    }
    if (auto* gp = bandParam(activeBand, "gain"))
    {
        float gdb = juce::jlimit(-18.0f, 18.0f, gainForY(y) - outDb()); // the curve is drawn with the VOLUME
        if (std::abs(gdb) < 0.25f) gdb = 0.0f; // easy return to flat
        gp->setValueNotifyingHost(gp->convertTo0to1(gdb));
    }
    repaint();
}

void EqGraph::mouseUp(const juce::MouseEvent&)
{
    if (activeBand >= 0)
    {
        if (auto* f = bandParam(activeBand, "freq")) f->endChangeGesture();
        if (ampsurd::ParametricEq::bandType(activeBand) == ampsurd::ParametricEq::BandType::bell)
            if (auto* gp = bandParam(activeBand, "gain")) gp->endChangeGesture();
    }
    activeBand = -1;
    repaint();
}

void EqGraph::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (slot < 0) return;
    const int b = bandAt(e.position, kGrabRadius);
    if (b < 0) return;
    const auto d = ampsurd::ParametricEq::defaultBands();
    for (auto [name, v] : { std::pair<const char*, float> { "freq", d[(size_t) b].freqHz }, { "gain", 0.0f }, { "q", d[(size_t) b].q } })
        if (auto* p = bandParam(b, name))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost(p->convertTo0to1(v));
            p->endChangeGesture();
        }
    repaint();
}

void EqGraph::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (slot < 0) return;
    const int b = activeBand >= 0 ? activeBand : bandAt(e.position, -1.0f); // nearest point
    if (b < 0) return;
    if (auto* q = bandParam(b, "q"))
    {
        const bool bell = ampsurd::ParametricEq::bandType(b) == ampsurd::ParametricEq::BandType::bell;
        const float lo = bell ? ampsurd::ParametricEq::kMinQ : ampsurd::ParametricEq::kMinCutQ;
        const float hi = bell ? ampsurd::ParametricEq::kMaxQ : ampsurd::ParametricEq::kMaxCutQ;
        const float cur = juce::jlimit(lo, hi, q->convertFrom0to1(q->getValue()));
        const float nv = juce::jlimit(lo, hi, cur * (w.deltaY > 0 ? 1.12f : 1.0f / 1.12f));
        q->beginChangeGesture();
        q->setValueNotifyingHost(q->convertTo0to1(nv));
        q->endChangeGesture();
    }
    hoverBand = b;
    repaint();
}

// =============================================================================================
// EqCopyButton: COPY -> (source) COPIED / (others) PASTE -> SURE? -> pasted
// =============================================================================================
EqCopyButton::EqCopyButton(AmpsurdProcessor& p) : juce::TextButton("COPY"), proc(p)
{
    setWantsKeyboardFocus(false);
    juce::Desktop::getInstance().addGlobalMouseListener(&watcher); // a click anywhere else cancels SURE?
    startTimerHz(10);
    update();
}

EqCopyButton::~EqCopyButton()
{
    juce::Desktop::getInstance().removeGlobalMouseListener(&watcher);
}

void EqCopyButton::clicked()
{
    update(); // a SURE? older than 3 s has expired
    if (target < 0) return;
    const int src = proc.getEqClipboardSource();
    if (src < 0 || proc.wasEqPastedInto(target)) proc.copyEq(target); // COPY (also after this EQ received a paste)
    else if (src == target) proc.clearEqClipboard();    // COPIED: cancel
    else if (armedAt > 0.0)                             // SURE?: paste
    {
        armedAt = -1.0;
        proc.pasteEq(target);
    }
    else armedAt = juce::Time::getMillisecondCounterHiRes(); // PASTE -> SURE?
    update();
}

void EqCopyButton::update()
{
    if (armedAt > 0.0 && juce::Time::getMillisecondCounterHiRes() - armedAt > 3000.0) armedAt = -1.0;
    const int src = proc.getEqClipboardSource();
    const bool pastedHere = proc.wasEqPastedInto(target);
    if (src < 0 || src == target || pastedHere) armedAt = -1.0;
    const juce::String t = src < 0 || pastedHere ? "COPY" : src == target ? "CANCEL COPY" : armedAt > 0.0 ? "SURE?" : "PASTE";
    if (getButtonText() != t)
    {
        setButtonText(t);
        setColour(juce::TextButton::textColourOffId, t == "SURE?" ? colours::accent : colours::text);
        setToggleState(t == "CANCEL COPY", juce::dontSendNotification);
        setTooltip(t == "COPY" ? "Copy this EQ (on / off, bands, every band's settings) - then PASTE it into another EQ"
                 : t == "CANCEL COPY" ? "This EQ is copied: PASTE it into another EQ, or click here to cancel (also Esc or Ctrl+Z; "
                                        "an unused copy ends by itself after 20 s)"
                 : t == "PASTE" ? "Paste the copied EQ here (click twice: PASTE, then SURE?)"
                                : "Click again to replace this EQ with the copied one");
    }
}

// =============================================================================================
// AlignPanel
// =============================================================================================
AlignPanel::AlignPanel(AmpsurdProcessor& p) : proc(p)
{
    for (auto* b : { &autoButton, &freeButton, &resetButton })
        addAndMakeVisible(*b);
    autoButton.onClick = [this] { if (slot >= 0) setParamValue(proc, AmpsurdProcessor::slotParamId(slot, "align"), 0.0f); };
    freeButton.onClick = [this] { if (slot >= 0) setParamValue(proc, AmpsurdProcessor::slotParamId(slot, "align"), 1.0f); };
    resetButton.onClick = [this] { if (slot >= 0) proc.resetAlignment(slot); };
    autoButton.setTooltip("AMPSURD measures the captures and lines up their timing and polarity automatically");
    freeButton.setTooltip("Shift this amp against the others by ear, starting from the AUTO alignment");
    resetButton.setTooltip("Back to AUTO with no manual offset");

    for (auto* s : { &timeSlider, &phaseSlider })
    {
        s->setSliderStyle(juce::Slider::LinearHorizontal);
        s->setTextBoxStyle(juce::Slider::TextBoxRight, false, 74, 20);
        addAndMakeVisible(*s);
    }
    timeSlider.setTooltip("TIME: delays this amp by a fraction of a millisecond (affects high frequencies more)");
    phaseSlider.setTooltip("PHASE: rotates the phase of this amp equally at all frequencies, without delay");
}

void AlignPanel::setSlot(int s)
{
    slot = s;
    timeAtt.reset();
    phaseAtt.reset();
    if (slot >= 0)
    {
        timeAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.params, AmpsurdProcessor::slotParamId(slot, "time"), timeSlider);
        phaseAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.params, AmpsurdProcessor::slotParamId(slot, "phase"), phaseSlider);
        timeSlider.textFromValueFunction = [](double v) { return (v >= 0 ? "+" : "") + juce::String(v, 3) + " ms"; };
        phaseSlider.textFromValueFunction = [](double v) { return (v >= 0 ? "+" : "") + juce::String(v, 0) + juce::String::charToString(0x00b0); };
        timeSlider.updateText();
        phaseSlider.updateText();
    }
    refresh();
}

void AlignPanel::resized()
{
    // ALIGNMENT label, AUTO | FREE | RESET, two lines of measurement info, TIME, PHASE
    auto r = getLocalBounds();
    r.removeFromTop(20);
    auto modes = r.removeFromTop(26);
    const int bw = (modes.getWidth() - 16) / 3;
    autoButton.setBounds(modes.removeFromLeft(bw));
    modes.removeFromLeft(8);
    freeButton.setBounds(modes.removeFromLeft(bw));
    modes.removeFromLeft(8);
    resetButton.setBounds(modes);
    r.removeFromTop(40);
    auto t = r.removeFromTop(22);
    t.removeFromLeft(56);
    timeSlider.setBounds(t);
    r.removeFromTop(4);
    auto ph = r.removeFromTop(22);
    ph.removeFromLeft(56);
    phaseSlider.setBounds(ph);
}

void AlignPanel::paint(juce::Graphics& g)
{
    drawLabel(g, "ALIGNMENT", { 0, 0, getWidth(), 16 }, textDim);
    g.setColour(text);
    g.setFont(Fonts::get().regular(12.0f));
    g.drawText(line1, 0, 50, getWidth(), 16, juce::Justification::centredLeft, true);
    g.setColour(textDim);
    g.drawText(line2, 0, 66, getWidth(), 16, juce::Justification::centredLeft, true);
    const bool free = slot >= 0 && paramValue(proc, AmpsurdProcessor::slotParamId(slot, "align")) > 0.5f;
    drawLabel(g, "TIME", { 0, timeSlider.getY(), 54, timeSlider.getHeight() }, free ? text : textFaint);
    drawLabel(g, "PHASE", { 0, phaseSlider.getY(), 54, phaseSlider.getHeight() }, free ? text : textFaint);
}

void AlignPanel::refresh()
{
    const bool has = slot >= 0;
    const bool free = has && paramValue(proc, AmpsurdProcessor::slotParamId(slot, "align")) > 0.5f;
    autoButton.setToggleState(has && !free, juce::dontSendNotification);
    freeButton.setToggleState(free, juce::dontSendNotification);
    timeSlider.setEnabled(free);
    phaseSlider.setEnabled(free);
    resetButton.setEnabled(has);

    juce::String l1, l2;
    if (has)
    {
        const auto a = proc.getAlignInfo(slot);
        if (!a.measured)
            l1 = "Not measured yet";
        else if (a.isReference)
        {
            l1 = "Timing reference for the other amps";
            l2 = "Offset " + juce::String(a.autoOffsetMs, 3) + " ms";
        }
        else if (!a.reliable)
        {
            l1 = "Too different to align - left as is";
            l2 = "Low-end match " + juce::String(a.corrBefore, 2);
        }
        else
        {
            l1 = "Offset " + juce::String(a.autoOffsetMs, 3) + " ms,  polarity " + (a.polarity < 0 ? "inverted" : "normal");
            l2 = "Low-end match " + juce::String(a.corrBefore, 2) + "  ->  " + juce::String(a.corrAfter, 2);
        }
    }
    if (l1 != line1 || l2 != line2) { line1 = l1; line2 = l2; repaint(); }
}

// =============================================================================================
// LevelPanel: per-amp INPUT / OUTPUT
// =============================================================================================
LevelPanel::LevelPanel(AmpsurdProcessor& p) : proc(p)
{
    for (auto* s : { &inputSlider, &outputSlider })
    {
        s->setSliderStyle(juce::Slider::LinearHorizontal);
        s->setTextBoxStyle(juce::Slider::TextBoxRight, false, 74, 20);
        s->setTextBoxIsEditable(true);
        s->setDoubleClickReturnValue(true, 0.0);
        s->setWantsKeyboardFocus(false);
        addAndMakeVisible(*s);
    }
    inputSlider.setTooltip("INPUT: drives this amp harder or softer, like turning up its own input. Its loudness in the "
                           "mix stays the same - AMPSURD compensates automatically. Double-click: 0 dB");
    outputSlider.setTooltip("OUTPUT: makes this amp louder or quieter in the mix. Double-click: 0 dB");
}

void LevelPanel::setSlot(int s)
{
    slot = s;
    inputAtt.reset();
    outputAtt.reset();
    if (slot >= 0)
    {
        inputAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.params, AmpsurdProcessor::slotParamId(slot, "drive"), inputSlider);
        outputAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.params, AmpsurdProcessor::slotParamId(slot, "level"), outputSlider);
        for (auto* sl : { &inputSlider, &outputSlider })
        {
            sl->textFromValueFunction = [](double v) { return (v > 0.04 ? "+" : "") + juce::String(v, 1) + " dB"; };
            sl->valueFromTextFunction = [](const juce::String& t) { return t.retainCharacters("+-.0123456789").getDoubleValue(); };
            sl->updateText();
        }
    }
    refresh();
}

void LevelPanel::resized()
{
    // INPUT and OUTPUT right under the alignment (no LEVEL heading: the centre area is lower now)
    auto r = getLocalBounds();
    auto a = r.removeFromTop(22);
    a.removeFromLeft(56);
    inputSlider.setBounds(a);
    r.removeFromTop(4);
    auto b = r.removeFromTop(22);
    b.removeFromLeft(56);
    outputSlider.setBounds(b);
}

void LevelPanel::paint(juce::Graphics& g)
{
    drawLabel(g, "INPUT", { 0, inputSlider.getY(), 54, inputSlider.getHeight() }, text);
    drawLabel(g, "OUTPUT", { 0, outputSlider.getY(), 54, outputSlider.getHeight() }, text);
    g.setColour(textDim);
    g.setFont(Fonts::get().regular(11.5f));
    g.drawText(info, 0, outputSlider.getBottom() + 2, getWidth(), 14, juce::Justification::centredLeft, true);
}

void LevelPanel::refresh()
{
    juce::String t;
    if (slot >= 0)
    {
        const float drive = paramValue(proc, AmpsurdProcessor::slotParamId(slot, "drive"));
        if (std::abs(drive) < 0.05f)
            t = "Loudness is kept when you turn INPUT";
        else if (!proc.isDriveCompensationReady(slot))
            t = "Measuring the capture's loudness...";
        else
        {
            const double c = proc.getDriveCompensationDb(slot);
            t = "Same loudness kept (" + juce::String(c >= 0.05 ? "+" : "") + juce::String(c, 1) + " dB)";
        }
    }
    if (t != info) { info = t; repaint(); }
}

// =============================================================================================
// EditPanel
// =============================================================================================
EditPanel::EditPanel(AmpsurdProcessor& p) : proc(p), graph(p), align(p), level(p), pedals(p), copyButton(p)
{
    addAndMakeVisible(graph);
    addAndMakeVisible(pedals);
    addAndMakeVisible(align);
    addAndMakeVisible(level);
    for (auto* b : { &eqOnButton, &flatButton, &removeButton, &closeButton })
        addAndMakeVisible(*b);
    addAndMakeVisible(copyButton);
    addAndMakeVisible(toneButton);
    toneButton.setTooltip("TONES: save this amp's whole sound (capture, pedals, IR, EQs, INPUT / OUTPUT) under a name, "
                          "or load a saved tone into this amp");
    toneButton.onClick = [this] { if (slot >= 0) showToneMenu(proc, slot, &toneButton); };
    closeButton.onClick = [this] { if (onClose) onClose(); };
    closeButton.setTooltip("Close EDIT and return to the gate and tuner");
    closeButton.getProperties().set("redAlways", true);
    eqOnButton.setClickingTogglesState(true);
    flatButton.onClick = [this] {
        if (slot < 0) return;
        const auto d = ampsurd::ParametricEq::defaultBands();
        for (int b = 0; b < ampsurd::ParametricEq::kNumBands; ++b)
        {
            setParamValue(proc, AmpsurdProcessor::bandParamId(slot, b, "gain"), 0.0f);
            setParamValue(proc, AmpsurdProcessor::bandParamId(slot, b, "freq"), d[(size_t) b].freqHz);
            setParamValue(proc, AmpsurdProcessor::bandParamId(slot, b, "q"), d[(size_t) b].q);
        }
        setParamValue(proc, AmpsurdProcessor::slotParamId(slot, "eqOut"), 0.0f); // and its VOLUME
    };
    removeButton.onClick = [this] { if (slot >= 0) proc.unloadCapture(slot); };
    removeButton.setTooltip("Remove the capture (and its IR) from this slot");
    flatButton.setTooltip("Reset all ten bands of this amp's EQ");
    setSlot(-1);
}

void EditPanel::setSlot(int s)
{
    slot = s;
    graph.setSlot(s);
    align.setSlot(s);
    level.setSlot(s);
    pedals.setSlot(s);
    copyButton.setTarget(s);
    eqOnAtt.reset();
    if (s >= 0)
        eqOnAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc.params, AmpsurdProcessor::slotParamId(s, "eqOn"), eqOnButton);
    for (juce::Component* c : { (juce::Component*) &graph, (juce::Component*) &align, (juce::Component*) &level, (juce::Component*) &pedals, (juce::Component*) &eqOnButton,
                                (juce::Component*) &flatButton, (juce::Component*) &removeButton, (juce::Component*) &copyButton, (juce::Component*) &toneButton,
                                (juce::Component*) &closeButton })
        c->setVisible(s >= 0);
    refresh();
    repaint();
}

void EditPanel::resized()
{
    auto r = getLocalBounds().reduced(16, 12);
    auto header = r.removeFromTop(26);
    closeButton.setBounds(header.removeFromRight(72));
    header.removeFromRight(8);
    removeButton.setBounds(header.removeFromRight(100));
    header.removeFromRight(8);
    flatButton.setBounds(header.removeFromRight(64));
    header.removeFromRight(8);
    copyButton.setBounds(header.removeFromRight(100)); // wide enough for CANCEL COPY
    header.removeFromRight(8);
    eqOnButton.setBounds(header.removeFromRight(64));
    header.removeFromRight(24);
    toneButton.setBounds(header.removeFromRight(80));
    r.removeFromTop(10);
    auto right = r.removeFromRight(300);
    r.removeFromRight(24);
    pedals.setBounds(r.removeFromBottom(PedalChain::kHeight)); // two rows: before the amp / after the amp
    r.removeFromBottom(8);
    graph.setBounds(r);
    align.setBounds(right.removeFromTop(134));
    right.removeFromTop(6);
    level.setBounds(right.removeFromTop(64));
}

void EditPanel::paint(juce::Graphics& g)
{
    g.setColour(line);
    g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(sectionBorder * 0.5f), 3.0f, sectionBorder);
    if (slot < 0)
    {
        g.setColour(textFaint);
        g.setFont(Fonts::get().regular(13.0f));
        g.drawText("Press EDIT on an amp to adjust its EQ, alignment and level. The blend works without it.",
                   getLocalBounds(), juce::Justification::centred, false);
        return;
    }
    auto header = getLocalBounds().reduced(16, 12).removeFromTop(26);
    drawLabel(g, "EDIT  /  AMP " + juce::String(slot + 1), header.removeFromLeft(130), accent, juce::Justification::centredLeft, 11.0f);
    g.setColour(textDim);
    g.setFont(Fonts::get().regular(12.5f));
    g.drawText(title, header.withTrimmedRight(420), juce::Justification::centredLeft, true);
}

void EditPanel::refresh()
{
    if (slot >= 0)
    {
        const auto st = proc.getSlotStatus(slot);
        if (st.fileName != title) { title = st.fileName; repaint(); }
        if (st.state == AmpsurdProcessor::SlotState::empty)
        {
            setSlot(-1);
            return;
        }
        graph.refreshIfChanged();
        align.refresh();
        level.refresh();
        pedals.refresh();
    }
}

// =============================================================================================
// PedalChain
// =============================================================================================
PedalChain::PedalChain(AmpsurdProcessor& p) : proc(p)
{
    for (int k = 0; k < AmpsurdProcessor::kNumPedals; ++k)
    {
        auto& b = blocks[(size_t) k];
        for (auto* c : { (juce::Component*) &b.name, (juce::Component*) &b.on, (juce::Component*) &b.level }) addAndMakeVisible(*c);
        b.name.setWantsKeyboardFocus(false);
        b.on.setWantsKeyboardFocus(false);
        b.on.setClickingTogglesState(true);
        b.level.setSliderStyle(juce::Slider::LinearHorizontal);
        b.level.setTextBoxStyle(juce::Slider::TextBoxRight, false, 62, 20);
        b.level.setTextBoxIsEditable(true);
        b.level.setDoubleClickReturnValue(true, 0.0);
        b.level.setWantsKeyboardFocus(false);
        b.name.onClick = [this, k] {
            if (slot < 0) return;
            const auto st = proc.getPedalStatus(slot, k);
            if (st.state == AmpsurdProcessor::SlotState::empty) { chooseFile(k); return; }
            juce::PopupMenu m;
            m.addItem(1, "Load another pedal capture...");
            m.addItem(2, "Remove this pedal");
            m.addItem(3, "Show file location", juce::File(st.path).exists());
            m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&blocks[(size_t) k].name), [this, k](int r) {
                if (slot < 0) return;
                if (r == 1) juce::Timer::callAfterDelay(150, [sp = juce::Component::SafePointer<PedalChain>(this), k] { if (sp != nullptr) sp->chooseFile(k); });
                if (r == 2) proc.removePedal(slot, k);
                if (r == 3) juce::File(proc.getPedalStatus(slot, k).path).revealToUser();
            });
        };
        b.on.setTooltip("Pedal on / bypassed (a bypassed pedal uses no CPU)");
        b.level.setTooltip("How loud this pedal drives the next block (like a pedal's LEVEL knob). Double-click: 0 dB");
    }
    addAndMakeVisible(gateButton);
    gateButton.setClickingTogglesState(true);
    gateButton.setWantsKeyboardFocus(false);
    gateButton.setTooltip("GATE: this amp's own noise gate (also on the amp's card). It listens to your guitar and silences "
                          "this amp between notes - in addition to the NOISE GATE below");
    for (auto* sl : { &gateThreshold, &gateDecay })
    {
        sl->setSliderStyle(juce::Slider::LinearHorizontal);
        sl->setTextBoxStyle(juce::Slider::TextBoxRight, false, 62, 20);
        sl->setTextBoxIsEditable(true);
        sl->setWantsKeyboardFocus(false);
        addAndMakeVisible(*sl);
    }
    gateThreshold.setDoubleClickReturnValue(true, ampsurd::NoiseGate::kDefaultThresholdDb);
    gateDecay.setDoubleClickReturnValue(true, ampsurd::NoiseGate::kDefaultDecayMs);
    gateThreshold.setTooltip("Gate THRESHOLD: below this level (your guitar) the amp is silenced. Higher = closes earlier. "
                             "Double-click: -70 dB");
    gateDecay.setTooltip("Gate DECAY: how long the amp fades out when the gate closes. Double-click: 120 ms");
}

void PedalChain::setSlot(int s)
{
    slot = s;
    for (int k = 0; k < AmpsurdProcessor::kNumPedals; ++k)
    {
        auto& b = blocks[(size_t) k];
        b.onAtt.reset();
        b.levelAtt.reset();
        if (s < 0) continue;
        const juce::String pk = "ped" + juce::String(k + 1);
        b.onAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
            proc.params, AmpsurdProcessor::slotParamId(s, (pk + "On").toRawUTF8()), b.on);
        b.levelAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            proc.params, AmpsurdProcessor::slotParamId(s, (pk + "Level").toRawUTF8()), b.level);
        b.level.textFromValueFunction = [](double v) { return (v > 0.04 ? "+" : "") + juce::String(v, 1) + " dB"; };
        b.level.valueFromTextFunction = [](const juce::String& t) { return t.retainCharacters("+-.0123456789").getDoubleValue(); };
        b.level.updateText();
    }
    gateAtt.reset();
    gateThrAtt.reset();
    gateDecayAtt.reset();
    if (s >= 0)
    {
        gateAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc.params, AmpsurdProcessor::slotParamId(s, "gateOn"), gateButton);
        gateThrAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.params, AmpsurdProcessor::slotParamId(s, "gateThreshold"), gateThreshold);
        gateDecayAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.params, AmpsurdProcessor::slotParamId(s, "gateDecay"), gateDecay);
        gateThreshold.textFromValueFunction = [](double v) { return juce::String(v, 1) + " dB"; };
        gateThreshold.valueFromTextFunction = [](const juce::String& t) { return t.retainCharacters("-.0123456789").getDoubleValue(); };
        gateDecay.textFromValueFunction = [](double v) { return juce::String(juce::roundToInt(v)) + " ms"; };
        gateDecay.valueFromTextFunction = [](const juce::String& t) { return t.retainCharacters(".0123456789").getDoubleValue(); };
        gateThreshold.updateText();
        gateDecay.updateText();
    }
    for (juce::Component* c : { (juce::Component*) &gateButton, (juce::Component*) &gateThreshold, (juce::Component*) &gateDecay })
        c->setVisible(s >= 0);
    shown = "?";
    refresh();
}

void PedalChain::refresh()
{
    if (slot < 0) return;
    juce::String sig;
    for (int k = 0; k < AmpsurdProcessor::kNumPedals; ++k)
    {
        const auto st = proc.getPedalStatus(slot, k);
        sig << (int) st.state << st.fileName << ";";
    }
    if (sig == shown) return;
    shown = sig;
    using S = AmpsurdProcessor::SlotState;
    for (int k = 0; k < AmpsurdProcessor::kNumPedals; ++k)
    {
        auto& b = blocks[(size_t) k];
        const auto st = proc.getPedalStatus(slot, k);
        const bool has = st.state == S::loaded;
        // a loaded pedal's name is its menu: a drop-down arrow at the right (owner 2026-11-26)
        b.name.getProperties().set("menuArrow", st.state != S::empty && st.state != S::loading);
        b.name.setButtonText(st.state == S::empty ? juce::String("+ PEDAL " + juce::String(k + 1))
                             : st.state == S::loading ? juce::String("Loading...")
                             : st.state == S::missing ? st.fileName + " ?"
                             : st.state == S::error ? juce::String("ERROR - click") : st.fileName);
        b.name.setTooltip(st.state == S::empty ? "Add a pedal capture (.nam: boost, overdrive, preamp...) BEFORE this amp - or drop the file here. "
                                                 "It drives the amp like a real pedal. Uses as much CPU as an amp."
                          : "Click: pedal menu (load another pedal, remove it, show the file)\n\n" + (st.info.isNotEmpty() ? st.info : st.path));
        b.on.setEnabled(has);
        b.level.setEnabled(has);
        b.on.setVisible(st.state != S::empty);
        b.level.setVisible(st.state != S::empty);
    }
    resized();
    repaint();
}

void PedalChain::resized()
{
    // row 1: BEFORE THE AMP  [PEDAL 1 v] ON LEVEL  ->  [PEDAL 2 v] ON LEVEL  ->  AMP
    // row 2: AFTER THE AMP   GATE  THRESHOLD  DECAY
    // (owner 2026-11-26: in one row the pedal's name - its menu - had shrunk to a thin bar nobody recognised)
    auto all = getLocalBounds();
    auto r = all.removeFromTop(kRow);
    all.removeFromTop(kGap);
    auto g = all.removeFromTop(kRow);
    r.removeFromLeft(118); // "BEFORE THE AMP"
    g.removeFromLeft(118); // "AFTER THE AMP"
    gateButton.setBounds(g.removeFromLeft(56));
    g.removeFromLeft(12);
    const int gw = juce::jmin(240, (g.getWidth() - 12) / 2);
    gateThreshold.setBounds(g.removeFromLeft(gw));
    g.removeFromLeft(12);
    gateDecay.setBounds(g.removeFromLeft(gw));
    const int arrow = 26;
    const int bw = (r.getWidth() - arrow * 2 - 44) / AmpsurdProcessor::kNumPedals; // "AMP" at the end
    for (int k = 0; k < AmpsurdProcessor::kNumPedals; ++k)
    {
        auto& b = blocks[(size_t) k];
        b.area = r.removeFromLeft(bw);
        auto a = b.area;
        const bool used = b.on.isVisible();
        if (used)
        {
            // the name (= the pedal's menu) keeps a readable width; LEVEL gives way first, down to its value box
            const int nameMin = 112;
            const int levelW = juce::jlimit(juce::jmin(66, juce::jmax(0, a.getWidth() - 48)), 124, a.getWidth() - nameMin - 48);
            b.level.setBounds(a.removeFromRight(levelW));
            a.removeFromRight(4);
            b.on.setBounds(a.removeFromRight(40));
            a.removeFromRight(4);
        }
        b.name.setBounds(a);
        r.removeFromLeft(arrow);
    }
}

void PedalChain::paint(juce::Graphics& g)
{
    if (slot < 0) return;
    const auto row1 = getLocalBounds().removeFromTop(kRow);
    const auto row2 = getLocalBounds().withTrimmedTop(kRow + kGap).removeFromTop(kRow);
    drawLabel(g, "BEFORE THE AMP", row1.withWidth(114), textDim, juce::Justification::centredLeft, 10.5f);
    drawLabel(g, "AFTER THE AMP", row2.withWidth(114), textDim, juce::Justification::centredLeft, 10.5f);
    g.setColour(textDim);
    g.setFont(Fonts::get().regular(14.0f));
    for (int k = 0; k < AmpsurdProcessor::kNumPedals; ++k)
    {
        const auto& a = blocks[(size_t) k].area;
        g.drawText(juce::String::charToString((juce::juce_wchar) 0x2192), juce::Rectangle<int>(a.getRight(), row1.getY(), 26, kRow),
                   juce::Justification::centred, false);
    }
    drawLabel(g, "AMP", juce::Rectangle<int>(blocks.back().area.getRight() + 26, row1.getY(), 44, kRow), text, juce::Justification::centredLeft, 11.0f);
}

bool PedalChain::isInterestedInFileDrag(const juce::StringArray& files)
{
    return slot >= 0 && files.size() == 1 && juce::File(files[0]).hasFileExtension(".nam");
}

void PedalChain::filesDropped(const juce::StringArray& files, int x, int)
{
    if (slot < 0 || files.isEmpty()) return;
    int k = 0;
    for (int i = 0; i < AmpsurdProcessor::kNumPedals; ++i)
        if (x >= blocks[(size_t) i].area.getX()) k = i;
    proc.loadPedal(slot, k, juce::File(files[0]));
}

void PedalChain::chooseFile(int k)
{
    if (slot < 0) return;
    // Opens where a pedal was last picked from (remembered between runs), otherwise in Documents -
    // never in the folder of whatever pack the current pedal or amp came from.
    juce::PropertiesFile::Options o;
    o.applicationName = "AMPSURD"; o.filenameSuffix = ".settings"; o.osxLibrarySubFolder = "Application Support";
    juce::File start;
    {
        juce::PropertiesFile pf(o);
        start = juce::File(pf.getValue("lastPedalFolder"));
    }
    if (start.getFullPathName().isEmpty() || !start.isDirectory()) start = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
    chooser = std::make_unique<juce::FileChooser>("Pedal capture " + juce::String(k + 1) + " before amp " + juce::String(slot + 1), start, "*.nam");
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                         [this, k, o](const juce::FileChooser& fc) {
                             const auto f = fc.getResult();
                             if (!f.existsAsFile()) return;
                             juce::PropertiesFile pf(o);
                             pf.setValue("lastPedalFolder", f.getParentDirectory().getFullPathName());
                             pf.saveIfNeeded();
                             if (slot >= 0) proc.loadPedal(slot, k, f);
                         });
}

// =============================================================================================
// FxSection: delays, reverb, flanger
// =============================================================================================
FxSection::Row FxSection::makeRow(const juce::String& label, const juce::String& paramId)
{
    Row r;
    r.label = label;
    r.slider = std::make_unique<juce::Slider>(juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight);
    r.slider->setTextBoxStyle(juce::Slider::TextBoxRight, false, 86, 22);
    r.slider->setTextBoxIsEditable(true); // click the value and type it, e.g. 756
    r.slider->setTooltip(label + ": drag, or click the value and type it");
    addChildComponent(*r.slider);
    r.att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.params, paramId, *r.slider);
    return r;
}

std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> FxSection::attachButton(juce::Button& b, const juce::String& id)
{
    b.setClickingTogglesState(true);
    addChildComponent(b);
    return std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc.params, id, b);
}

FxSection::FxSection(AmpsurdProcessor& p) : proc(p)
{
    const char* names[6] = { "DELAY 1", "DELAY 2", "REVERB", "FLANGER", "PITCH", "LOW END" };
    for (int i = 0; i < 6; ++i)
    {
        selector[(size_t) i].setButtonText(names[i]);
        selector[(size_t) i].onClick = [this, i] { select(i); };
        selector[(size_t) i].setTooltip("Show this effect's controls (lit = the effect is on)");
        addAndMakeVisible(selector[(size_t) i]);
    }
    for (int d = 0; d < 2; ++d)
    {
        const juce::String id = "fxD" + juce::String(d + 1);
        dOn[(size_t) d].setButtonText("ON");
        dSync[(size_t) d].setButtonText("SYNC");
        dPing[(size_t) d].setButtonText("PING-PONG");
        buttonAtts.push_back(attachButton(dOn[(size_t) d], id + "On"));
        buttonAtts.push_back(attachButton(dSync[(size_t) d], id + "Sync"));
        buttonAtts.push_back(attachButton(dPing[(size_t) d], id + "PingPong"));
        dSync[(size_t) d].setTooltip("SYNC: delay time as a note value of the tempo");
        dPing[(size_t) d].setTooltip("PING-PONG: repeats alternate left / right");
        dNote[(size_t) d].addItemList(AmpsurdProcessor::delayNoteNames(), 1);
        addChildComponent(dNote[(size_t) d]);
        noteAtts[(size_t) d] = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(proc.params, id + "Note", dNote[(size_t) d]);
        dRows[(size_t) d][0] = makeRow("TIME", id + "Time");
        dRows[(size_t) d][1] = makeRow("FEEDBACK", id + "Feedback");
        dRows[(size_t) d][2] = makeRow("LEVEL", id + "Level");
        dRows[(size_t) d][3] = makeRow("TONE", id + "Tone");
    }
    tempoRow = makeRow("TEMPO", "tempo");
    tapButton.onClick = [this] { tap(); };
    tapButton.setTooltip("Tap the tempo (at least two taps)");
    addChildComponent(tapButton);

    rOn.setButtonText("ON");
    buttonAtts.push_back(attachButton(rOn, "fxRevOn"));
    for (int t = 0; t < ampsurd::kNumReverbTypes; ++t)
    {
        rType[(size_t) t].setButtonText(ampsurd::reverbTypeName((ampsurd::ReverbType) t));
        rType[(size_t) t].onClick = [this, t] {
            // a type sets its typical decay, pre-delay and tone (all adjustable afterwards)
            setParamValue(proc, "fxRevType", (float) t);
            const auto d = ampsurd::reverbTypeDefaults((ampsurd::ReverbType) t);
            setParamValue(proc, "fxRevDecay", d.decaySeconds);
            setParamValue(proc, "fxRevPreDelay", d.preDelayMs);
            setParamValue(proc, "fxRevTone", d.toneHz);
        };
        addChildComponent(rType[(size_t) t]);
    }
    rRows[0] = makeRow("DECAY", "fxRevDecay");
    rRows[1] = makeRow("PRE-DELAY", "fxRevPreDelay");
    rRows[2] = makeRow("TONE", "fxRevTone");
    rRows[3] = makeRow("LOW CUT", "fxRevLowCut"); // (HiMMP study, owner 2026-12-25)
    rRows[4] = makeRow("LEVEL", "fxRevLevel");
    rRows[3].slider->setTooltip("No reverb below this frequency: the reverb does not muddy the low mids (default 150 Hz)");

    buttonAtts.push_back(attachButton(tlOn, "tlOn"));
    buttonAtts.push_back(attachButton(lmOn, "lowMonoOn"));
    tlOn.setTooltip("TIGHT LOW: turns the lows (below FREQ) down when they boom - on palm mutes - by at most AMOUNT; open chords stay "
                    "full. HiMMP study: most metal producers do this on rhythm guitars (about 2-3 dB)");
    lmOn.setTooltip("LOW MONO: everything below MONO BELOW in mono, centred (amps panned L / R keep their width above it). "
                    "After everything else, also after DOUBLER's own LOW MONO");
    lRows[0] = makeRow("AMOUNT", "tlAmount");
    lRows[1] = makeRow("FREQ", "tlFreq");
    lRows[2] = makeRow("SENS", "tlSens");
    lRows[3] = makeRow("MONO BELOW", "lowMonoFreq");
    lRows[0].slider->setTooltip("The most the lows are turned down (0 - 6 dB; 2 - 3 dB is typical)");
    lRows[1].slider->setTooltip("Below this the lows are controlled (100 - 250 Hz)");
    lRows[2].slider->setTooltip("How easily it reacts: 50 % = hard palm mutes get the full AMOUNT, normal open chords hardly anything");
    lRows[3].slider->setTooltip("LOW MONO: below this frequency the output is mono (80 - 200 Hz)");

    fOn.setButtonText("ON");
    buttonAtts.push_back(attachButton(fOn, "fxFlOn"));
    fRows[0] = makeRow("RATE", "fxFlRate");
    fRows[1] = makeRow("DEPTH", "fxFlDepth");
    fRows[2] = makeRow("FEEDBACK", "fxFlFeedback");
    fRows[3] = makeRow("MIX", "fxFlMix");

    pOn.setButtonText("ON");
    buttonAtts.push_back(attachButton(pOn, "pitchOn"));
    pOn.setTooltip("Tune the whole guitar up or down (before the amps). Adds about 5 ms delay while on.");
    pRows[0] = makeRow("SEMITONES", "pitchSemi");
    pRows[1] = makeRow("CENTS", "pitchCents");
    const std::pair<const char*, int> tunings[4] = { { "Eb  -1", -1 }, { "D  -2", -2 }, { "C#  -3", -3 }, { "C  -4", -4 } };
    for (int t = 0; t < 4; ++t)
    {
        pPreset[(size_t) t].setButtonText(tunings[t].first);
        pPreset[(size_t) t].setTooltip("Standard tuning down to " + juce::String(tunings[t].first).upToFirstOccurrenceOf(" ", false, false));
        const int semi = tunings[t].second;
        pPreset[(size_t) t].onClick = [this, semi] {
            setParamValue(proc, "pitchSemi", (float) semi);
            setParamValue(proc, "pitchCents", 0.0f);
            setParamValue(proc, "pitchOn", 1.0f);
        };
        addChildComponent(pPreset[(size_t) t]);
    }
    select(0);
}

void FxSection::tap()
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (!taps.empty() && now - taps.back() > 2000.0) taps.clear();
    taps.push_back(now);
    if (taps.size() > 5) taps.erase(taps.begin());
    if (taps.size() >= 2)
    {
        const double avg = (taps.back() - taps.front()) / (double) (taps.size() - 1);
        setParamValue(proc, "tempo", (float) juce::jlimit(40.0, 240.0, 60000.0 / avg));
    }
}

void FxSection::select(int which)
{
    selected = which;
    for (int i = 0; i < 6; ++i) selector[(size_t) i].setToggleState(i == which, juce::dontSendNotification);
    for (int d = 0; d < 2; ++d)
    {
        const bool v = which == d;
        for (juce::Component* c : { (juce::Component*) &dOn[(size_t) d], (juce::Component*) &dSync[(size_t) d],
                                    (juce::Component*) &dPing[(size_t) d], (juce::Component*) &dNote[(size_t) d] })
            c->setVisible(v);
        for (auto& r : dRows[(size_t) d]) r.slider->setVisible(v);
    }
    tempoRow.slider->setVisible(which < 2);
    tapButton.setVisible(which < 2);
    rOn.setVisible(which == 2);
    for (auto& b : rType) b.setVisible(which == 2);
    for (auto& r : rRows) r.slider->setVisible(which == 2);
    fOn.setVisible(which == 3);
    for (auto& r : fRows) r.slider->setVisible(which == 3);
    pOn.setVisible(which == 4);
    for (auto& r : pRows) r.slider->setVisible(which == 4);
    for (auto& b : pPreset) b.setVisible(which == 4);
    tlOn.setVisible(which == 5);
    lmOn.setVisible(which == 5);
    for (auto& r : lRows) r.slider->setVisible(which == 5);
    resized();
    refresh();
    repaint();
}

void FxSection::resized()
{
    auto r = getLocalBounds();
    auto sel = r.removeFromTop(26);
    const int sw = (sel.getWidth() - 5 * 4) / 6;
    for (int i = 0; i < 6; ++i)
    {
        selector[(size_t) i].setBounds(i == 5 ? sel : sel.removeFromLeft(sw));
        if (i < 5) sel.removeFromLeft(4);
    }
    r.removeFromTop(10);
    auto ctl = r.removeFromTop(26);
    r.removeFromTop(8);
    auto placeRows = [&](auto& rows, juce::Rectangle<int> area) {
        for (auto& row : rows)
        {
            auto line = area.removeFromTop(24);
            area.removeFromTop(6);
            row.slider->setBounds(line.withTrimmedLeft(84));
        }
    };
    if (selected < 2)
    {
        const int d = selected;
        auto c = ctl;
        dOn[(size_t) d].setBounds(c.removeFromLeft(56));
        c.removeFromLeft(8);
        dPing[(size_t) d].setBounds(c.removeFromLeft(96));
        c.removeFromLeft(8);
        dSync[(size_t) d].setBounds(c.removeFromLeft(60));
        c.removeFromLeft(8);
        dNote[(size_t) d].setBounds(c.removeFromLeft(118));
        placeRows(dRows[(size_t) d], r);
        auto t = r.withTrimmedTop(4 * 30).removeFromTop(24);
        tapButton.setBounds(t.removeFromRight(48));
        t.removeFromRight(8);
        tempoRow.slider->setBounds(t.withTrimmedLeft(84));
    }
    else if (selected == 2)
    {
        auto c = ctl;
        rOn.setBounds(c.removeFromLeft(56));
        c.removeFromLeft(8);
        const int bw = (c.getWidth() - 4 * 4) / 5;
        for (int t = 0; t < 5; ++t)
        {
            rType[(size_t) t].setBounds(t == 4 ? c : c.removeFromLeft(bw));
            if (t < 4) c.removeFromLeft(4);
        }
        placeRows(rRows, r);
    }
    else if (selected == 3)
    {
        fOn.setBounds(ctl.removeFromLeft(56));
        placeRows(fRows, r);
    }
    else if (selected == 5)
    {
        auto c = ctl;
        tlOn.setBounds(c.removeFromLeft(96));
        lmOn.setBounds(c.removeFromRight(96));
        placeRows(lRows, r);
    }
    else
    {
        auto c = ctl;
        pOn.setBounds(c.removeFromLeft(56));
        c.removeFromLeft(14);
        for (auto& b : pPreset)
        {
            b.setBounds(c.removeFromLeft(70));
            c.removeFromLeft(6);
        }
        placeRows(pRows, r);
    }
}

void FxSection::paint(juce::Graphics& g)
{
    auto drawRowLabels = [&](auto& rows, bool enabled) {
        for (auto& row : rows)
            if (row.slider->isVisible())
                drawLabel(g, row.label, { 0, row.slider->getY(), 82, row.slider->getHeight() }, enabled ? textDim : textFaint);
    };
    if (selected < 2)
    {
        const bool on = proc.isFxActive(selected);
        drawRowLabels(dRows[(size_t) selected], on);
        drawLabel(g, "TEMPO", { 0, tempoRow.slider->getY(), 82, 24 }, textDim);
        if (syncInfo.isNotEmpty())
        {
            g.setColour(textDim);
            g.setFont(Fonts::get().regular(12.0f));
            g.drawText(syncInfo, dNote[(size_t) selected].getBounds().withX(dNote[(size_t) selected].getRight() + 8).withRight(getWidth()),
                       juce::Justification::centredLeft, true);
        }
    }
    else if (selected == 2) drawRowLabels(rRows, proc.isFxActive(2));
    else if (selected == 3) drawRowLabels(fRows, proc.isFxActive(3));
    else if (selected == 5)
    {
        const bool tl = proc.isTightLowOn(), lm = proc.isLowMonoOn();
        for (int i = 0; i < 4; ++i)
            drawLabel(g, lRows[(size_t) i].label, { 0, lRows[(size_t) i].slider->getY(), 82, lRows[(size_t) i].slider->getHeight() },
                      (i < 3 ? tl : lm) ? textDim : textFaint);
        // the reduction now (0 .. 6 dB)
        auto m = juce::Rectangle<int>(tlOn.getRight() + 12, tlOn.getY() + 9, juce::jmax(40, lmOn.getX() - tlOn.getRight() - 24), 8);
        g.setColour(line);
        g.drawRect(m, 1);
        g.setColour(tl ? text : textFaint);
        g.fillRect(m.reduced(1).withWidth((int) ((m.getWidth() - 2) * juce::jlimit(0.0f, 1.0f, tlShown / 6.0f))));
        drawLabel(g, tl ? (tlShown >= 0.05f ? "-" : "") + juce::String(tlShown, 1) + " DB LESS LOWS" : juce::String("OFF"), m.withY(m.getY() - 16).withHeight(14), textDim,
                  juce::Justification::centredLeft, 10.0f);
    }
    else
    {
        drawRowLabels(pRows, proc.isFxActive(4));
        g.setColour(textDim);
        g.setFont(Fonts::get().regular(12.0f));
        g.drawFittedText("Tunes the whole guitar before the amps, as if the strings were re-tuned (the tuner still shows the real strings). "
                         "Adds about 5 ms delay while on; best within 1 - 5 semitones.",
                         juce::Rectangle<int>(0, pRows[1].slider->getBottom() + 14, getWidth(), 40), juce::Justification::topLeft, 3);
    }
}

void FxSection::refresh()
{
    {
        const float gr = proc.getAndResetTightLowDb();
        const float shown = gr > tlShown ? gr : tlShown * 0.9f;
        if (std::abs(shown - tlShown) > 0.05f && selected == 5) repaint();
        tlShown = shown < 0.05f ? 0.0f : shown;
    }
    for (int i = 0; i < 6; ++i)
    {
        const bool on = proc.isFxActive(i);
        if ((bool) selector[(size_t) i].getProperties().getWithDefault("lit", false) != on)
        {
            selector[(size_t) i].getProperties().set("lit", on);
            selector[(size_t) i].repaint();
            repaint();
        }
    }
    if (selected < 2)
    {
        const int d = selected;
        const bool sync = paramValue(proc, "fxD" + juce::String(d + 1) + "Sync") > 0.5f;
        dRows[(size_t) d][0].slider->setEnabled(!sync);
        dNote[(size_t) d].setEnabled(sync);
        const bool host = proc.hostProvidesTempo();
        tempoRow.slider->setEnabled(!host);
        tapButton.setEnabled(!host);
        juce::String info;
        if (sync)
        {
            const double ms = 60000.0 / proc.getTempoBpm()
                            * AmpsurdProcessor::delayNoteBeats((int) paramValue(proc, "fxD" + juce::String(d + 1) + "Note"));
            info = "= " + juce::String(ms, 1) + " ms" + (host ? "  (host tempo " + juce::String(proc.getTempoBpm(), 1) + ")" : juce::String());
        }
        else if (host)
            info = "host tempo " + juce::String(proc.getTempoBpm(), 1) + " BPM";
        if (info != syncInfo) { syncInfo = info; repaint(); }
    }
    else if (selected == 2)
    {
        const int type = (int) paramValue(proc, "fxRevType");
        for (int t = 0; t < 5; ++t) rType[(size_t) t].setToggleState(t == type, juce::dontSendNotification);
    }
}

// =============================================================================================
// GlobalEqPanel: the same EQ as the amps, on the complete blend; no alignment.
// =============================================================================================
GlobalEqPanel::GlobalEqPanel(AmpsurdProcessor& p) : proc(p), tuner(p), graph(p), fx(p), copyButton(p)
{
    addAndMakeVisible(tuner);
    addAndMakeVisible(copyButton);
    copyButton.setTarget(AmpsurdProcessor::kGlobalEq);
    addAndMakeVisible(graph);
    addAndMakeVisible(fx);
    graph.setSlot(AmpsurdProcessor::kGlobalEq);
    for (auto* b : { &eqOnButton, &flatButton, &closeButton })
        addAndMakeVisible(*b);
    eqOnButton.setClickingTogglesState(true);
    eqOnAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        proc.params, AmpsurdProcessor::slotParamId(AmpsurdProcessor::kGlobalEq, "eqOn"), eqOnButton);
    eqOnButton.setTooltip("Switch the Global EQ on or off (it shapes the complete sound, after the blend)");
    flatButton.setTooltip("Reset all ten bands of the Global EQ");
    closeButton.setTooltip("Back to Frankenstein");
    closeButton.getProperties().set("redAlways", true);
    closeButton.onClick = [this] { if (onClose) onClose(); };
    flatButton.onClick = [this] {
        const auto d = ampsurd::ParametricEq::defaultBands();
        for (int b = 0; b < ampsurd::ParametricEq::kNumBands; ++b)
        {
            setParamValue(proc, AmpsurdProcessor::bandParamId(AmpsurdProcessor::kGlobalEq, b, "gain"), 0.0f);
            setParamValue(proc, AmpsurdProcessor::bandParamId(AmpsurdProcessor::kGlobalEq, b, "freq"), d[(size_t) b].freqHz);
            setParamValue(proc, AmpsurdProcessor::bandParamId(AmpsurdProcessor::kGlobalEq, b, "q"), d[(size_t) b].q);
        }
        setParamValue(proc, AmpsurdProcessor::slotParamId(AmpsurdProcessor::kGlobalEq, "eqOut"), 0.0f); // and its VOLUME
    };
}

namespace { constexpr int kTunerColumnW = 236; }

void GlobalEqPanel::resized()
{
    auto all = getLocalBounds();
    tuner.setBounds(all.removeFromLeft(kTunerColumnW));
    auto r = all.reduced(16, 12);
    auto left = r.removeFromLeft((int) (r.getWidth() * 0.5f));
    r.removeFromLeft(24);
    fx.setBounds(r);
    auto eqHeader = left.removeFromTop(26);
    flatButton.setBounds(eqHeader.removeFromRight(64));
    eqHeader.removeFromRight(8);
    copyButton.setBounds(eqHeader.removeFromRight(100)); // wide enough for CANCEL COPY
    eqHeader.removeFromRight(8);
    eqOnButton.setBounds(eqHeader.removeFromRight(64));
    eqHeader.removeFromRight(8);
    closeButton.setBounds(eqHeader.removeFromRight(64));
    left.removeFromTop(8);
    graph.setBounds(left);
}

void GlobalEqPanel::paint(juce::Graphics& g)
{
    g.setColour(line);
    g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(sectionBorder * 0.5f), 3.0f, sectionBorder);
    g.fillRect((float) kTunerColumnW, 12.0f, 1.0f, (float) getHeight() - 24.0f); // tuner | EQ and effects
    auto r = getLocalBounds().withTrimmedLeft(kTunerColumnW).reduced(16, 12);
    auto header = r.removeFromTop(26);
    drawLabel(g, "GLOBAL", header.removeFromLeft(62), accent, juce::Justification::centredLeft, 11.0f);
    drawLabel(g, "EQ", header.removeFromLeft(40), proc.isGlobalEqOn() ? text : textFaint);
}

void GlobalEqPanel::refresh()
{
    tuner.refresh();
    graph.refreshIfChanged();
    fx.refresh();
}

// =============================================================================================
// PlayerPanel
// =============================================================================================
namespace
{
juce::String clock(double seconds)
{
    const int total = (int) std::floor(seconds * 10.0);
    return juce::String(total / 600).paddedLeft('0', 2) + ":" + juce::String((total / 10) % 60).paddedLeft('0', 2) + "." + juce::String(total % 10);
}
} // namespace

// ---------------------------------------------------------------------------------------------
// Timeline
// ---------------------------------------------------------------------------------------------
Timeline::Timeline(PlayerRecorder& p) : player(p)
{
    setRepaintsOnMouseActivity(false);
    thumbs.onNew = [this] { if (videoLaneShown) repaint(videoLane()); };
    scroll.setAutoHide(false);
    scroll.addListener(this);
    scroll.setColour(juce::ScrollBar::thumbColourId, textFaint);
    scroll.setColour(juce::ScrollBar::trackColourId, raised);
    addAndMakeVisible(scroll);

    auto panText = [](double v) {
        const int p = juce::roundToInt(v);
        return p == 0 ? juce::String("C") : (p < 0 ? "L" : "R") + juce::String(std::abs(p));
    };
    backPan.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    backPan.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    backPan.setRange(-100.0, 100.0, 1.0);
    backPan.setValue(player.getBackingPan() * 100.0, juce::dontSendNotification);
    backPan.setDoubleClickReturnValue(true, 0.0);
    backPan.setWantsKeyboardFocus(false);
    backPan.setPopupDisplayEnabled(true, true, nullptr);
    backPan.textFromValueFunction = panText;
    backPan.setTooltip("BALANCE of the backing track: turn left / right to hear more of its left / right side. Double-click: centre");
    backPan.onValueChange = [this] { player.setBackingPan((float) backPan.getValue() / 100.0f); };
    addAndMakeVisible(backPan);

    for (int t = 0; t < kTracks; ++t)
    {
        auto& rb = reampButtons[(size_t) t];
        rb.setButtonText("REAMP");
        rb.setClickingTogglesState(false);
        rb.setWantsKeyboardFocus(false);
        rb.setTooltip("REAMP: playback sends this track's DI (the dry guitar recorded with it) into AMPSURD instead of your live guitar - "
                      "change the sound and hear the take with it. The take itself is silent meanwhile. Lit = on");
        rb.onClick = [this, t] { if (onReamp) onReamp(t); };
        addChildComponent(rb);
        auto& pb = printButtons[(size_t) t];
        pb.setButtonText("PRINT");
        pb.setWantsKeyboardFocus(false);
        pb.setTooltip("PRINT: plays the whole track's DI through the current sound once and makes that the take (the old one stays "
                      "under it: Ctrl+Z / Cmd+Z). STOP cancels");
        pb.onClick = [this, t] { if (onPrint) onPrint(t); };
        addChildComponent(pb);
        auto& pan = pans[(size_t) t];
        pan.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        pan.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        pan.setPopupDisplayEnabled(true, true, nullptr);
        pan.textFromValueFunction = panText;
        pan.setRange(-100.0, 100.0, 1.0);
        pan.setValue(player.getTakePan(t) * 100.0, juce::dontSendNotification);
        pan.setDoubleClickReturnValue(true, 0.0);
        pan.setWantsKeyboardFocus(false);
        pan.setTooltip(t == 0 ? "PAN of your guitar: set it BEFORE REC - the take is recorded where you hear it (left = left channel). "
                                "Stereo layering: record left, BOUNCE, record the next take right. Double-click: centre"
                              : "PAN of INPUT 2: set it BEFORE REC - it is recorded where you hear it. Double-click: centre");
        pan.onValueChange = [this, t] {
            player.setTakePan((float) pans[(size_t) t].getValue() / 100.0f, t);
            repaint(0, 0, kLabelW, getHeight());
        };
        addAndMakeVisible(pan);

        auto& arm = arms[(size_t) t];
        arm.setTooltip(t == 0 ? "ARM the GUITAR track: REC records it (on from the start). Switch it off to record only INPUT 2 to your guitar take. "
                                "While recording: switch it off / on to stop / start recording this track alone"
                              : "ARM INPUT 2 (a mic, a keyboard... on another input of your interface): REC records it - together with "
                                "the guitar, or alone (GUITAR's ARM off). An armed INPUT 2 is heard. While recording: switch it off / on to "
                                "stop / start recording this track alone");
        arm.onClick = [this, t] { if (onArm) onArm(t); };
        addAndMakeVisible(arm);

        auto& del = delTracks[(size_t) t];
        del.setTooltip(t == 0 ? "Delete the guitar track - asks first (Ctrl+Z brings it back)" : "Delete the INPUT 2 track - asks first (Ctrl+Z brings it back)");
        del.onClick = [this, t] { askDelete(1 + t); };
        addAndMakeVisible(del);
    }

    clickFiles.setClickingTogglesState(true);
    clickFiles.setWantsKeyboardFocus(false);
    clickFiles.setToggleState(player.isClickInFiles(), juce::dontSendNotification);
    clickFiles.setButtonText(player.isClickInFiles() ? "IN SAVED FILES" : "NOT IN FILES");
    clickFiles.setTooltip("CLICK track: is the metronome part of what you save? IN SAVED FILES = SAVE AS (audio) and saved videos "
                          "contain the click (while CLICK is on). NOT IN FILES = you hear it, it is never saved. BOUNCE never takes "
                          "the click (it stays its own track)");
    clickFiles.onClick = [this] {
        const bool on = clickFiles.getToggleState();
        clickFiles.setButtonText(on ? "IN SAVED FILES" : "NOT IN FILES");
        player.setClickInFiles(on);
        if (onClickInFiles) onClickInFiles(on);
        repaint();
    };
    addAndMakeVisible(clickFiles);
    drumsEdit.setWantsKeyboardFocus(false);
    drumsEdit.setTooltip("DRUMS: build a drum rhythm - patterns on a step grid, played with the song (tempo and beats from the metronome row "
                         "and the song's tempo changes)");
    tempoButton.setWantsKeyboardFocus(false);
    tempoButton.setTooltip("TEMPO / METER CHANGES within the song: a change at a bar, IMPORT MIDI (takes the tempo and time signatures of a "
                           "MIDI click track or a song from your DAW), remove them. Bar 1 = the metronome row. Also: click the CLICK lane at a bar");
    tempoButton.onClick = [this] { tempoMenu(-1); };
    addAndMakeVisible(tempoButton);
    drumsEdit.onClick = [this] { if (onEditDrums) onEditDrums(-1); };
    addAndMakeVisible(drumsEdit);

    delDrums.setTooltip("Delete the drum track - all patterns and the song - asks first (Ctrl+Z brings it back; tempo changes stay)");
    delDrums.onClick = [this] { askDelete(kConfirmDrums); };
    addAndMakeVisible(delDrums);
    delBacking.setTooltip("Delete the backing track - asks first (Ctrl+Z brings it back)");
    delBacking.onClick = [this] { askDelete(0); };
    addAndMakeVisible(delBacking);
    confirmYes.getProperties().set("redWhenOn", true);
    confirmYes.setToggleState(true, juce::dontSendNotification); // red: this deletes
    confirmYes.onClick = [this] {
        const int which = confirming;
        askDelete(-1);
        if (which == kConfirmDrums) { if (onDeleteDrums) onDeleteDrums(); return; }
        if (which == 0 && onDeleteBacking) onDeleteBacking();
        if (which >= 1 && onDeleteTrack) onDeleteTrack(which - 1);
    };
    confirmNo.onClick = [this] { askDelete(-1); };
    addChildComponent(confirmYes);
    addChildComponent(confirmNo);
}

void DeleteBox::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    const auto r = getLocalBounds().toFloat().reduced(1.5f);
    const auto c = !isEnabled() ? textFaint.withAlpha(0.4f) : (highlighted || down) ? accent : textDim;
    g.setColour(c);
    g.drawRoundedRectangle(r, 2.0f, 1.2f);
    const auto x = r.reduced(r.getWidth() * 0.28f);
    g.drawLine(x.getX(), x.getY(), x.getRight(), x.getBottom(), 1.4f);
    g.drawLine(x.getRight(), x.getY(), x.getX(), x.getBottom(), 1.4f);
}

void ArmButton::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    const float d = (float) juce::jmin(getWidth(), getHeight()) - 3.0f;
    const auto r = getLocalBounds().toFloat().withSizeKeepingCentre(d, d);
    const bool on = getToggleState();
    const float a = isEnabled() ? 1.0f : 0.45f;
    if (on)
    {
        g.setColour(accent.brighter(highlighted || down ? 0.2f : 0.0f).withAlpha(a)); // armed: red, like REC
        g.fillEllipse(r);
    }
    else
    {
        g.setColour((highlighted || down ? ampsurd::ui::text : textDim).withAlpha(a));
        g.drawEllipse(r.reduced(0.6f), 1.3f);
    }
}

// ---- TEMPO / METER CHANGES (owner 2026-12-15) ----
namespace
{
// the meters a change can have: beats (clicks a bar), compound, the click's note value
struct MeterChoice { const char* name; int beats; bool compound; int unit; };
constexpr MeterChoice kMeters[] = { { "2/4", 2, false, 4 }, { "3/4", 3, false, 4 }, { "4/4", 4, false, 4 }, { "5/4", 5, false, 4 },
                                    { "6/4", 6, false, 4 }, { "7/4", 7, false, 4 }, { "3/8", 3, false, 8 }, { "5/8", 5, false, 8 },
                                    { "6/8", 6, true, 8 },  { "7/8", 7, false, 8 }, { "9/8", 9, false, 8 }, { "12/8", 12, false, 8 },
                                    { "EVEN", 1, false, 4 } };
juce::String changeText(const ampsurd::drums::TempoChange& c)
{
    return "BAR " + juce::String(c.bar + 1) + ":  " + juce::String(c.bpm, juce::exactlyEqual(c.bpm, std::round(c.bpm)) ? 0 : 1) + " BPM  "
           + ampsurd::drums::meterText(c.beats, c.compound, c.unit);
}
} // namespace

void Timeline::tempoMenu(int bar)
{
    using S = PlayerRecorder::State;
    const bool recording = player.getState() == S::recording || player.getState() == S::pausedRec;
    const auto changes = player.getTempoChanges();
    juce::PopupMenu m;
    m.addSectionHeader("TEMPO / METER CHANGES");
    const auto it = std::find_if(changes.begin(), changes.end(), [bar](const auto& c) { return c.bar == bar; });
    if (bar > 0)
    {
        m.addItem(1, it != changes.end() ? "Change the tempo / meter at bar " + juce::String(bar + 1) + "..."
                                         : "New tempo / meter from bar " + juce::String(bar + 1) + "...", !recording);
        if (it != changes.end()) m.addItem(2, "Remove the change at bar " + juce::String(bar + 1), !recording);
    }
    else if (bar == 0)
        m.addItem(-1, "Bar 1: the tempo and meter of the metronome row (below)", false);
    else
        m.addItem(1, "New tempo / meter from bar...", !recording);
    m.addSeparator();
    if (changes.empty()) m.addItem(-1, "(no changes - the whole song at the metronome row's tempo)", false);
    for (size_t i = 0; i < changes.size() && i < 40; ++i)
        m.addItem(100 + (int) i, changeText(changes[i]) + (changes[i].bar == 0 ? "  (instead of the metronome row)" : ""), !recording);
    m.addSeparator();
    m.addItem(3, "IMPORT MIDI... (tempo and time signatures of a MIDI file)", !recording && onImportMidi != nullptr);
    m.addItem(4, "Remove all tempo / meter changes", !recording && !changes.empty());
    const auto target = bar >= 0 ? juce::Rectangle<int>(juce::jlimit(kLabelW, getWidth() - 1, (int) timeToX(player.tempoMap().barStart(bar) / player.tempoMap().segment(0).grid.sampleRate)),
                                                        clickLane().getY(), 1, clickLane().getHeight())
                                 : tempoButton.getBounds();
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(localAreaToGlobal(target)),
                    [this, bar, changes, sp = juce::Component::SafePointer<Timeline>(this)](int r) {
                        if (sp == nullptr || r == 0) return;
                        if (r == 1) askTempoChange(bar);
                        else if (r == 2)
                        {
                            auto v = changes;
                            v.erase(std::remove_if(v.begin(), v.end(), [bar](const auto& c) { return c.bar == bar; }), v.end());
                            player.setTempoChanges(v, true);
                        }
                        else if (r == 3) { if (onImportMidi) onImportMidi(); }
                        else if (r == 4) player.setTempoChanges({}, true);
                        else if (r >= 100 && r - 100 < (int) changes.size()) tempoMenu(changes[(size_t) (r - 100)].bar);
                        repaint();
                    });
}

void Timeline::askTempoChange(int bar)
{
    const auto changes = player.getTempoChanges();
    const auto map = player.tempoMap();
    // start from what plays at that bar now
    ampsurd::drums::TempoChange now;
    {
        const auto& sg = map.segment(map.segmentAtBar(std::max(0, bar)));
        now.bar = std::max(1, bar);
        now.bpm = sg.grid.bpm;
        now.beats = sg.grid.beats;
        now.compound = sg.grid.compound;
        now.unit = sg.grid.compound || sg.grid.beats == 7 ? 8 : 4;
        for (const auto& c : changes)
            if (c.bar == sg.bar) now.unit = c.unit;
    }
    tempoDialog = std::make_unique<juce::AlertWindow>("TEMPO / METER", bar > 0 ? "From bar " + juce::String(bar + 1) + " on (until the next change):"
                                                                              : "From which bar on (until the next change)?",
                                                      juce::MessageBoxIconType::NoIcon, this);
    if (bar <= 0) tempoDialog->addTextEditor("bar", juce::String(std::max(2, (int) std::floor(map.barAt(player.getPositionSeconds() * map.segment(0).grid.sampleRate)) + 1)), "BAR");
    tempoDialog->addTextEditor("bpm", juce::String(now.bpm, juce::exactlyEqual(now.bpm, std::round(now.bpm)) ? 0 : 1), "BPM (clicks a minute; X/8 = eighths)");
    juce::StringArray names;
    int sel = 2;
    for (int i = 0; i < (int) std::size(kMeters); ++i)
    {
        names.add(kMeters[i].name);
        if (kMeters[i].beats == now.beats && kMeters[i].compound == now.compound && (kMeters[i].unit == now.unit || now.beats == 1)) sel = i;
    }
    tempoDialog->addComboBox("meter", names, "METER");
    if (auto* cb = tempoDialog->getComboBoxComponent("meter")) cb->setSelectedItemIndex(sel, juce::dontSendNotification);
    tempoDialog->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey));
    tempoDialog->addButton("CANCEL", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    tempoDialog->enterModalState(true, juce::ModalCallbackFunction::create([this, bar, sp = juce::Component::SafePointer<Timeline>(this)](int r) {
        if (sp == nullptr || tempoDialog == nullptr) return;
        if (r == 1)
        {
            int at = bar;
            if (bar <= 0) at = tempoDialog->getTextEditorContents("bar").getIntValue() - 1;
            const double bpm = tempoDialog->getTextEditorContents("bpm").retainCharacters("0123456789.").getDoubleValue();
            const int m = tempoDialog->getComboBoxComponent("meter") != nullptr ? tempoDialog->getComboBoxComponent("meter")->getSelectedItemIndex() : 2;
            if (at >= 1 && bpm >= 20.0 && bpm <= 400.0 && juce::isPositiveAndBelow(m, (int) std::size(kMeters)))
            {
                auto v = player.getTempoChanges();
                v.push_back({ at, bpm, kMeters[m].beats, kMeters[m].compound, kMeters[m].unit });
                player.setTempoChanges(v, true);
            }
            else if (onTempoMessage)
                onTempoMessage(at < 1 ? "Bar 1 is the metronome row's tempo - a change starts at bar 2 or later."
                                      : "The tempo must be 20 - 400 BPM.");
        }
        tempoDialog.reset();
        repaint();
    }), false);
}

juce::Rectangle<int> Timeline::confirmLane() const
{
    // the thin DRUMS lane: the question covers it and the top of BACKING (room for the buttons)
    if (confirming == kConfirmDrums) return drumsLane().withHeight(28);
    return confirming == 0 ? backingLane() : trackLane(confirming - 1);
}

void Timeline::askDelete(int which)
{
    confirming = which;
    confirmYes.setVisible(which >= 0);
    confirmNo.setVisible(which >= 0);
    resized();
    repaint();
}

void Timeline::refreshDeleteBoxes(bool recording)
{
    const bool b = !recording && player.hasBacking();
    delBacking.setEnabled(b);
    const auto& dd = player.getDrums();
    const bool drumsThere = !recording && (!dd.bars.empty() || std::any_of(dd.patterns.begin(), dd.patterns.end(), [](const auto& p) { return !p.isEmpty(); }));
    delDrums.setEnabled(drumsThere);
    bool ok[kTracks] {};
    for (int t = 0; t < kTracks; ++t)
    {
        ok[t] = !recording && player.hasMaterial(t);
        delTracks[(size_t) t].setEnabled(ok[t]);
        {
            // REAMP / PRINT: the guitar, and player 2 with TWO PLAYERS (INPUT 2 alone is recorded dry anyway)
            const bool show = player.canHaveDi(t) && player.hasMaterial(t);
            const bool di = player.hasDi(t), stopped = player.getState() == PlayerRecorder::State::stopped;
            auto& rb = reampButtons[(size_t) t];
            auto& pb = printButtons[(size_t) t];
            rb.setVisible(show);
            pb.setVisible(show);
            rb.setEnabled(di && !player.isPrinting());
            pb.setEnabled(di && stopped && !player.isPrinting());
            rb.setToggleState(player.isReamp(t) && di, juce::dontSendNotification);
            pb.setToggleState(player.getPrintTrack() == t, juce::dontSendNotification);
            if (!di)
            {
                const juce::String why = "This take has no DI: it was recorded before AMPSURD 0.9.50 (record it again to use REAMP / PRINT)";
                if (rb.getTooltip() != why) { rb.setTooltip(why); pb.setTooltip(why); }
            }
            else if (rb.getTooltip().startsWith("This take has no DI"))
            {
                rb.setTooltip("REAMP: playback sends this track's DI (the dry guitar recorded with it) into AMPSURD instead of your live guitar - "
                              "change the sound and hear the take with it. The take itself is silent meanwhile. Lit = on");
                pb.setTooltip("PRINT: plays the whole track's DI through the current sound once and makes that the take (the old one stays "
                              "under it: Ctrl+Z / Cmd+Z). STOP cancels");
            }
        }
        auto& arm = arms[(size_t) t];
        arm.setEnabled(true); // also while recording: that track alone punches in / out
        if (arm.getToggleState() != player.isArmed(t)) { arm.setToggleState(player.isArmed(t), juce::dontSendNotification); repaint(); }
        // the PAN can change elsewhere (tests, a future preset): follow it unless it is being dragged
        auto& pan = pans[(size_t) t];
        if (!pan.isMouseButtonDown() && std::abs(pan.getValue() - player.getTakePan(t) * 100.0) > 0.5)
            pan.setValue(player.getTakePan(t) * 100.0, juce::dontSendNotification);
    }
    if (!backPan.isMouseButtonDown() && std::abs(backPan.getValue() - player.getBackingPan() * 100.0) > 0.5)
        backPan.setValue(player.getBackingPan() * 100.0, juce::dontSendNotification);
    if (clickFiles.getToggleState() != player.isClickInFiles())
    {
        clickFiles.setToggleState(player.isClickInFiles(), juce::dontSendNotification);
        clickFiles.setButtonText(player.isClickInFiles() ? "IN SAVED FILES" : "NOT IN FILES");
    }
    {
        const auto& d = player.getDrums();
        juce::String now;
        for (auto x : d.bars) now << x << ",";
        now << d.lastSoundingBar();
        for (const auto& c : d.tempo) now << ";" << c.bar << ":" << c.bpm << ":" << c.beats; // the bars move with the tempo
        if (now != drumsShown) { drumsShown = now; repaint(); }
    }
    // the CLICK lane follows the metronome (on / off, tempo, beats per bar)
    juce::String clickNow;
    clickNow << (player.isMetronomeOn() ? 1 : 0) << ":" << player.getClickBpm() << ":" << player.getClickBeats();
    for (const auto& c : player.getTempoChanges()) clickNow << ";" << c.bar << ":" << c.bpm << ":" << c.beats << ":" << c.unit;
    if (clickNow != clickShown) { clickShown = clickNow; repaint(); }
    if ((confirming == 0 && !b) || (confirming == kConfirmDrums && !drumsThere)
        || (confirming >= 1 && confirming <= kTracks && !ok[confirming - 1])) askDelete(-1);
}

void Timeline::resized()
{
    scroll.setBounds(getLocalBounds().withTrimmedLeft(kLabelW).removeFromBottom(kScrollH));
    const auto bl = backingLane();
    const int bs = juce::jlimit(10, 14, juce::jmin(bl.getHeight(), trackLane(0).getHeight()) - 2);
    // right next to each track, centred on it (owner 2026-10-23); knobs in the strips (owner 2026-11-12)
    delBacking.setBounds(stripCell(0, 6).withSizeKeepingCentre(bs, bs));
    backPan.setBounds(stripCell(0, 2));
    {
        const auto cl = clickLane();
        clickFiles.setBounds(juce::Rectangle<int>(94, cl.getY(), 112, cl.getHeight()));
        tempoButton.setBounds(juce::Rectangle<int>(210, cl.getY(), 56, cl.getHeight()));
        const auto dl = drumsLane();
        drumsEdit.setBounds(juce::Rectangle<int>(94, dl.getY(), 112, dl.getHeight()));
        const int ds = juce::jmin(bs, dl.getHeight());
        delDrums.setBounds(juce::Rectangle<int>(stripCell(0, 6).getCentreX() - ds / 2, dl.getCentreY() - ds / 2, ds, ds));
    }
    for (int t = 0; t < kTracks; ++t)
    {
        arms[(size_t) t].setBounds(stripCell(1 + t, 5).withSizeKeepingCentre(16, 16));
        {
            auto c = stripCell(1 + t, 7);
            const int h = juce::jmin(18, c.getHeight() / 2);
            c = c.withSizeKeepingCentre(c.getWidth(), 2 * h);
            reampButtons[(size_t) t].setBounds(c.removeFromTop(h).reduced(0, 1));
            printButtons[(size_t) t].setBounds(c.reduced(0, 1));
        }
        pans[(size_t) t].setBounds(stripCell(1 + t, 2));
        delTracks[(size_t) t].setBounds(stripCell(1 + t, 6).withSizeKeepingCentre(bs, bs));
    }
    if (confirming >= 0)
    {
        const auto lane = confirmLane();
        auto r = lane.withTrimmedLeft(kLabelW - 12).withSizeKeepingCentre(lane.getWidth() - (kLabelW - 12), juce::jmin(26, lane.getHeight() - 2));
        confirmYes.setBounds(r.removeFromLeft(80));
        r.removeFromLeft(8);
        confirmNo.setBounds(r.removeFromLeft(80));
    }
    updateScrollBar();
}

void Timeline::scrollBarMoved(juce::ScrollBar*, double newRangeStart)
{
    if (std::abs(newRangeStart - viewStart) < 1e-9) return;
    viewStart = newRangeStart;
    clampView();
    repaint();
}

void Timeline::updateScrollBar()
{
    const double len = std::max(10.0, player.getLengthSeconds() + 5.0);
    const double span = secondsPerPixel * laneArea().getWidth();
    scroll.setRangeLimits(0.0, std::max(len, viewStart + span), juce::dontSendNotification);
    scroll.setCurrentRange(viewStart, span, juce::dontSendNotification);
}

// CLICK and DRUMS (thin), then BACKING, GUITAR (PLAYER 1), INPUT 2 (PLAYER 2): three lanes of the same height (each has its
// strip of knobs); the VIDEO lane (thinner) under them when the take has a video
juce::Rectangle<int> Timeline::clickLane() const
{
    return laneArea().withTrimmedTop(18).removeFromTop(kClickLaneH);
}

juce::Rectangle<int> Timeline::drumsLane() const
{
    return laneArea().withTrimmedTop(18 + kClickLaneH + 2).removeFromTop(kDrumsLaneH);
}

juce::Rectangle<int> Timeline::audioLanesArea() const
{
    return laneArea().withTrimmedTop(18 + kClickLaneH + 2 + kDrumsLaneH + 3).withTrimmedBottom(videoLaneShown ? kVideoLaneH + 4 : 0);
}

juce::Rectangle<int> Timeline::backingLane() const
{
    auto r = audioLanesArea();
    return r.removeFromTop((r.getHeight() - 4) / 3);
}

juce::Rectangle<int> Timeline::trackLane(int track) const
{
    auto r = audioLanesArea();
    const int h = (r.getHeight() - 4) / 3;
    r.removeFromTop(h + 2);
    if (track == 0) return r.removeFromTop(h);
    r.removeFromTop(h + 2);
    return r;
}

juce::Rectangle<int> Timeline::stripCell(int lane, int column) const
{
    const auto l = laneRect(lane);
    static constexpr int xs[] = { 4, 94, 124, 156, 164, 278, 0 };
    static constexpr int ws[] = { 88, 28, 28, 6, 50, 18, 0 };
    if (column == 7) return { 220, l.getY() + 1, 54, l.getHeight() - 2 }; // REAMP over PRINT
    const int c = juce::jlimit(0, 6, column);
    if (c == 6)
    {
        const int bs = juce::jlimit(10, 14, l.getHeight() - 2);
        return { kLabelW - bs - 4, l.getY(), bs, l.getHeight() };
    }
    const int h = juce::jmin(l.getHeight(), c == 1 || c == 2 ? 28 : l.getHeight());
    return { xs[c], l.getCentreY() - h / 2, ws[c], c == 4 ? juce::jmin(22, l.getHeight()) : h };
}

juce::Rectangle<int> Timeline::nameArea(int track) const
{
    return stripCell(1 + track, 0);
}

void Timeline::clampView()
{
    const double len = std::max(10.0, player.getLengthSeconds() + 5.0);
    const double w = laneArea().getWidth();
    secondsPerPixel = juce::jlimit(0.0002, std::max(0.0002, len * 1.05 / std::max(1.0, w)), secondsPerPixel); // ~10 ms .. whole song
    viewStart = juce::jlimit(0.0, std::max(0.0, len - secondsPerPixel * w), viewStart);
}

void Timeline::fit()
{
    const double len = std::max(10.0, player.getLengthSeconds());
    viewStart = 0.0;
    secondsPerPixel = len * 1.03 / std::max(1, laneArea().getWidth());
    fitted = true;
    repaint();
}

void Timeline::zoom(double factor, double around)
{
    const double ax = (around - viewStart) / secondsPerPixel;
    secondsPerPixel *= factor;
    viewStart = around - ax * secondsPerPixel;
    clampView();
    repaint();
}

void Timeline::followPlayhead()
{
    if (!fitted && laneArea().getWidth() > 0) fit();
    using S = PlayerRecorder::State;
    const auto st = player.getState();
    const double pos = player.getPositionSeconds();
    const double span = secondsPerPixel * laneArea().getWidth();
    if ((st == S::playing || st == S::recording) && drag.clip < 0 && (pos > viewStart + span * 0.95 || pos < viewStart))
        viewStart = std::max(0.0, pos - span * 0.05); // page along with the playhead
}

Timeline::EdgeHit Timeline::hitEdge(juce::Point<int> p) const
{
    for (int t = 0; t < kTracks; ++t)
    {
        if (!trackLane(t).expanded(0, 1).contains(p)) continue;
        const auto& clips = player.getClips(t);
        const double sr = player.getSampleRate();
        for (int i = (int) clips.size() - 1; i >= 0; --i) // the latest clip is on top
        {
            if (std::abs(timeToX((double) clips[(size_t) i].in / sr) - (float) p.x) <= 5.0f) return { t, i, true };
            if (std::abs(timeToX((double) clips[(size_t) i].out / sr) - (float) p.x) <= 5.0f) return { t, i, false };
        }
    }
    return {};
}

void Timeline::mouseMove(const juce::MouseEvent& e)
{
    const auto ch = hitCut(e.getPosition());
    if (ch.index != cutHover.index || ch.start != cutHover.start) { cutHover = ch; repaint(); }
    if (ch.index >= 0) { setMouseCursor(juce::MouseCursor::LeftRightResizeCursor); return; }
    const auto h = hitEdge(e.getPosition());
    const bool overName = nameArea(0).contains(e.getPosition()) || nameArea(1).contains(e.getPosition());
    if (h.clip != hover.clip || h.start != hover.start || h.track != hover.track)
    {
        hover = h;
        repaint();
    }
    setMouseCursor(h.clip >= 0 ? juce::MouseCursor::LeftRightResizeCursor
                               : overName ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
}

void Timeline::mouseExit(const juce::MouseEvent&)
{
    if (hover.clip >= 0 || cutHover.index >= 0) { hover = {}; cutHover = {}; repaint(); }
}

void Timeline::mouseDown(const juce::MouseEvent& e)
{
    using S = PlayerRecorder::State;
    const bool recording = player.getState() == S::recording || player.getState() == S::pausedRec;
    for (int t = 0; t < kTracks; ++t)
        if (nameArea(t).contains(e.getPosition()))
        {
            if (!recording && onInputSource) onInputSource(t); // which interface input the track records
            return;
        }
    // the DRUMS lane: the drum editor, at the pattern of the bar clicked
    if (drumsLane().contains(e.getPosition()))
    {
        const auto map = player.tempoMap();
        const int bar = (int) std::floor(map.barAt(xToTime((float) e.x) * map.segment(0).grid.sampleRate));
        if (onEditDrums) onEditDrums(std::max(0, bar));
        return;
    }
    // the CLICK lane: tempo / meter changes at the bar clicked
    if (clickLane().contains(e.getPosition()) && e.x >= kLabelW)
    {
        const auto map = player.tempoMap();
        tempoMenu(std::max(0, (int) std::floor(map.barAt(xToTime((float) e.x) * map.segment(0).grid.sampleRate))));
        return;
    }
    // the VIDEO lane: cuts
    if (videoLaneShown && videoLane().contains(e.getPosition()))
    {
        if (recording) return;
        const double v = player.videoTimeOfSong(xToTime((float) e.x));
        if (e.mods.isPopupMenu())
        {
            const int i = ampsurd::video::cutAt(player.getVideoCuts(), v);
            const int u = hitUse(e.getPosition());
            if (i >= 0) cutMenu(i);
            else if (u >= 0) useMenu(u);
            else laneMenu();
            return;
        }
        const auto ch = hitCut(e.getPosition());
        if (ch.index >= 0)
        {
            cutDrag = ch;
            const auto& c = player.getVideoCuts()[(size_t) ch.index];
            cutDragTime = ch.start ? c.from : c.to;
            return;
        }
        selecting = true;
        selFrom = selTo = std::max(0.0, xToTime((float) e.x));
        repaint();
        return;
    }
    // the ruler: drag = the part REPEAT plays; right-click = its menu; a plain click still goes there (mouseUp)
    if (rulerArea().contains(e.getPosition()))
    {
        if (e.mods.isPopupMenu())
        {
            juce::PopupMenu m;
            m.addItem(1, "REPEAT the chosen part", player.hasLoop(), player.isRepeat());
            m.addItem(2, "Clear the chosen part", player.hasLoop());
            if (player.hasLoop())
                m.addItem(3, "Start at the part (" + juce::String(player.getLoopFromSeconds(), 2) + " s)", !recording);
            m.showMenuAsync(juce::PopupMenu::Options(), [sp = juce::Component::SafePointer<Timeline>(this)](int r) {
                if (sp == nullptr) return;
                if (r == 1) sp->player.setRepeat(!sp->player.isRepeat());
                if (r == 2) { sp->player.clearLoop(); sp->player.setRepeat(false); }
                if (r == 3) sp->player.setPositionSeconds(sp->player.getLoopFromSeconds());
                if (sp->onLoopChanged) sp->onLoopChanged();
                sp->repaint();
            });
            return;
        }
        loopDragging = true;
        loopDragFrom = loopDragTo = std::max(0.0, xToTime((float) e.x));
        return;
    }
    if (!e.mods.isPopupMenu() && !recording)
        for (int tr = 0; tr < kTracks; ++tr)
        {
            const auto& clips = player.getClips(tr);
            for (int i = (int) clips.size() - 1; i >= 1; --i)
                if (clipRemoveBox(tr, i).contains(e.getPosition()))
                {
                    player.removeClip(i, tr); // UNDO brings it back
                    repaint();
                    return;
                }
        }
    const auto h = hitEdge(e.getPosition());
    if (e.mods.isPopupMenu())
    {
        // right-click on a recording: remove it
        const double t = xToTime((float) e.x) * player.getSampleRate();
        for (int tr = 0; tr < kTracks && !recording; ++tr)
        {
            if (!trackLane(tr).contains(e.getPosition())) continue;
            const auto& clips = player.getClips(tr);
            for (int i = (int) clips.size() - 1; i >= 0; --i)
                if (t >= (double) clips[(size_t) i].in && t < (double) clips[(size_t) i].out)
                {
                    juce::PopupMenu m;
                    m.addItem(1, i == 0 && clips.size() == 1 ? "Remove the take" : "Remove this recording (" + juce::String(i + 1) + ")");
                    m.showMenuAsync(juce::PopupMenu::Options(), [this, i, tr](int r) { if (r == 1) player.removeClip(i, tr); });
                    return;
                }
        }
        return;
    }
    if (h.clip >= 0 && !recording)
    {
        drag = h;
        const auto& c = player.getClips(h.track)[(size_t) h.clip];
        dragTime = (double) (h.start ? c.in : c.out) / player.getSampleRate();
        return;
    }
    if (!recording && laneArea().contains(e.getPosition()))
        player.setPositionSeconds(std::max(0.0, xToTime((float) e.x)));
}

void Timeline::mouseDrag(const juce::MouseEvent& e)
{
    if (cutDrag.index >= 0)
    {
        const auto& cuts = player.getVideoCuts();
        if (cutDrag.index >= (int) cuts.size()) { cutDrag = {}; return; }
        const auto& c = cuts[(size_t) cutDrag.index];
        const double v = player.videoTimeOfSong(xToTime((float) e.x));
        cutDragTime = cutDrag.start ? juce::jlimit(0.0, c.to - ampsurd::video::kMinCutSeconds, v)
                                    : std::max(c.from + ampsurd::video::kMinCutSeconds, v);
        repaint();
        return;
    }
    if (selecting)
    {
        selTo = std::max(0.0, xToTime((float) e.x));
        repaint();
        return;
    }
    if (loopDragging)
    {
        loopDragTo = std::max(0.0, xToTime((float) e.x));
        repaint();
        return;
    }
    if (drag.clip < 0) return;
    const auto& clips = player.getClips(drag.track);
    if (drag.clip >= (int) clips.size()) { drag = {}; return; }
    const auto& c = clips[(size_t) drag.clip];
    const double sr = player.getSampleRate(), minLen = 0.05;
    double t = xToTime((float) e.x);
    if (drag.start) t = juce::jlimit((double) c.fileStart / sr, (double) c.out / sr - minLen, t);
    else t = juce::jlimit((double) c.in / sr + minLen, (double) c.fileEnd() / sr, t);
    dragTime = t;
    repaint();
}

void Timeline::mouseUp(const juce::MouseEvent& e)
{
    if (loopDragging)
    {
        loopDragging = false;
        using S = PlayerRecorder::State;
        const bool recording = player.getState() == S::recording || player.getState() == S::pausedRec;
        if (std::abs(timeToX(loopDragTo) - timeToX(loopDragFrom)) < 4.0f)
        {
            if (!recording) player.setPositionSeconds(loopDragFrom); // a click: go there, as before
        }
        else
        {
            player.setLoop(loopDragFrom, loopDragTo);
            player.setRepeat(true); // choosing a part = REPEAT on (the button switches it off)
        }
        if (onLoopChanged) onLoopChanged();
        repaint();
        return;
    }
    if (cutDrag.index >= 0)
    {
        auto cuts = player.getVideoCuts();
        if (cutDrag.index < (int) cuts.size())
        {
            (cutDrag.start ? cuts[(size_t) cutDrag.index].from : cuts[(size_t) cutDrag.index].to) = cutDragTime;
            applyCuts(cuts, "Cut moved");
        }
        cutDrag = {};
        repaint();
        return;
    }
    if (selecting)
    {
        selecting = false;
        const double a = std::min(selFrom, selTo), b = std::max(selFrom, selTo);
        if (std::abs(e.getDistanceFromDragStartX()) < 4 || b - a < ampsurd::video::kMinCutSeconds)
            player.setPositionSeconds(selFrom); // a click: go there
        else
            videoRangeMenu(a, b);
        repaint();
        return;
    }
    if (drag.clip < 0) return;
    const auto& clips = player.getClips(drag.track);
    if (drag.clip < (int) clips.size())
    {
        const auto& c = clips[(size_t) drag.clip];
        const auto pos = (juce::int64) std::llround(dragTime * player.getSampleRate());
        player.setClipEdges(drag.clip, drag.start ? pos : c.in, drag.start ? c.out : pos, drag.track);
    }
    drag = {};
    repaint();
}

juce::Rectangle<int> Timeline::clipRemoveBox(int track, int clip) const
{
    const auto& clips = player.getClips(track);
    if (clip < 1 || clip >= (int) clips.size()) return {};
    const double sr = player.getSampleRate();
    const auto lanes = laneArea();
    const auto glane = trackLane(track);
    const auto& c = clips[(size_t) clip];
    const float x0 = std::max(timeToX((double) c.in / sr), (float) lanes.getX()), x1 = std::min(timeToX((double) c.out / sr), (float) lanes.getRight());
    if (x1 - x0 < 44.0f) return {};
    return { (int) x1 - 19, glane.getY() + 6, 13, 13 };
}

// ---- the VIDEO lane ----
void Timeline::updateVideoLane()
{
    const bool want = player.takeHasVideo();
    if (want == videoLaneShown) return;
    videoLaneShown = want;
    selecting = false;
    cutDrag = cutHover = {};
    resized();
    if (auto* p = getParentComponent()) p->resized(); // the strips' knobs / buttons the panel places (VOL, LOAD, LISTEN)
    repaint();
}

Timeline::CutHit Timeline::hitCut(juce::Point<int> p) const
{
    if (!videoLaneShown || !videoLane().expanded(0, 1).contains(p)) return {};
    const auto& cuts = player.getVideoCuts();
    for (int i = (int) cuts.size() - 1; i >= 0; --i)
    {
        if (std::abs(timeToX(player.songTimeOfVideo(cuts[(size_t) i].from)) - (float) p.x) <= 5.0f) return { i, true };
        if (std::abs(timeToX(player.songTimeOfVideo(cuts[(size_t) i].to)) - (float) p.x) <= 5.0f) return { i, false };
    }
    return {};
}

void Timeline::applyCuts(std::vector<ampsurd::video::Cut> cuts, const juce::String& what)
{
    player.setVideoCuts(std::move(cuts));
    if (onVideoEdited) onVideoEdited(what);
    repaint();
}

void Timeline::videoRangeMenu(double fromSong, double toSong)
{
    const double a = std::max(0.0, player.videoTimeOfSong(fromSong)), b = player.videoTimeOfSong(toSong);
    if (b - a < ampsurd::video::kMinCutSeconds) return;
    const auto len = juce::String(b - a, b - a < 10.0 ? 2 : 1) + " s";
    juce::PopupMenu m;
    m.addSectionHeader("VIDEO: " + clock(fromSong) + " - " + clock(toSong) + " (" + len + ")");
    m.addItem(1, "Cut picture + sound (the video gets shorter)");
    m.addItem(2, "Cut picture only (black there, the sound goes on)");
    m.addSeparator();
    m.addItem(3, "RE-FILM this part: picture only (it plays, the camera films it again)");
    m.addItem(4, "RE-FILM this part: picture + sound (the armed tracks are punched in too)");
    const auto& angles = player.getVideoAngles();
    if (!angles.empty())
    {
        juce::PopupMenu sub;
        for (int i = 0; i < (int) angles.size(); ++i) sub.addItem(100 + i, "Show " + angles[(size_t) i].name + " here");
        sub.addItem(99, "Show the take's own camera here");
        m.addSubMenu("Show another picture here", sub);
    }
    m.addItem(5, "Add a video (phone, other camera) and show it here - lined up by its sound...");
    m.showMenuAsync(juce::PopupMenu::Options().withMousePosition(), [sp = juce::Component::SafePointer<Timeline>(this), a, b, len](int r) {
        if (sp == nullptr || r <= 0) return;
        if (r == 3 || r == 4) { if (sp->onRefilm) sp->onRefilm(a, b, r == 4); return; }
        if (r == 5) { if (sp->onAddVideo) sp->onAddVideo(a, b); return; }
        if (r == 99 || r >= 100)
        {
            const int ai = r == 99 ? -1 : r - 100;
            const auto ang = sp->player.getVideoAngles();
            if (ai >= (int) ang.size()) return;
            auto uses = ampsurd::video::addUse(sp->player.getVideoUses(), { a, b, ai });
            sp->applyPictures(ang, uses, ai < 0 ? "The take's own camera shown for " + len : ang[(size_t) ai].name + " shown for " + len);
            return;
        }
        auto cuts = sp->player.getVideoCuts();
        cuts.push_back({ a, b, r == 1 });
        sp->applyCuts(cuts, (r == 1 ? "Cut " + len + " of picture + sound" : "Cut " + len + " of picture (black, the sound goes on)"));
    });
}

void Timeline::cutMenu(int index)
{
    const auto& cuts = player.getVideoCuts();
    if (index < 0 || index >= (int) cuts.size()) return;
    const auto c = cuts[(size_t) index];
    juce::PopupMenu m;
    m.addSectionHeader(juce::String(c.withSound ? "CUT (picture + sound): " : "CUT (picture only): ") + juce::String(c.length(), 2) + " s");
    m.addItem(1, "Remove this cut");
    m.addItem(2, c.withSound ? "Change to picture only (the sound stays)" : "Change to picture + sound");
    m.showMenuAsync(juce::PopupMenu::Options().withMousePosition(), [sp = juce::Component::SafePointer<Timeline>(this), c](int r) {
        if (sp == nullptr || r <= 0) return;
        auto list = sp->player.getVideoCuts();
        const auto it = std::find(list.begin(), list.end(), c);
        if (it == list.end()) return;
        if (r == 1) { list.erase(it); sp->applyCuts(list, "Cut removed"); }
        else { it->withSound = !it->withSound; sp->applyCuts(list, it->withSound ? "Cut: now picture + sound" : "Cut: now picture only"); }
    });
}

int Timeline::hitUse(juce::Point<int> p) const
{
    if (!videoLaneShown || !videoLane().contains(p)) return -1;
    const double v = player.videoTimeOfSong(xToTime((float) p.x));
    const auto& uses = player.getVideoUses();
    for (int i = 0; i < (int) uses.size(); ++i)
        if (v >= uses[(size_t) i].from && v < uses[(size_t) i].to) return i;
    return -1;
}

void Timeline::applyPictures(std::vector<ampsurd::video::Angle> angles, std::vector<ampsurd::video::Use> uses, const juce::String& what)
{
    player.setVideoPictures(std::move(angles), std::move(uses));
    if (onVideoEdited) onVideoEdited(what);
    repaint();
}

void Timeline::useMenu(int index)
{
    const auto& uses = player.getVideoUses();
    const auto& angles = player.getVideoAngles();
    if (index < 0 || index >= (int) uses.size() || !juce::isPositiveAndBelow(uses[(size_t) index].angle, (int) angles.size())) return;
    const auto u = uses[(size_t) index];
    const auto name = angles[(size_t) u.angle].name;
    juce::PopupMenu m;
    m.addSectionHeader(name + ": " + clock(player.songTimeOfVideo(u.from)) + " - " + clock(player.songTimeOfVideo(u.to)) + " ("
                       + juce::String(u.to - u.from, 1) + " s)");
    m.addItem(1, "Show the take's own camera here again");
    m.addItem(2, name + ": its picture earlier (1/30 s) - it is late");
    m.addItem(3, name + ": its picture later (1/30 s) - it is early");
    m.addItem(4, "Remove " + name + " completely (everywhere it is shown)");
    m.showMenuAsync(juce::PopupMenu::Options().withMousePosition(), [sp = juce::Component::SafePointer<Timeline>(this), u, name](int r) {
        if (sp == nullptr || r <= 0) return;
        auto angles = sp->player.getVideoAngles();
        auto uses = sp->player.getVideoUses();
        if (!juce::isPositiveAndBelow(u.angle, (int) angles.size())) return;
        if (r == 1) sp->applyPictures(angles, ampsurd::video::addUse(uses, { u.from, u.to, -1 }), "The take's own camera shown again");
        else if (r == 2 || r == 3)
        {
            angles[(size_t) u.angle].start += r == 2 ? -1.0 / 30.0 : 1.0 / 30.0;
            sp->applyPictures(angles, uses, name + " moved " + (r == 2 ? "earlier" : "later") + " by 1/30 s (Ctrl+Z takes it back)");
        }
        else if (r == 4)
        {
            ampsurd::video::removeAngle(angles, uses, u.angle);
            sp->applyPictures(angles, uses, name + " removed (Ctrl+Z brings it back; its file stays in Recordings / Takes)");
        }
    });
}

void Timeline::laneMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader("VIDEO");
    m.addItem(1, "Add a video (phone, other camera) - lined up by its sound...");
    const auto& angles = player.getVideoAngles();
    if (!angles.empty())
    {
        juce::PopupMenu sub;
        for (int i = 0; i < (int) angles.size(); ++i) sub.addItem(100 + i, angles[(size_t) i].name + " (" + angles[(size_t) i].file.getFileName() + ")");
        m.addSubMenu("Remove a picture", sub);
    }
    m.addItem(2, "How: drag across the lane to choose a part - cut it, RE-FILM it, or show another picture there", false);
    m.showMenuAsync(juce::PopupMenu::Options().withMousePosition(), [sp = juce::Component::SafePointer<Timeline>(this)](int r) {
        if (sp == nullptr || r <= 0) return;
        if (r == 1) { if (sp->onAddVideo) sp->onAddVideo(0.0, 0.0); return; }
        auto angles = sp->player.getVideoAngles();
        auto uses = sp->player.getVideoUses();
        const int ai = r - 100;
        if (!juce::isPositiveAndBelow(ai, (int) angles.size())) return;
        const auto name = angles[(size_t) ai].name;
        ampsurd::video::removeAngle(angles, uses, ai);
        sp->applyPictures(angles, uses, name + " removed (Ctrl+Z brings it back)");
    });
}

void Timeline::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (e.mods.isShiftDown() || std::abs(w.deltaX) > std::abs(w.deltaY))
    {
        const float d = std::abs(w.deltaX) > std::abs(w.deltaY) ? w.deltaX : w.deltaY;
        viewStart -= (double) d * 300.0 * secondsPerPixel;
        clampView();
        repaint();
        return;
    }
    zoom(w.deltaY > 0 ? 0.8 : 1.25, xToTime((float) e.x));
}

void Timeline::paint(juce::Graphics& g)
{
    clampView();
    updateScrollBar();
    const double sr = player.getSampleRate();
    const auto lanes = laneArea();
    const double v0 = viewStart, v1 = viewStart + secondsPerPixel * lanes.getWidth();
    using S = PlayerRecorder::State;
    const auto st = player.getState();
    const bool recording = st == S::recording || st == S::pausedRec;

    // the strips: column titles in the ruler row, then per lane its name (+ the input it records) and meter
    {
        g.setFont(Fonts::get().semibold(9.0f));
        g.setColour(textFaint);
        const auto row = rulerArea();
        auto title = [&](int col, const juce::String& t2) {
            const auto c = stripCell(0, col);
            g.drawText(t2, juce::Rectangle<int>(c.getCentreX() - 20, row.getY(), 40, row.getHeight()), juce::Justification::centred, false);
        };
        title(1, "VOL");
        title(2, "PAN");
        title(5, "ARM");
        title(7, "DI");
        for (int lane = 0; lane < 1 + kTracks; ++lane)
        {
            const auto na = stripCell(lane, 0);
            const bool armed = lane > 0 && player.isArmed(lane - 1);
            const juce::String name = lane == 0 ? juce::String("BACKING") : PlayerRecorder::trackName(lane - 1, player.isTwoPlayers());
            const juce::String src = lane == 0 ? juce::String() : (inputSourceName ? inputSourceName(lane - 1) : juce::String());
            const bool two = na.getHeight() >= 24;
            g.setFont(Fonts::get().semibold(10.5f));
            g.setColour(lane == 0 || armed ? text : textDim);
            g.drawText(name, two && lane > 0 ? na.withHeight(na.getHeight() / 2 + 2) : na, two && lane > 0 ? juce::Justification::bottomLeft : juce::Justification::centredLeft, true);
            if (lane > 0 && two)
            {
                // the input (click: choose) with a small arrow
                g.setFont(Fonts::get().regular(9.5f));
                g.setColour(textFaint);
                const auto sa = na.withTrimmedTop(na.getHeight() / 2 + 2).withTrimmedRight(10);
                const juce::String shown = src.isNotEmpty() ? src : juce::String(lane == 1 ? "input" : "choose input");
                g.drawText(shown, sa, juce::Justification::topLeft, true);
                const float ax = (float) juce::jmin(sa.getRight(), sa.getX() + juce::GlyphArrangement::getStringWidthInt(Fonts::get().regular(9.5f), shown) + 4);
                const float ay = (float) sa.getY() + 4.0f;
                juce::Path tri;
                tri.addTriangle(ax, ay, ax + 6.0f, ay, ax + 3.0f, ay + 3.5f);
                g.fillPath(tri);
            }
            // the meter: a thin upright bar
            const auto m = stripCell(lane, 3).reduced(0, 3);
            g.setColour(line);
            g.drawRect(m.toFloat(), 1.0f);
            const float lvl = meterLevel ? meterLevel(lane) : 0.0f;
            const float db = juce::Decibels::gainToDecibels(lvl, -60.0f);
            const float h = juce::jlimit(0.0f, 1.0f, (db + 60.0f) / 60.0f) * (float) (m.getHeight() - 2);
            g.setColour(db > -1.0f ? accent : textDim);
            g.fillRect((float) m.getX() + 1.0f, (float) m.getBottom() - 1.0f - h, (float) m.getWidth() - 2.0f, h);
        }
    }

    // ruler: a tick step that leaves >= 70 px between labels
    {
        const auto ruler = rulerArea();
        const double steps[] = { 0.05, 0.1, 0.25, 0.5, 1, 2, 5, 10, 15, 30, 60, 120, 300 };
        double step = 300;
        for (double s2 : steps) if (s2 / secondsPerPixel >= 70.0) { step = s2; break; }
        g.setFont(Fonts::get().regular(10.5f));
        for (double t = std::floor(v0 / step) * step; t <= v1; t += step)
        {
            const float x = timeToX(t);
            if (x < (float) lanes.getX()) continue;
            g.setColour(grid);
            g.drawVerticalLine((int) x, (float) ruler.getBottom(), (float) lanes.getBottom());
            g.setColour(textFaint);
            const int m = (int) (t / 60.0);
            const double sec = t - m * 60.0;
            const juce::String label = juce::String(m) + ":" + (step < 1.0 ? juce::String(sec, step < 0.1 ? 2 : 1).paddedLeft('0', step < 0.1 ? 5 : 4)
                                                                            : juce::String((int) std::lround(sec)).paddedLeft('0', 2));
            g.drawText(label, juce::Rectangle<float>(x + 3.0f, (float) ruler.getY(), 60.0f, (float) ruler.getHeight()), juce::Justification::centredLeft, false);
        }
        // the REPEAT part: a band on the ruler, faint over the lanes (bright while REPEAT is on)
        const bool dragging = loopDragging && std::abs(timeToX(loopDragTo) - timeToX(loopDragFrom)) >= 4.0f;
        if (dragging || player.hasLoop())
        {
            const double a = dragging ? std::min(loopDragFrom, loopDragTo) : player.getLoopFromSeconds();
            const double b = dragging ? std::max(loopDragFrom, loopDragTo) : player.getLoopToSeconds();
            const float x0 = std::max(timeToX(a), (float) lanes.getX()), x1 = std::min(timeToX(b), (float) lanes.getRight());
            if (x1 > x0)
            {
                const bool on = dragging || player.isRepeat();
                const auto accent = juce::Colour(0xffd23c42);
                g.setColour(on ? accent.withAlpha(0.55f) : juce::Colours::white.withAlpha(0.18f));
                g.fillRect(juce::Rectangle<float>(x0, (float) ruler.getY(), x1 - x0, (float) ruler.getHeight()));
                g.setColour(on ? accent.withAlpha(0.07f) : juce::Colours::white.withAlpha(0.03f));
                g.fillRect(juce::Rectangle<float>(x0, (float) ruler.getBottom(), x1 - x0, (float) (lanes.getBottom() - ruler.getBottom())));
                g.setColour(on ? accent : juce::Colours::white.withAlpha(0.4f));
                g.drawVerticalLine((int) x0, (float) ruler.getY(), (float) lanes.getBottom());
                g.drawVerticalLine((int) x1, (float) ruler.getY(), (float) lanes.getBottom());
            }
        }
    }

    // the CLICK track: the metronome's beats (bars brighter, numbered)
    {
        const auto cl = clickLane();
        const bool on = player.isMetronomeOn();
        g.setFont(Fonts::get().semibold(10.5f));
        g.setColour(on ? text : textDim);
        g.drawText("CLICK", juce::Rectangle<int>(4, cl.getY(), 88, cl.getHeight()), juce::Justification::centredLeft, false);
        g.setColour(line);
        g.drawRect(cl, 1);
        if (!on)
        {
            g.setColour(textFaint);
            g.setFont(Fonts::get().regular(9.5f));
            g.drawText("metronome off - CLICK (below) switches it on", cl.reduced(8, 0), juce::Justification::centredLeft, true);
        }
        else
        {
            const auto map = player.tempoMap();
            const auto& changes = player.getTempoChanges();
            const bool bar0 = !changes.empty() && changes.front().bar == 0; // the song replaces the metronome row (MIDI)
            auto unitAt = [&](int si) {
                const auto& sg = map.segment(si);
                for (const auto& c : changes)
                    if (c.bar == sg.bar) return c.unit;
                return sg.grid.compound || sg.grid.beats == 7 ? 8 : 4;
            };
            const double rate = map.segment(0).grid.sampleRate;
            const float top = (float) cl.getY() + 2.0f, bot = (float) cl.getBottom() - 2.0f;
            const float dim = player.isClickInFiles() ? 1.0f : 0.6f;
            int drawn = 0;
            for (int si = map.segmentAtSample(std::max(0.0, v0) * rate); si < map.numSegments() && drawn < 4000; ++si)
            {
                const auto& sg = map.segment(si);
                const double segStart = sg.start / rate, spb = sg.samplesPerClick() / rate;
                const double segEnd = si + 1 < map.numSegments() ? map.segment(si + 1).start / rate : 1.0e12;
                if (segStart > v1) break;
                const int beats = sg.clicksPerBar();
                const bool beatsToo = spb / secondsPerPixel >= 5.0, barNumbers = spb * beats / secondsPerPixel >= 28.0;
                g.setFont(Fonts::get().semibold(9.0f));
                const auto first = (juce::int64) std::max(0.0, std::floor((std::max(v0, segStart) - segStart) / spb));
                for (juce::int64 b = first; segStart + (double) b * spb < segEnd - 1e-9 && segStart + (double) b * spb <= v1 && drawn < 4000; ++b)
                {
                    const bool bar = b % beats == 0;
                    if (!bar && !beatsToo) { b = (b / beats + 1) * beats - 1; continue; } // to the next bar line
                    ++drawn;
                    const float x = timeToX(segStart + (double) b * spb);
                    if (x < (float) lanes.getX()) continue;
                    g.setColour((bar ? accent : textDim).withMultipliedAlpha(dim));
                    g.drawLine(x, bar ? top : top + (bot - top) * 0.45f, x, bot, bar ? 1.5f : 1.0f);
                    if (bar && barNumbers && !(b == 0 && si > 0))
                    {
                        g.setColour(textFaint);
                        g.drawText(juce::String(sg.bar + (int) (b / beats) + 1), juce::Rectangle<float>(x + 3.0f, top, 30.0f, (bot - top) * 0.6f),
                                   juce::Justification::centredLeft, false);
                    }
                }
                // where the tempo / meter changes: the new values
                if (si > 0 || bar0)
                {
                    const float x = timeToX(segStart);
                    if (x >= (float) lanes.getX() - 1.0f && x <= (float) lanes.getRight())
                    {
                        juce::String t;
                        t << "BAR " << (sg.bar + 1) << ": " << juce::String(sg.grid.bpm, juce::exactlyEqual(sg.grid.bpm, std::round(sg.grid.bpm)) ? 0 : 1)
                          << " BPM " << ampsurd::drums::meterText(sg.grid.beats, sg.grid.compound, unitAt(si));
                        g.setFont(Fonts::get().semibold(9.5f));
                        const float w = juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), t) + 8.0f;
                        const auto r = juce::Rectangle<float>(x + 1.0f, (float) cl.getY() + 1.0f, w, (float) cl.getHeight() - 2.0f);
                        g.setColour(background);
                        g.fillRect(r);
                        g.setColour(accent);
                        g.drawText(t, r.reduced(4.0f, 0.0f), juce::Justification::centredLeft, false);
                    }
                }
            }
        }
    }

    // the DRUMS track: a block per bar with its pattern's letter
    {
        const auto dl = drumsLane();
        const auto& d = player.getDrums();
        g.setFont(Fonts::get().semibold(10.5f));
        g.setColour(d.isEmpty() ? textDim : text);
        g.drawText("DRUMS", juce::Rectangle<int>(4, dl.getY(), 88, dl.getHeight()), juce::Justification::centredLeft, false);
        g.setColour(line);
        g.drawRect(dl, 1);
        if (d.bars.empty())
        {
            g.setColour(textFaint);
            g.setFont(Fonts::get().regular(9.5f));
            g.drawText("no drums yet - EDIT DRUMS or click here to build a rhythm", dl.reduced(8, 0), juce::Justification::centredLeft, true);
        }
        else
        {
            const auto map = player.tempoMap();
            const double rate = map.segment(0).grid.sampleRate;
            g.saveState();
            g.reduceClipRegion(dl.reduced(1));
            for (int b = 0; b < (int) d.bars.size(); ++b)
            {
                const double t0 = map.barStart(b) / rate, t1 = map.barStart(b + 1) / rate, barSec = t1 - t0;
                if (t0 > v1) break;
                if (t1 < v0 || t0 > v1) continue;
                const int p = d.bars[(size_t) b];
                if (p < 0) continue;
                const auto r = juce::Rectangle<float>(timeToX(t0) + 1.0f, (float) dl.getY() + 3.0f, (float) (barSec / secondsPerPixel) - 2.0f, (float) dl.getHeight() - 6.0f);
                const bool empty = d.patterns[(size_t) p].isEmpty();
                g.setColour(empty ? raised : raised.brighter(0.35f));
                g.fillRect(r);
                if (r.getWidth() > 12.0f)
                {
                    g.setColour(empty ? textFaint : text);
                    g.setFont(Fonts::get().semibold(9.5f));
                    g.drawText(juce::String::charToString((juce::juce_wchar) ('A' + p)), r.reduced(3.0f, 0.0f), juce::Justification::centredLeft, false);
                }
            }
            g.restoreState();
        }
    }

    auto drawLane = [&](juce::Rectangle<int> lane, juce::AudioThumbnail& th, double start, double length, juce::Colour c) {
        g.setColour(line);
        g.drawRect(lane, 1);
        if (length <= 0.0 || th.getTotalLength() <= 0.0) return;
        const double a = std::max(v0, start), b = std::min(v1, start + length);
        if (b <= a) return;
        const auto area = juce::Rectangle<int>((int) timeToX(a), lane.getY() + 2, std::max(1, (int) (timeToX(b) - timeToX(a))), lane.getHeight() - 4);
        g.setColour(c);
        // both sides on top of each other (owner 2026-12-30: a take panned right looked thin - only the left side was drawn)
        for (int ch = 0; ch < juce::jmax(1, th.getNumChannels()); ++ch) th.drawChannel(g, area, a - start, b - start, ch, 1.0f);
    };

    // backing (starts at 0)
    drawLane(backingLane(), player.getBackingThumbnail(), 0.0, player.getBackingLengthSeconds(), textFaint);

    for (int t = 0; t < kTracks; ++t)
    {
        const auto glane = trackLane(t);
        // the composite take
        drawLane(glane, player.getTakeThumbnail(t), player.getTakeStartSeconds(t), player.getTakeLengthSeconds(t), textDim);

        // while recording: the new audio from the punch-in on
        if (recording && player.isTrackRecording(t) && player.getPassStart(t) >= 0)
        {
            const double ps = (double) player.getPassStart(t) / sr;
            const double from = player.getPunchIn(t) >= 0 ? (double) player.getPunchIn(t) / sr : ps;
            auto& th = player.getPassThumbnail(t);
            const double a = std::max(v0, from), b = std::min(v1, ps + th.getTotalLength());
            if (b > a)
            {
                const auto area = juce::Rectangle<int>((int) timeToX(a), glane.getY() + 2, std::max(1, (int) (timeToX(b) - timeToX(a))), glane.getHeight() - 4);
                g.setColour(background);
                g.fillRect(area);
                g.setColour(text);
                for (int ch = 0; ch < juce::jmax(1, th.getNumChannels()); ++ch) th.drawChannel(g, area, a - ps, b - ps, ch, 1.0f);
            }
        }

        // clips: a bracket on top of the lane with draggable start / end edges
        const auto& clips = player.getClips(t);
        for (int i = 0; i < (int) clips.size(); ++i)
        {
            const auto& c = clips[(size_t) i];
            double in = (double) c.in / sr, out = (double) c.out / sr;
            const bool dragged = drag.clip == i && drag.track == t;
            if (dragged) (drag.start ? in : out) = dragTime;
            if (out < v0 || in > v1) continue;
            const float x0 = std::max(timeToX(in), (float) lanes.getX()), x1 = std::min(timeToX(out), (float) lanes.getRight());
            const bool correction = i > 0;
            g.setColour((correction ? text : textFaint).withAlpha(0.08f));
            if (correction) g.fillRect(juce::Rectangle<float>(x0, (float) glane.getY() + 1.0f, x1 - x0, (float) glane.getHeight() - 2.0f));
            g.setColour(correction ? text : textFaint);
            g.fillRect(juce::Rectangle<float>(x0, (float) glane.getY(), x1 - x0, 3.0f));
            auto edge = [&](double tt, bool isStart) {
                const float x = timeToX(tt);
                if (x < (float) lanes.getX() || x > (float) lanes.getRight()) return;
                const bool hot = (hover.clip == i && hover.track == t && hover.start == isStart) || (dragged && drag.start == isStart);
                g.setColour(hot ? text : (correction ? textDim : textFaint));
                g.drawLine(x, (float) glane.getY(), x, (float) glane.getBottom(), hot ? 2.0f : 1.0f);
                const float hx = isStart ? x : x - 8.0f;
                g.fillRect(juce::Rectangle<float>(hx, (float) glane.getY(), 8.0f, juce::jmin(10.0f, (float) glane.getHeight() * 0.4f)));
            };
            edge(in, true);
            edge(out, false);
            if (correction && x1 - x0 > 24.0f)
            {
                g.setColour(textDim);
                g.setFont(Fonts::get().semibold(10.0f));
                g.drawText(juce::String(i + 1), juce::Rectangle<float>(x0 + 10.0f, (float) glane.getY() + 3.0f, 30.0f, 12.0f), juce::Justification::centredLeft, false);
            }
            // a button to remove the correction (owner 2026-12-05: buttons instead of the right-click menu)
            if (correction && !recording)
            {
                const auto xb = clipRemoveBox(t, i);
                if (!xb.isEmpty())
                {
                    g.setColour(raised);
                    g.fillRect(xb);
                    g.setColour(textDim);
                    g.drawRect(xb, 1);
                    const auto xr = xb.reduced(3).toFloat();
                    g.drawLine(xr.getX(), xr.getY(), xr.getRight(), xr.getBottom(), 1.4f);
                    g.drawLine(xr.getRight(), xr.getY(), xr.getX(), xr.getBottom(), 1.4f);
                }
            }
        }
        if (drag.clip >= 0 && drag.track == t)
        {
            g.setColour(text);
            g.setFont(Fonts::get().regular(11.0f));
            g.drawText(clock(dragTime), juce::Rectangle<float>(timeToX(dragTime) + 6.0f, (float) glane.getBottom() - 14.0f, 80.0f, 13.0f),
                       juce::Justification::centredLeft, false);
        }

        // an empty track explains itself
        if (!player.hasMaterial(t) && !(recording && player.isTrackRecording(t)) && !player.isRendering())
        {
            g.setColour(textFaint);
            g.setFont(Fonts::get().regular(11.0f));
            juce::String hint;
            if (t == 0)
                hint = "REC records the armed tracks. With a take: PLAY, then REC = punch in a correction, REC again = punch out. "
                       "Drag the edges of a recording to move its start / end - the joins are crossfaded.";
            else if (const juce::String src = inputSourceName ? inputSourceName(1) : juce::String(); src.isEmpty())
                hint = "INPUT 2: a mic, a keyboard... on another input of your interface. Click INPUT 2 (left) to choose the input, "
                       "then ARM it - recorded with the guitar, or alone.";
            else
                hint = player.isTwoPlayers()
                           ? "PLAYER 2 = " + src + ", through the amps marked P2." + (player.isArmed(1) ? " Armed: REC records player 2." : " ARM it (left) to record player 2.")
                           : "INPUT 2 = " + src + (player.isArmed(1) ? ". Armed: REC records it (heard now)." : ". ARM it (left) to hear it and record it.");
            g.drawFittedText(hint, glane.reduced(10, 1), juce::Justification::centredLeft, 2, 0.85f);
        }
    }

    if (player.isRendering())
    {
        g.setColour(textFaint);
        g.setFont(Fonts::get().regular(11.0f));
        g.drawText("updating the track...", trackLane(1).reduced(8, 2), juce::Justification::bottomRight, false);
    }
    else if (player.getRenderError().isNotEmpty())
    {
        g.setColour(text);
        g.setFont(Fonts::get().regular(11.0f));
        g.drawText(player.getRenderError(), trackLane(1).reduced(8, 2), juce::Justification::bottomRight, false);
    }

    // the VIDEO lane: the take's picture (camera files), its cuts, the part being chosen
    if (videoLaneShown)
    {
        const auto vl = videoLane();
        {
            // its strip: the name and what to do
            auto sa = juce::Rectangle<int>(4, vl.getY(), kLabelW - 8, vl.getHeight());
            g.setFont(Fonts::get().semibold(10.5f));
            g.setColour(text);
            g.drawText("VIDEO", sa.removeFromLeft(88), juce::Justification::centredLeft, false);
            g.setFont(Fonts::get().regular(9.5f));
            g.setColour(textFaint);
            g.drawFittedText("EDIT VIDEO (above) opens the editor", sa, juce::Justification::centredLeft, 2, 0.85f);
        }
        g.setColour(line);
        g.drawRect(vl, 1);
        const double vs = player.videoStartSongSeconds(), ve = std::max(vs, player.getLengthSeconds());
        const double a = std::max(v0, vs), b = std::min(v1, ve);
        const float top = (float) vl.getY() + 2.0f, hgt = (float) vl.getHeight() - 4.0f;
        if (b > a)
        {
            // the picture: a film strip
            const float x0 = timeToX(a), x1 = timeToX(b);
            g.setColour(raised);
            g.fillRect(juce::Rectangle<float>(x0, top, x1 - x0, hgt));
            g.setColour(grid);
            for (float x = x0 + 3.0f; x < x1 - 3.0f; x += 9.0f)
            {
                g.fillRect(juce::Rectangle<float>(x, top + 2.0f, 4.0f, 3.0f));
                g.fillRect(juce::Rectangle<float>(x, top + hgt - 5.0f, 4.0f, 3.0f));
            }
            // PICTURES of the video (what is shown there: the take's camera, or another picture), on a fixed grid of the song
            if (ampsurd::video::toolsSupported())
            {
                const float tw = hgt * 16.0f / 9.0f;
                const double minStep = (double) tw * secondsPerPixel;
                double step = 0.25;
                for (double s2 : { 0.25, 0.5, 1.0, 2.0, 5.0, 10.0, 15.0, 30.0, 60.0, 120.0, 300.0, 600.0 })
                    if (s2 >= minStep) { step = s2; break; }
                    else step = s2;
                const auto& uses = player.getVideoUses();
                const auto& angles = player.getVideoAngles();
                const auto& parts = player.getTakeScreen().cameraParts;
                int drawn = 0;
                g.saveState();
                g.reduceClipRegion(juce::Rectangle<float>(x0, top, x1 - x0, hgt).toNearestInt());
                for (double ts = std::floor(a / step) * step; ts < b && drawn < 120; ts += step, ++drawn)
                {
                    const double v = player.videoTimeOfSong(ts + step * 0.5);
                    juce::File file = player.getTakeVideo();
                    double start = 0.0;
                    const int ai = ampsurd::video::angleAt(uses, v);
                    if (ai >= 0 && ai < (int) angles.size()) { file = angles[(size_t) ai].file; start = angles[(size_t) ai].start; }
                    else if (const auto pi = ampsurd::screen::partAt(parts, v); pi > 0) { file = parts[pi - 1].file; start = parts[pi - 1].start; }
                    const double local = v - start;
                    if (local < 0.0) continue;
                    const auto img = thumbs.get(file, std::round(local * 4.0) / 4.0);
                    if (!img.isValid()) continue;
                    const float sx = timeToX(ts);
                    const auto cell = juce::Rectangle<float>(sx + 1.0f, top + 1.0f, std::max(4.0f, std::min(tw, (float) (step / secondsPerPixel)) - 2.0f), hgt - 2.0f);
                    g.saveState();
                    g.reduceClipRegion(cell.toNearestInt());
                    g.setOpacity(0.9f);
                    g.drawImageWithin(img, (int) cell.getX(), (int) cell.getY(), (int) cell.getWidth(), (int) cell.getHeight(), juce::RectanglePlacement::fillDestination);
                    g.restoreState();
                }
                g.restoreState();
            }
            if (player.getVideoCuts().empty() && player.getVideoUses().empty() && !selecting && x1 - x0 > 300.0f && !ampsurd::video::toolsSupported())
            {
                g.setColour(textFaint);
                g.setFont(Fonts::get().regular(10.0f));
                g.drawText("drag across the video to cut a part out - right-click a cut to change or remove it",
                           juce::Rectangle<float>(x0 + 60.0f, top, x1 - x0 - 70.0f, hgt), juce::Justification::centredLeft, true);
            }
        }
        // the cameras (switched during the take)
        const auto& parts = player.getTakeScreen().cameraParts;
        g.setFont(Fonts::get().semibold(9.5f));
        for (size_t i = 0; i <= parts.size() && !parts.empty(); ++i)
        {
            const double t = player.songTimeOfVideo(i == 0 ? 0.0 : parts[i - 1].start);
            const float x = timeToX(t);
            if (x < (float) lanes.getX() - 60.0f || x > (float) lanes.getRight()) continue;
            g.setColour(textDim);
            if (i > 0) g.drawLine(x, top, x, top + hgt, 1.5f);
            g.drawText("CAM " + juce::String((int) i + 1), juce::Rectangle<float>(std::max(x, (float) lanes.getX()) + 4.0f, top, 50.0f, hgt),
                       juce::Justification::centredLeft, false);
        }
        // the other pictures shown (second camera, re-filmed parts, phone videos)
        {
            const auto& uses = player.getVideoUses();
            const auto& angles = player.getVideoAngles();
            const juce::Colour pic(0xff4a90d9);
            for (const auto& u : uses)
            {
                const double sf = player.songTimeOfVideo(u.from), st2 = player.songTimeOfVideo(u.to);
                if (st2 < v0 || sf > v1) continue;
                const float x0 = std::max(timeToX(sf), (float) lanes.getX()), x1 = std::min(timeToX(st2), (float) lanes.getRight());
                const auto r = juce::Rectangle<float>(x0, top, std::max(1.0f, x1 - x0), hgt);
                g.setColour(pic);
                g.drawRect(r, 2.0f);
                const auto band = r.withHeight(12.0f);
                g.setColour(pic.withAlpha(0.85f));
                g.fillRect(band);
                if (x1 - x0 > 30.0f && juce::isPositiveAndBelow(u.angle, (int) angles.size()))
                {
                    g.setColour(juce::Colours::white);
                    g.setFont(Fonts::get().semibold(9.0f));
                    g.drawText(angles[(size_t) u.angle].name, band.reduced(3.0f, 0.0f), juce::Justification::centredLeft, true);
                }
            }
        }
        // the cuts
        const auto& cuts = player.getVideoCuts();
        for (int i = 0; i < (int) cuts.size(); ++i)
        {
            double from = cuts[(size_t) i].from, to = cuts[(size_t) i].to;
            if (cutDrag.index == i) (cutDrag.start ? from : to) = cutDragTime;
            const double sf = player.songTimeOfVideo(from), st2 = player.songTimeOfVideo(to);
            if (st2 < v0 || sf > v1) continue;
            const float x0 = std::max(timeToX(sf), (float) lanes.getX()), x1 = std::min(timeToX(st2), (float) lanes.getRight());
            const bool snd = cuts[(size_t) i].withSound;
            const auto r = juce::Rectangle<float>(x0, top, std::max(1.0f, x1 - x0), hgt);
            g.setColour(snd ? accent.withAlpha(0.75f) : juce::Colours::black);
            g.fillRect(r);
            g.setColour(snd ? accent : textFaint);
            g.drawRect(r, 1.0f);
            if (x1 - x0 > 44.0f)
            {
                g.setColour(text);
                g.setFont(Fonts::get().semibold(9.5f));
                g.drawText(snd ? "CUT" : "BLACK", r.reduced(4.0f, 0.0f), juce::Justification::centred, false);
            }
            for (int e2 = 0; e2 < 2; ++e2)
            {
                const bool isStart = e2 == 0;
                const float x = timeToX(isStart ? sf : st2);
                if (x < (float) lanes.getX() || x > (float) lanes.getRight()) continue;
                const bool hot = (cutHover.index == i && cutHover.start == isStart) || (cutDrag.index == i && cutDrag.start == isStart);
                g.setColour(hot ? text : textDim);
                g.drawLine(x, (float) vl.getY(), x, (float) vl.getBottom(), hot ? 2.0f : 1.0f);
            }
        }
        if (cutDrag.index >= 0)
        {
            g.setColour(text);
            g.setFont(Fonts::get().regular(11.0f));
            const double t = player.songTimeOfVideo(cutDragTime);
            g.drawText(clock(t), juce::Rectangle<float>(timeToX(t) + 6.0f, (float) vl.getY() - 14.0f, 80.0f, 13.0f), juce::Justification::centredLeft, false);
        }
        if (selecting && std::abs(selTo - selFrom) > 0.0)
        {
            const float x0 = std::max(timeToX(std::min(selFrom, selTo)), (float) lanes.getX());
            const float x1 = std::min(timeToX(std::max(selFrom, selTo)), (float) lanes.getRight());
            g.setColour(text.withAlpha(0.18f));
            g.fillRect(juce::Rectangle<float>(x0, (float) vl.getY(), x1 - x0, (float) vl.getHeight()));
            g.setColour(text);
            g.drawRect(juce::Rectangle<float>(x0, (float) vl.getY(), x1 - x0, (float) vl.getHeight()), 1.0f);
        }
    }

    // playhead
    const float px = timeToX(player.getPositionSeconds());
    if (px >= (float) lanes.getX() && px <= (float) lanes.getRight())
    {
        g.setColour(text);
        g.drawLine(px, (float) rulerArea().getY(), px, (float) lanes.getBottom(), 1.5f);
    }
    // "delete?" over the track that asks
    if (confirming >= 0)
    {
        const auto lane = confirmLane();
        g.setColour(background.withAlpha(0.92f));
        g.fillRect(lane);
        g.setColour(accent);
        g.drawRect(lane, 1);
        g.setColour(text);
        g.setFont(Fonts::get().semibold(11.5f));
        g.drawText(confirming == kConfirmDrums ? "Delete the drum track? (Ctrl+Z brings it back)"
                   : confirming == 0 ? "Delete the backing track?"
                                   : "Delete the " + juce::String(confirming == 1 ? "guitar" : "INPUT 2") + " track? (Ctrl+Z brings it back)",
                   lane.withTrimmedLeft(10).withWidth(246), juce::Justification::centredLeft, true);
    }
}

// ---------------------------------------------------------------------------------------------
// PlayerPanel
// ---------------------------------------------------------------------------------------------
PlayerPanel::PlayerPanel(AmpsurdProcessor& p, PlayerRecorder& pl) : proc(p), player(pl), timeline(pl)
{
    addAndMakeVisible(timeline);
    for (auto* b : { &startButton, &playButton, &pauseButton, &stopButton, &recButton, &zoomOutButton,
                     &zoomInButton, &fitButton, &loadButton, &removeButton, &closeButton })
        addAndMakeVisible(*b);
    addChildComponent(saveButton);   // (FILE menu)
    addChildComponent(bounceButton);
    startButton.onClick = [this] { player.toStart(); };
    playButton.onClick = [this] {
        if (player.isBusy())
        {
            setStatus("Still saving / bouncing (" + juce::String(juce::roundToInt(player.getProgress() * 100.0f)) + " %) - PLAY works again when it is done.");
            return;
        }
        player.play();
    };
    pauseButton.onClick = [this] { player.pause(); };
    stopButton.onClick = [this] { if (videoRecording) recordPressed(); else player.stop(); }; // a video take: stopped and saved at once
    recButton.onClick = [this] { recordPressed(); };
    addAndMakeVisible(repeatButton);
    repeatButton.setWantsKeyboardFocus(false);
    repeatButton.setClickingTogglesState(false);
    repeatButton.setTooltip("REPEAT: while PLAY runs, the chosen part plays over and over (drag on the time ruler above the tracks to "
                            "choose it; a right-click on the ruler clears it). Recording is never repeated. REC SESSION records it all.");
    repeatButton.onClick = [this] {
        if (!player.hasLoop())
        {
            setStatus("REPEAT: first drag on the time ruler (above the tracks) over the part that should repeat.");
            return;
        }
        player.setRepeat(!player.isRepeat());
        setStatus(player.isRepeat() ? "REPEAT on: " + juce::String(player.getLoopFromSeconds(), 2) + " - " + juce::String(player.getLoopToSeconds(), 2)
                                          + " s plays over and over while PLAY runs."
                                    : juce::String("REPEAT off."));
        timeline.repaint();
    };
    timeline.onLoopChanged = [this] {
        if (player.hasLoop())
            setStatus("REPEAT " + juce::String(player.isRepeat() ? "on" : "off") + ": " + juce::String(player.getLoopFromSeconds(), 2) + " - "
                      + juce::String(player.getLoopToSeconds(), 2) + " s (the REPEAT button switches it; right-click the ruler to clear it).");
    };
    addAndMakeVisible(sessionButton);
    sessionButton.setWantsKeyboardFocus(false);
    sessionButton.setClickingTogglesState(false);
    sessionButton.setTooltip("REC SESSION: records the chosen SCREEN (and / or the camera) with everything AMPSURD plays - live playing, "
                             "PLAY, jumps, REAMP, tone changes - until you press it again (STOP SESSION). Your tracks are not changed. "
                             "Saved as \"AMPSURD session <date>.mp4\" in Recordings. Choose the screen in the camera window (VIDEO).");
    sessionButton.onClick = [this] { if (demoRecording) finishDemoVideo(); else startDemoVideo(); };
    addAndMakeVisible(editVideoButton);
    editVideoButton.setWantsKeyboardFocus(false);
    editVideoButton.setTooltip("EDIT VIDEO: opens the video editor (the camera window's EDIT tab) at the playhead - cut parts out, re-film "
                               "them, show another picture, save the MP4. All with buttons");
    editVideoButton.onClick = [this] {
        if (!player.takeHasVideo()) { setStatus("No video take yet: switch VIDEO on and record one."); return; }
        const double v = player.videoTimeOfSong(player.getPositionSeconds());
        if (cameraWindow == nullptr) setVideo(true);
        if (cameraWindow != nullptr)
        {
            cameraWindow->view().openEditor(v);
            cameraWindow->toFront(true);
        }
    };
    addAndMakeVisible(videoButton);
    videoButton.setClickingTogglesState(true);
    videoButton.setWantsKeyboardFocus(false);
    videoButton.onClick = [this] { setVideo(videoButton.getToggleState()); };
    camera.onError = [this, sp = juce::Component::SafePointer<PlayerPanel>(this)](const juce::String& e) {
        proc.getEventLog().add("Video", "Camera: " + e);
        juce::MessageManager::callAsync([sp, e] {
            if (sp == nullptr) return;
            sp->setStatus("Camera: " + e);
            if (sp->cameraWindow != nullptr)
            {
                sp->cameraWindow->view().setStatus("Camera: " + e);
                // over the picture too (owner 2026-12-07: say clearly when a camera gives no real picture)
                if (e.startsWith("VIDEO STOPPED")) // a take that cannot write its picture (owner 2026-12-24: never silently)
                    sp->cameraWindow->view().showNotice("VIDEO STOPPED - THE CAMERA PICTURE CANNOT BE WRITTEN (DISK FULL?) - the sound goes on", 30.0, false);
                else
                    sp->cameraWindow->view().showNotice("CAMERA PROBLEM - see the message below", 10.0, false);
            }
        });
    };
    player.onDiskProblem = [this](const juce::String& e) { // (owner 2026-12-24: never silently)
        proc.getEventLog().add("Recording", e);
        setStatus(e);
        if (cameraWindow != nullptr) cameraWindow->view().showNotice("THE DISK COULD NOT KEEP UP - SEE THE MESSAGE BELOW", 15.0, false);
    };
    // which camera, its formats, what was chosen, error codes (owner 2026-11-26: the Canon R50 could not be opened)
    camera.onInfo = [this](const juce::String& e) { proc.getEventLog().add("Video", e); };
    // SCREEN BOX problems: shown (in the player and the camera window) and kept in the log (owner 2026-11-12: the
    // screen was not in his video and nothing said why)
    screenCap.onError = [this](const juce::String& e) {
        setStatus("Screen: " + e);
        if (cameraWindow != nullptr)
        {
            cameraWindow->view().setStatus("Screen: " + e);
            if (e.startsWith("SCREEN RECORDING STOPPED"))
                cameraWindow->view().showNotice("SCREEN RECORDING STOPPED (DISK FULL?) - the camera and the sound go on", 30.0, false);
        }
        proc.getEventLog().add("Video", "Screen: " + e);
    };
    screenCap.onInfo = [this](const juce::String& e) { proc.getEventLog().add("Video", e); };
    videoButton.setEnabled(VideoCapture::isSupported());
    videoButton.setTooltip(VideoCapture::isSupported()
                               ? juce::String("VIDEO on: REC also films you with the computer's camera (its own window). A video take is one "
                                              "continuous take from the playhead (click in the timeline to choose where); SAVE AS... -> MP4 VIDEO saves it with AMPSURD's sound")
                               : juce::String("Video recording is not available on this system"));
    timeline.onDeleteTrack = [this](int t) {
        if (videoRecording) return;
        if (cameraWindow != nullptr) cameraWindow->view().stopPlayback();
        player.clearTake(t);
        setStatus(juce::String(t == 0 ? "Guitar" : "INPUT 2") + " track deleted (Ctrl+Z brings it back).");
    };
    timeline.onVideoEdited = [this](const juce::String& what) {
        savedTakeVideo = juce::File(); // the saved MP4 has no such cut: a new video take must not throw this one away unasked
        setStatus(what + (what.contains("Ctrl+Z") ? juce::String(".") : juce::String(" (Ctrl+Z takes it back)."))
                  + " PLAY shows it; SAVE AS... with MP4 VIDEO saves the video with it.");
        proc.getEventLog().add("Video", what);
    };
    timeline.onRefilm = [this](double a, double b, bool withSound) { startRefilm(a, b, withSound); };
    timeline.onAddVideo = [this](double a, double b) { addVideo(a, b); };
    timeline.onArm = [this](int t) { armPressed(t); };
    timeline.onReamp = [this](int t) {
        const bool on = !player.isReamp(t);
        player.setReamp(t, on);
        setStatus(on ? "REAMP on: " + juce::String(t == 0 ? "the guitar's" : "player 2's") + " DI plays through AMPSURD - change the sound while it "
                       "plays. PRINT makes it the take (REC records your live playing and switches REAMP off)."
                     : juce::String("REAMP off: the recorded take plays again."));
        refresh();
    };
    timeline.onPrint = [this](int t) {
        const auto e = player.print(t);
        if (e.isNotEmpty()) { setStatus(e); return; }
        proc.getEventLog().add("Recording", "PRINT: track " + juce::String(t + 1) + " - its DI through the current sound");
        setStatus("PRINTING: the DI plays through the current sound into a new take - STOP cancels.");
        refresh();
    };
    player.onPrinted = [this](int t) {
        setStatus("PRINTED: " + juce::String(t == 0 ? "the guitar" : "player 2") + " now has the new sound as its take (Ctrl+Z / Cmd+Z: the old one).");
        proc.getEventLog().add("Recording", "PRINT finished: track " + juce::String(t + 1));
        refresh();
    };
    timeline.onInputSource = [this](int t) { if (t == 1) chooseInput2(false); else chooseGuitarInput(); };
    timeline.inputSourceName = [this](int t) { return t == 1 ? input2Name() : guitarInputName(); };
    timeline.meterLevel = [this](int lane) { return lane == 0 ? backLevel : lane == 1 ? takeLevel : input2Level; };
    timeline.onDeleteDrums = [this] {
        ampsurd::drums::Song none;
        none.tempo = player.getDrums().tempo; // the tempo changes belong to the click too: they stay
        none.gainDb = player.getDrums().gainDb;
        none.levelDb = player.getDrums().levelDb; // the drums' levels are the kit's setting: they stay
        player.setDrums(none, true);
        setStatus("Drum track deleted (Ctrl+Z brings it back).");
    };
    timeline.onDeleteBacking = [this] {
        if (cameraWindow != nullptr) cameraWindow->view().stopPlayback();
        player.deleteBacking();
        setStatus("Backing track deleted (Ctrl+Z brings it back).");
    };
    zoomInButton.onClick = [this] { timeline.zoomIn(); };
    zoomOutButton.onClick = [this] { timeline.zoomOut(); };
    fitButton.onClick = [this] { timeline.fit(); };
    loadButton.onClick = [this] { loadBacking(); };
    removeButton.onClick = [this] { player.deleteBacking(); };
    saveButton.onClick = [this] { saveAs(); };
    bounceButton.onClick = [this] {
        setStatus("Bouncing...");
        player.bounce([this](const juce::String& err) {
            setStatus(err.isEmpty() ? "Bounced: backing + take are the new backing track. Record the next layer. (Ctrl+Z takes the bounce back.)" : err);
        });
    };
    closeButton.onClick = [this] { if (onClose) onClose(); };
    closeButton.getProperties().set("redAlways", true); // owner 2026-11-10: CLOSE is red
    addAndMakeVisible(dockButton);
    dockButton.setWantsKeyboardFocus(false);
    dockButton.onClick = [this] { if (onDockToggle) onDockToggle(); };
    setDocked(false);
    addChildComponent(projectsButton); // (FILE menu)
    projectsButton.setWantsKeyboardFocus(false);
    projectsButton.setTooltip("PROJECTS: every recording is kept as a project by itself (backing, tracks, video, edits). Open any of them "
                              "again here - also after AMPSURD was closed - or start a NEW PROJECT");
    projectsButton.onClick = [this] { showProjects(); };
    removeButton.setVisible(false); // the X next to the backing track removes it (room for INPUT 2 VOL)
    startButton.setTooltip("Back to the start");
    recButton.setTooltip("Records the armed tracks (GUITAR, INPUT 2). No take yet: record it. With a take: punch in a correction here "
                         "(the take is replaced from this point); press again to punch out. Start PLAY a little earlier, then the "
                         "correction's start can later be dragged earlier too. Keys: R or Ctrl+R = REC, Space = STOP");
    pauseButton.setTooltip("Pause / continue (also while recording: the recording continues seamlessly)");
    zoomInButton.setTooltip("Zoom in (or mouse wheel over the timeline; Shift + wheel scrolls)");
    zoomOutButton.setTooltip("Zoom out");
    fitButton.setTooltip("Show the whole song");
    bounceButton.setTooltip("Mix backing + take into a new backing track, to record another layer on top. Ctrl+Z takes it back");
    removeButton.setTooltip("Remove the backing track (Ctrl+Z brings it back)");
    saveButton.setTooltip("Save the recording (guitar alone, or with the backing track)");
    loadButton.setTooltip("Backing track or click track: WAV, FLAC, MP3, OGG, AIFF");

    auto setupDb = [this](juce::Slider& sl, double lo, double hi, std::function<void(float)> apply, double initial, const juce::String& unit) {
        sl.setSliderStyle(juce::Slider::LinearHorizontal);
        sl.setTextBoxStyle(juce::Slider::TextBoxRight, false, 64, 20);
        sl.setRange(lo, hi, 0.1);
        sl.setValue(initial, juce::dontSendNotification);
        sl.setTextValueSuffix(" " + unit);
        sl.setDoubleClickReturnValue(true, 0.0);
        sl.onValueChange = [&sl, apply] { apply((float) sl.getValue()); };
        addAndMakeVisible(sl);
    };
    setupDb(backVol, -40.0, 6.0, [this](float v) { player.setBackingGainDb(v); }, player.getBackingGainDb(), "dB");
    setupDb(takeVol, -40.0, 6.0, [this](float v) { player.setTakeGainDb(v); }, player.getTakeGainDb(), "dB");
    takeVol.setTooltip("GUITAR VOL: the GUITAR track's level - the take when it plays, and your guitar on the monitors while "
                       "recording. The recording itself is not changed");
    setupDb(input2Vol, -40.0, 6.0, [this](float v) { player.setTakeGainDb(v, 1); }, player.getTakeGainDb(1), "dB");
    // the track volumes are knobs in the tracks' strips (owner 2026-11-12), with LOAD (backing) and LISTEN (INPUT 2)
    for (auto* k : { &backVol, &takeVol, &input2Vol })
    {
        k->setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        k->setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        k->setPopupDisplayEnabled(true, true, nullptr);
        k->setWantsKeyboardFocus(false);
        timeline.addAndMakeVisible(*k);
    }
    backVol.setTooltip("VOL of the backing track. Double-click: 0 dB");
    input2Vol.setTooltip("INPUT 2 VOL: the INPUT 2 track's level - its take when it plays, and the live INPUT 2 while it is armed. "
                         "The recording itself is not changed");
    loadButton.setButtonText("LOAD");
    timeline.addAndMakeVisible(loadButton);
    timeline.addAndMakeVisible(twoPlayersButton);
    twoPlayersButton.setWantsKeyboardFocus(false);
    twoPlayersButton.setTooltip("2 PLAYERS: a second guitarist plays into INPUT 2's input, through their own amps (P1 / P2 on the amp cards). "
                                "Both are recorded together, each on their own track");
    twoPlayersButton.onClick = [this] { if (onSetTwoPlayers) onSetTwoPlayers(!proc.isTwoPlayersOn()); };
    setupDb(offset, -50.0, 50.0, [this](float v) { player.setOffsetMs(v); }, player.getOffsetMs(), "ms");
    offset.setTooltip("Fine-tune where recordings land, if your audio driver reports its latency slightly wrong");

    formatBox.addItemList(PlayerRecorder::formatNames(), 1);
    formatBox.addItem("MP4 VIDEO", PlayerRecorder::formatNames().size() + 1); // the video take with AMPSURD's sound
    formatBox.setItemEnabled(PlayerRecorder::formatNames().size() + 1, isVideoExportSupported());
    formatBox.setSelectedItemIndex(1, juce::dontSendNotification); // WAV 24-bit (owner 2026-11-13: the default for every save)
    formatBox.onChange = [this] { rateBox.setEnabled(formatBox.getSelectedItemIndex() < PlayerRecorder::formatNames().size()); };
    for (auto r : PlayerRecorder::exportRates()) rateBox.addItem(juce::String(r / 1000.0, 1) + " kHz", (int) r);
    rateBox.setSelectedItemIndex(0, juce::dontSendNotification);   // 44.1 kHz
    contentBox.addItem("WITH BACKING", 1);
    contentBox.addItem("WITHOUT BACKING", 2); // the recorded tracks (GUITAR + INPUT 2) only
    contentBox.addItem("DI ONLY (DRY GUITAR)", 3); // the players' DI, for reamping elsewhere / MATCH TONE (owner 2026-12-30)
    contentBox.setSelectedId(1, juce::dontSendNotification);
    for (auto* c : { &formatBox, &rateBox, &contentBox }) addChildComponent(*c); // chosen in SAVE AS (FILE menu)

    // ---- metronome (settings of this computer; the tempo is AMPSURD's TEMPO, also used by delay SYNC)
    juce::PropertiesFile::Options po;
    po.applicationName = "AMPSURD"; po.filenameSuffix = ".settings"; po.osxLibrarySubFolder = "Application Support";
    juce::PropertiesFile pf(po);
    // CLICK track in saved files (owner 2026-12-14): remembered on this computer, off by default
    player.setClickInFiles(pf.getBoolValue("clickInFiles", false));
    player.setDrumsInFiles(pf.getBoolValue("drumsInFiles", true));
    timeline.onEditDrums = [this](int bar) { openDrums(bar); };
    timeline.onImportMidi = [this] { importMidi(); };
    timeline.onTempoMessage = [this](const juce::String& t) { setStatus(t); };
    timeline.onClickInFiles = [](bool on) {
        juce::PropertiesFile::Options o2;
        o2.applicationName = "AMPSURD"; o2.filenameSuffix = ".settings"; o2.osxLibrarySubFolder = "Application Support";
        juce::PropertiesFile f(o2);
        f.setValue("clickInFiles", on);
        f.saveIfNeeded();
    };
    // INPUT 2 LISTEN: remembered on this computer
    timeline.addAndMakeVisible(listenButton);
    listenButton.setWantsKeyboardFocus(false);
    listenButton.setClickingTogglesState(false);
    listenButton.setTooltip("LISTEN: hear INPUT 2 on your speakers / headphones while it is armed. Switch it off (MUTED) for a microphone "
                            "near the speakers - it would feed back (howl). INPUT 2 is still recorded; the recorded take still plays");
    listenButton.onClick = [this] { setInput2Listen(!player.isInput2Listen()); };
    setInput2Listen(pf.getBoolValue("input2Listen", true));
    addAndMakeVisible(clickButton);
    for (auto* c : { (juce::Component*) &tapButton, (juce::Component*) &bpmSlider, (juce::Component*) &clickVol, (juce::Component*) &meterBox,
                     (juce::Component*) &countInBox })
        metroSheet.addAndMakeVisible(*c);
    clickButton.setClickingTogglesState(true);
    clickButton.setToggleState(pf.getBoolValue("clickOn", false), juce::dontSendNotification);
    clickButton.setWantsKeyboardFocus(false);
    tapButton.setWantsKeyboardFocus(false);
    clickButton.setTooltip("Metronome on / off (the CLICK track above BACKING). Heard; saved files contain it only when the CLICK track "
                           "says IN SAVED FILES. Runs also while stopped (to practise)");
    tapButton.setTooltip("Tap the tempo: click TAP in time, at least twice");
    bpmSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    bpmSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 64, 20);
    bpmSlider.setTextBoxIsEditable(true);
    bpmAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(p.params, "tempo", bpmSlider);
    bpmSlider.textFromValueFunction = [](double v) { return juce::String(v, 1) + " BPM"; };
    bpmSlider.valueFromTextFunction = [](const juce::String& t) { return t.retainCharacters("0123456789.").getDoubleValue(); };
    bpmSlider.updateText();
    bpmSlider.setTooltip("Tempo (also the tempo of the delays in SYNC). Click the value to type it");
    clickVol.setSliderStyle(juce::Slider::LinearHorizontal);
    clickVol.setTextBoxStyle(juce::Slider::TextBoxRight, false, 56, 20);
    clickVol.setRange(-40.0, 12.0, 0.5); // up to +12 dB: audible over a loud rig (the sum is limited, never clips)
    clickVol.setValue(pf.getDoubleValue("clickVol", -12.0), juce::dontSendNotification);
    clickVol.setTextValueSuffix(" dB");
    clickVol.setDoubleClickReturnValue(true, -12.0);
    const juce::StringArray meters { "2/4", "3/4", "4/4", "5/4", "6/8", "7/8", "EVEN" };
    meterBox.addItemList(meters, 1);
    meterBox.setSelectedItemIndex(juce::jlimit(0, meters.size() - 1, pf.getIntValue("clickMeter", 2)), juce::dontSendNotification);
    meterBox.setTooltip("Time signature (the first beat of each bar is accented). EVEN: every click sounds the same");
    soundBox.addItem("HI-HAT", 2);
    soundBox.addItem("BEEP", 1);
    soundBox.setSelectedId(juce::jlimit(1, 2, pf.getIntValue("clickSound", 2)), juce::dontSendNotification);
    soundBox.setTooltip("Click sound: HI-HAT (bright, cuts through distorted guitar) or BEEP");
    metroSheet.addAndMakeVisible(soundBox);
    metroSheet.addAndMakeVisible(offset);
    metroSheet.addAndMakeVisible(sheetDoneButton);
    addChildComponent(metroSheet);
    sheetDoneButton.onClick = [this] { showMetroSheet(false); };
    for (auto* b : { &metroButton, &fileButton, &helpButton })
    {
        addAndMakeVisible(*b);
        b->setWantsKeyboardFocus(false);
    }
    metroButton.setTooltip("The metronome: tempo, TAP, time signature, sound, volume, count-in - and OFFSET (where recordings land)");
    metroButton.onClick = [this] { showMetroSheet(!metroSheet.isVisible()); };
    fileButton.setTooltip("SAVE AS (WAV / FLAC / MP4 video, with or without the backing), BOUNCE, PROJECTS");
    fileButton.onClick = [this] { showFileMenu(); };
    metroSheet.painter = [this](juce::Graphics& g) {
        g.fillAll(raised);
        g.setColour(lineStrong);
        g.drawRect(metroSheet.getLocalBounds(), 1);
        auto lab = [&g](const char* t, juce::Rectangle<int> r) { drawLabel(g, t, r, textDim, juce::Justification::centredLeft, 10.5f); };
        lab("TEMPO", bpmSlider.getBounds().withX(12).withWidth(60));
        lab("METER", meterBox.getBounds().withX(meterBox.getX() - 52).withWidth(50));
        lab("SOUND", soundBox.getBounds().withX(soundBox.getX() - 52).withWidth(50));
        lab("VOL", clickVol.getBounds().withX(12).withWidth(60));
        lab("OFFSET", offset.getBounds().withX(offset.getX() - 60).withWidth(58));
    };
    metroSheet.layout = [this] {
        auto r = metroSheet.getLocalBounds().reduced(12, 10);
        auto row1 = r.removeFromTop(26);
        r.removeFromTop(8);
        auto row2 = r.removeFromTop(26);
        row1.removeFromLeft(64);
        bpmSlider.setBounds(row1.removeFromLeft(240));
        row1.removeFromLeft(6);
        tapButton.setBounds(row1.removeFromLeft(52));
        row1.removeFromLeft(62);
        meterBox.setBounds(row1.removeFromLeft(80));
        row1.removeFromLeft(62);
        soundBox.setBounds(row1.removeFromLeft(100));
        row2.removeFromLeft(64);
        clickVol.setBounds(row2.removeFromLeft(240));
        row2.removeFromLeft(16);
        countInBox.setBounds(row2.removeFromLeft(160));
        sheetDoneButton.setBounds(row2.removeFromRight(70));
        row2.removeFromRight(16);
        row2.removeFromLeft(88); // "OFFSET"
        offset.setBounds(row2);
    };
    countInBox.addItem("NO COUNT-IN", 1);
    countInBox.addItem("COUNT-IN 1 BAR", 2);
    countInBox.addItem("COUNT-IN 2 BARS", 3);
    countInBox.setSelectedId(juce::jlimit(1, 3, pf.getIntValue("clickCountIn", 1)), juce::dontSendNotification);
    countInBox.setTooltip("REC from STOP first plays 1 or 2 bars of clicks, then recording starts");
    auto changed = [this] {
        applyMetronome();
        juce::PropertiesFile::Options o;
        o.applicationName = "AMPSURD"; o.filenameSuffix = ".settings"; o.osxLibrarySubFolder = "Application Support";
        juce::PropertiesFile f(o);
        f.setValue("clickOn", clickButton.getToggleState());
        f.setValue("clickVol", clickVol.getValue());
        f.setValue("clickMeter", meterBox.getSelectedItemIndex());
        f.setValue("clickCountIn", countInBox.getSelectedId());
        f.setValue("clickSound", soundBox.getSelectedId());
        f.saveIfNeeded();
    };
    clickButton.onClick = changed;
    clickVol.onValueChange = changed;
    meterBox.onChange = changed;
    countInBox.onChange = changed;
    soundBox.onChange = changed;
    bpmSlider.onValueChange = [this] { applyMetronome(); };
    tapButton.onClick = [this] {
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (!taps.empty() && now - taps.back() > 2000.0) taps.clear(); // a pause starts a new tapping
        taps.push_back(now);
        if (taps.size() > 8) taps.erase(taps.begin());
        if (taps.size() >= 2)
        {
            const double avg = (taps.back() - taps.front()) / (double) (taps.size() - 1);
            if (auto* prm = proc.params.getParameter("tempo"))
            {
                prm->beginChangeGesture();
                prm->setValueNotifyingHost(prm->convertTo0to1((float) juce::jlimit(40.0, 240.0, 60000.0 / avg)));
                prm->endChangeGesture();
            }
        }
    };
    applyMetronome();
}

void PlayerPanel::openDrums(int bar)
{
    if (drumWindow == nullptr)
    {
        drumWindow = std::make_unique<DrumWindow>(player, [sp = juce::Component::SafePointer<PlayerPanel>(this)] {
            if (sp != nullptr) juce::MessageManager::callAsync([sp] { if (sp != nullptr) sp->drumWindow.reset(); });
        });
        auto& ed = drumWindow->editor();
        ed.onPlayStop = [this] {
            using S = PlayerRecorder::State;
            const auto st = player.getState();
            if (st == S::playing || st == S::recording) stopButton.triggerClick();
            else playButton.triggerClick();
        };
        ed.onKey = [this](const juce::KeyPress& k) { return onKey && onKey(k); };
    }
    if (bar >= 0) drumWindow->editor().showBar(bar);
    drumWindow->toFront(true);
}

void PlayerPanel::importMidi()
{
    static std::unique_ptr<juce::FileChooser> midiChooser;
    midiChooser = std::make_unique<juce::FileChooser>("IMPORT MIDI: the tempo and time signatures of a MIDI file",
                                                  juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*.mid;*.midi;*.smf;*.kar");
    midiChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                         [sp = juce::Component::SafePointer<PlayerPanel>(this)](const juce::FileChooser& fc) {
        const auto f = fc.getResult();
        if (sp == nullptr || !f.existsAsFile()) return;
        juce::MidiFile mf;
        juce::FileInputStream in(f);
        if (!in.openedOk() || !mf.readFrom(in, false)) { sp->setStatus("Not a MIDI file (or it cannot be read): " + f.getFileName()); return; }
        juce::String report;
        auto changes = ampsurd::drums::tempoFromMidi(mf, report);
        if (changes.empty()) { sp->setStatus(report); return; }
        // bar 1 goes into the metronome row when the row can show it; otherwise the song keeps it as its own first tempo
        const auto first = changes.front();
        static constexpr int rowBeats[] = { 2, 3, 4, 5, 6, 7 };
        int row = -1;
        for (int i = 0; i < 6; ++i)
        {
            const bool compound = i == 4, eighths = i == 4 || i == 5;
            if (rowBeats[i] == first.beats && compound == first.compound && (eighths ? 8 : 4) == first.unit) row = i;
        }
        if (row >= 0 && first.bpm >= 40.0 && first.bpm <= 240.0)
        {
            sp->meterBox.setSelectedItemIndex(row, juce::sendNotificationSync);
            sp->bpmSlider.setValue(first.bpm, juce::sendNotificationSync);
            changes.erase(changes.begin());
        }
        else
            report << ". Bar 1 (" << ampsurd::drums::meterText(first.beats, first.compound, first.unit)
                   << ") is kept by the song - the metronome row cannot show it";
        sp->player.setTempoChanges(changes, true);
        sp->applyMetronome();
        sp->setStatus(report + (sp->player.isMetronomeOn() ? "." : ". CLICK (below) switches the metronome on.") + "  Ctrl+Z takes it back.");
        sp->timeline.repaint();
    });
}

void PlayerPanel::applyMetronome()
{
    static constexpr int beats[] = { 2, 3, 4, 5, 6, 7, 1 };
    const int m = juce::jlimit(0, 6, meterBox.getSelectedItemIndex());
    player.setClickSound(soundBox.getSelectedId() - 1);
    player.setMetronome(clickButton.getToggleState(), bpmSlider.getValue(), beats[m], m == 4, (float) clickVol.getValue(),
                        countInBox.getSelectedId() - 1);
}

void PlayerPanel::resized()
{
    // one top row (owner 2026-12-15 "much too dense": the tracks need the height): transport, time + state, zoom, CLOSE
    auto r = getLocalBounds().reduced(16, 10);
    auto transport = r.removeFromTop(28);
    closeButton.setBounds(transport.removeFromRight(72));
    transport.removeFromRight(6);
    dockButton.setBounds(transport.removeFromRight(80)); // DOCK / WINDOW (owner 2026-12-30)
    transport.removeFromRight(14);
    for (auto* b : { &startButton, &playButton, &pauseButton, &stopButton, &repeatButton, &recButton })
    {
        b->setBounds(transport.removeFromLeft(b == &startButton ? 44 : 76));
        transport.removeFromLeft(6);
    }
    videoButton.setBounds(transport.removeFromLeft(64));
    transport.removeFromLeft(6);
    editVideoButton.setBounds(transport.removeFromLeft(96));
    transport.removeFromLeft(6);
    sessionButton.setBounds(transport.removeFromLeft(112));
    transport.removeFromLeft(20);
    fitButton.setBounds(transport.removeFromRight(52));
    transport.removeFromRight(6);
    zoomInButton.setBounds(transport.removeFromRight(30));
    transport.removeFromRight(4);
    zoomOutButton.setBounds(transport.removeFromRight(30));
    transport.removeFromRight(14);
    infoArea = transport;

    // one row under the tracks (owner 2026-12-25: less dense): CLICK + its settings, the beats, the messages, ?, FILE
    auto bottom = r.removeFromBottom(26);
    r.removeFromBottom(4);
    r.removeFromTop(4);
    timeline.setBounds(r);

    // the strips left of the tracks: VOL knobs, LOAD (backing), LISTEN (INPUT 2) - in the timeline's coordinates
    removeButton.setBounds({});
    backVol.setBounds(timeline.stripCell(0, 1));
    takeVol.setBounds(timeline.stripCell(1, 1));
    input2Vol.setBounds(timeline.stripCell(2, 1));
    loadButton.setBounds(timeline.stripCell(0, 4));
    listenButton.setBounds(timeline.stripCell(2, 4));
    twoPlayersButton.setBounds(4, 0, 82, 16); // the strips' title row
    backMeter = takeMeter = input2Meter = {};
    {
        auto row = bottom;
        clickButton.setBounds(row.removeFromLeft(70));
        row.removeFromLeft(6);
        metroButton.setBounds(row.removeFromLeft(250));
        row.removeFromLeft(14);
        beatArea = row.removeFromLeft(120);
        fileButton.setBounds(row.removeFromRight(100));
        row.removeFromRight(8);
        helpButton.setBounds(row.removeFromRight(28));
        row.removeFromRight(12);
        statusArea = row;
    }
    // the metronome sheet: over the lower tracks, above its button
    metroSheet.setBounds(juce::Rectangle<int>(bottom.getX(), bottom.getY() - 92, juce::jmin(900, bottom.getWidth()), 88));
    for (auto* c : { (juce::Component*) &formatBox, (juce::Component*) &rateBox, (juce::Component*) &contentBox, (juce::Component*) &saveButton,
                     (juce::Component*) &bounceButton, (juce::Component*) &projectsButton })
        c->setBounds({});
}

void PlayerPanel::showMetroSheet(bool on)
{
    metroSheet.setVisible(on);
    if (on) metroSheet.toFront(false);
    metroButton.setToggleState(on, juce::dontSendNotification);
}

void PlayerPanel::showFileMenu()
{
    using S = PlayerRecorder::State;
    const auto st = player.getState();
    const bool canSave = saveButton.isEnabled(), canBounce = bounceButton.isEnabled();
    juce::PopupMenu m;
    m.addItem(1, "SAVE AS... (audio or video)", canSave);
    m.addItem(2, "BOUNCE (backing + take = new backing)", canBounce);
    m.addSeparator();
    m.addItem(3, "PROJECTS...", st != S::recording && st != S::pausedRec);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&fileButton), [this](int r) {
        if (r == 1) saveAsDialog();
        else if (r == 2) bounceButton.triggerClick();
        else if (r == 3) showProjects();
    });
}

void PlayerPanel::saveAsDialog()
{
    // what to save: the same choices as the old row (remembered for the next save)
    auto* w = new juce::AlertWindow("Save as", "What should the file contain?", juce::MessageBoxIconType::NoIcon, this);
    juce::StringArray formats, rates, contents;
    for (int i = 0; i < formatBox.getNumItems(); ++i) formats.add(formatBox.getItemText(i));
    for (int i = 0; i < rateBox.getNumItems(); ++i) rates.add(rateBox.getItemText(i));
    for (int i = 0; i < contentBox.getNumItems(); ++i) contents.add(contentBox.getItemText(i));
    w->addComboBox("format", formats, "Format");
    w->addComboBox("rate", rates, "Sample rate");
    w->addComboBox("content", contents, "Content");
    auto* fb = w->getComboBoxComponent("format");
    auto* rb = w->getComboBoxComponent("rate");
    auto* cb = w->getComboBoxComponent("content");
    fb->setSelectedItemIndex(formatBox.getSelectedItemIndex(), juce::dontSendNotification);
    for (int i = 0; i < formatBox.getNumItems(); ++i) fb->setItemEnabled(i + 1, formatBox.isItemEnabled(formatBox.getItemId(i)));
    rb->setSelectedItemIndex(rateBox.getSelectedItemIndex(), juce::dontSendNotification);
    cb->setSelectedItemIndex(contentBox.getSelectedItemIndex(), juce::dontSendNotification);
    auto video = [fb, rb] { rb->setEnabled(fb->getSelectedItemIndex() < PlayerRecorder::formatNames().size()); };
    fb->onChange = video;
    video();
    w->addButton("SAVE...", 1, juce::KeyPress(juce::KeyPress::returnKey));
    w->addButton("CANCEL", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    w->enterModalState(true, juce::ModalCallbackFunction::create([this, w](int result) {
        if (result != 1) return;
        formatBox.setSelectedItemIndex(w->getComboBoxComponent("format")->getSelectedItemIndex(), juce::sendNotification);
        rateBox.setSelectedItemIndex(w->getComboBoxComponent("rate")->getSelectedItemIndex(), juce::sendNotification);
        contentBox.setSelectedItemIndex(w->getComboBoxComponent("content")->getSelectedItemIndex(), juce::sendNotification);
        juce::Timer::callAfterDelay(100, [sp = juce::Component::SafePointer<PlayerPanel>(this)] { if (sp != nullptr) sp->saveAs(); });
    }), true);
}

void PlayerPanel::paint(juce::Graphics& g)
{
    g.setColour(line);
    g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(sectionBorder * 0.5f), 3.0f, sectionBorder);
    auto header = infoArea; // in the top row, after the transport buttons

    using S = PlayerRecorder::State;
    const auto st = player.getState();
    const juce::String stateText = player.isCountingIn() ? "COUNT-IN" : st == S::playing ? "PLAYING" : st == S::recording ? "RECORDING" : st == S::pausedPlay ? "PAUSED"
                                 : st == S::pausedRec ? "RECORDING PAUSED" : "STOPPED";
    g.setColour(text);
    g.setFont(Fonts::get().semibold(17.0f));
    g.drawText(clock(player.getPositionSeconds()) + "  /  " + clock(player.getLengthSeconds()), header.removeFromLeft(180), juce::Justification::centredLeft, false);
    drawLabel(g, (st == S::recording ? juce::String::charToString((juce::juce_wchar) 0x25CF) + " " : juce::String())
                     + (player.takeHasVideo() && st == S::recording ? "VIDEO " : "") + stateText,
              header, st == S::recording ? text : textDim, juce::Justification::centredLeft);

    // labels of the control rows
    g.setColour(textDim);
    g.setFont(Fonts::get().semibold(10.5f));



    // metronome: one dot per beat, the current beat lit (accent = first dot); count-in shows the beats left
    {
        static constexpr int beatsOf[] = { 2, 3, 4, 5, 6, 7, 1 };
        const int beats = beatsOf[juce::jlimit(0, 6, meterBox.getSelectedItemIndex())];
        const int cur = player.getCurrentBeat();
        const bool active = clickButton.getToggleState() || player.isCountingIn();
        auto a = beatArea.toFloat();
        const float d = 9.0f, gap = 6.0f;
        for (int b = 0; b < beats; ++b)
        {
            const juce::Rectangle<float> dot(a.getX() + (float) b * (d + gap), a.getCentreY() - d * 0.5f, d, d);
            const bool lit = active && b == cur;
            g.setColour(lit ? (b == 0 && beats > 1 ? accent : text) : line);
            if (lit) g.fillEllipse(dot); else g.drawEllipse(dot, 1.2f);
        }
        if (player.isCountingIn())
            drawLabel(g, "COUNT-IN " + juce::String(player.getCountInBeatsLeft()),
                      juce::Rectangle<int>(beatArea.getX() + (int) ((d + gap) * beats) + 4, beatArea.getY(), 90, beatArea.getHeight()),
                      accent, juce::Justification::centredLeft, 10.5f);
    }

    auto meter = [&](juce::Rectangle<int> m, float lvl) {
        g.setColour(line);
        g.drawRect(m.toFloat(), 1.0f);
        const float db = juce::Decibels::gainToDecibels(lvl, -60.0f);
        const float w = juce::jlimit(0.0f, 1.0f, (db + 60.0f) / 60.0f) * (float) (m.getWidth() - 2);
        g.setColour(textDim);
        g.fillRect((float) m.getX() + 1.0f, (float) m.getY() + 1.0f, w, (float) m.getHeight() - 2.0f);
    };
    juce::ignoreUnused(meter); // the meters are in the tracks' strips (Timeline)

    g.setColour(textFaint);
    g.setFont(Fonts::get().regular(11.5f));
    // what REC does now: the armed tracks (a correction where a track has a take already)
    juce::String armedNames;
    bool correction = false, anyCorrection = false;
    for (int t = 0; t < PlayerRecorder::kTracks; ++t)
    {
        if (!player.isArmed(t)) continue;
        armedNames << (armedNames.isEmpty() ? "" : " + ") << PlayerRecorder::trackName(t, player.isTwoPlayers());
        correction = correction || player.hasMaterial(t);
        anyCorrection = anyCorrection || player.getPunchIn(t) >= 0;
    }
    const juce::String hint = st == S::recording ? (anyCorrection ? "Recording a correction (" + armedNames + ") - REC again = punch out, Space = STOP"
                                                                  : "Recording " + armedNames + "... Space = STOP")
                            : armedNames.isEmpty() ? juce::String("Nothing is armed: switch on ARM (the circle) next to GUITAR or INPUT 2.")
                            : correction ? "REC (R / Ctrl+R) = punch in a correction (" + armedNames + ") at the playhead. Drag recording edges to move them."
                                         : "REC (R / Ctrl+R) records " + armedNames + " along with the backing track. Space = STOP.";
    // one line under the buttons' row is gone: the hint shares the status place (a message wins while it is shown)
    const juce::String st2 = player.isBusy() ? "Working... " + juce::String(juce::roundToInt(player.getProgress() * 100.0f)) + " %" : status;
    // the hint is behind "?" (owner 2026-12-25); a message is shown here while it lasts
    if (helpButton.getTooltip() != hint) helpButton.setTooltip(hint);
    g.drawFittedText(st2, statusArea, juce::Justification::centredLeft, 2, 0.75f);
}

void PlayerPanel::refresh()
{
    using S = PlayerRecorder::State;
    player.poll();
    if (player.takeReampSwitchedOffByRec())
        setStatus("REAMP off: REC records what you play now (to record the reamped sound, use PRINT).");
    {
        // the metronome's settings at a glance on the button that opens them
        const auto t = juce::String(bpmSlider.getValue(), 0) + " BPM   " + meterBox.getText() + "   " + soundBox.getText() + "   "
                       + juce::String::charToString((juce::juce_wchar) 0x25BE);
        if (metroButton.getButtonText() != t) metroButton.setButtonText(t);
    }
    {
        // the automatic line-up (was a line of its own): on OFFSET, which fine-tunes it
        const auto tip = "Recordings are lined up automatically (" + juce::String(player.getCompensationMs(), 1)
                         + " ms). OFFSET fine-tunes where they land, if your audio driver reports its latency slightly wrong";
        if (offset.getTooltip() != tip) offset.setTooltip(tip);
    }
    const auto st = player.getState();
    const bool rec = st == S::recording || st == S::pausedRec;
    playButton.setToggleState(st == S::playing, juce::dontSendNotification);
    recButton.setToggleState(rec, juce::dontSendNotification);
    bool punching = false;
    for (int t = 0; t < PlayerRecorder::kTracks; ++t) punching = punching || player.getPunchIn(t) >= 0;
    recButton.setButtonText(st == S::recording && punching ? "PUNCH OUT" : "REC");
    pauseButton.setToggleState(st == S::pausedPlay || st == S::pausedRec, juce::dontSendNotification);
    pauseButton.setButtonText(st == S::pausedPlay || st == S::pausedRec ? "CONTINUE" : "PAUSE");
    checkVideoTake(); // STOP ended the video take
    updateRefilm();
    showSaveProgress();
    if (cameraWindow != nullptr)
    {
        cameraWindow->view().setSoundChoice(contentBox.getSelectedId());
        cameraWindow->view().refresh();
    }
    if (replaceArmedAt > 0.0 && juce::Time::getMillisecondCounterHiRes() - replaceArmedAt > 3000.0) replaceArmedAt = -1.0;
    if (videoButton.getToggleState())
        recButton.setButtonText(st == S::recording || st == S::pausedRec ? "STOP REC" : replaceArmedAt > 0.0 ? "REPLACE?" : "REC");
    videoButton.setEnabled(VideoCapture::isSupported() && !videoRecording);
    editVideoButton.setEnabled(VideoCapture::isSupported() && player.takeHasVideo() && !videoRecording && !refilm.active);
    {
        const bool blinkOn = demoRecording && std::fmod((juce::Time::getMillisecondCounterHiRes() - sessionStartMs) / 500.0, 2.0) < 1.0;
        const juce::String t = demoRecording ? "STOP SESSION" : "REC SESSION";
        if (sessionButton.getButtonText() != t) sessionButton.setButtonText(t);
        sessionButton.getProperties().set("redAlways", blinkOn);
        sessionButton.setEnabled(VideoCapture::isSupported() && !videoRecording && !refilm.active);
        sessionButton.repaint();
        const bool rep = player.isRepeat() && player.hasLoop();
        if (repeatButton.getToggleState() != rep) { repeatButton.setToggleState(rep, juce::dontSendNotification); timeline.repaint(); }
    }
    const bool busy = player.isBusy();
    for (auto* b : { &saveButton, &bounceButton })
        b->setEnabled(!busy && !rec && player.hasAnyTake() && !player.isRendering());
    loadButton.setEnabled(!rec && !busy);
    removeButton.setEnabled(!rec && !busy && player.hasBacking());
    // VOL of the backing can change by UNDO / REDO (the history restores it), the tracks' VOL by opening a project
    if (!backVol.isMouseButtonDown() && std::abs(backVol.getValue() - player.getBackingGainDb()) > 0.05)
        backVol.setValue(player.getBackingGainDb(), juce::dontSendNotification);
    if (!takeVol.isMouseButtonDown() && std::abs(takeVol.getValue() - player.getTakeGainDb(0)) > 0.05)
        takeVol.setValue(player.getTakeGainDb(0), juce::dontSendNotification);
    if (!input2Vol.isMouseButtonDown() && std::abs(input2Vol.getValue() - player.getTakeGainDb(1)) > 0.05)
        input2Vol.setValue(player.getTakeGainDb(1), juce::dontSendNotification);
    projectsButton.setEnabled(!rec && !busy && !videoRecording && !refilm.active);
    if (++projectCheck >= 60 && !rec && !videoRecording) { projectCheck = 0; autosaveProject(); } // ~every 2 s
    timeline.refreshDeleteBoxes(rec);
    timeline.updateVideoLane();
    // VIDEO cuts while playing: a part cut with the sound is skipped (the camera window does it itself while it plays the take)
    if (st == S::playing && player.takeHasVideo() && !player.getVideoCuts().empty() && !refilm.active
        && !(cameraWindow != nullptr && cameraWindow->view().isPlayingTake()))
    {
        const auto& cuts = player.getVideoCuts();
        const int i = ampsurd::video::cutAt(cuts, player.videoTimeOfSong(player.getPositionSeconds()));
        if (i >= 0 && cuts[(size_t) i].withSound) player.setPositionSeconds(player.songTimeOfVideo(cuts[(size_t) i].to));
    }
    backLevel = std::max(player.getAndResetBackingPeak(), backLevel * 0.85f);
    takeLevel = std::max(player.getAndResetTakePeak(0), takeLevel * 0.85f);
    {
        // INPUT 2: its take, and the live input while it is armed (you see the mic / keyboard come in)
        const float live = player.getAndResetInput2Peak();
        input2Level = std::max({ player.getAndResetTakePeak(1), player.isArmed(1) ? live : 0.0f, input2Level * 0.85f });
    }
    if (++input2Check >= 30) // about once a second: the interface input chosen for INPUT 2 is still there
    {
        input2Check = 0;
        if (auto* sa = proc.getStandaloneAudio(); sa != nullptr && sa->input2DeviceInput) sa->input2DeviceInput();
    }
    timeline.followPlayhead();
    if (twoPlayersButton.getToggleState() != proc.isTwoPlayersOn()) twoPlayersButton.setToggleState(proc.isTwoPlayersOn(), juce::dontSendNotification);
    twoPlayersButton.setVisible(onSetTwoPlayers != nullptr);
    timeline.repaint();
    repaint();
}

void PlayerPanel::autosaveProject()
{
    const auto st = player.getState();
    if (st == PlayerRecorder::State::recording || st == PlayerRecorder::State::pausedRec || player.isEmptyProject()) return;
    auto tree = player.getProject();
    const auto xml = tree.toXmlString();
    if (xml == lastProjectXml && projectFile.existsAsFile()) return;
    const auto files = PlayerRecorder::projectFiles(tree);
    // the same project as long as it shares a recorded file with the one saved last; otherwise a new one
    bool same = false;
    for (const auto& f : files) same = same || lastProjectFiles.contains(f);
    if (projectFile == juce::File() || !same)
    {
        const auto folder = player.getRecordingsFolder().getChildFile("Projects");
        folder.createDirectory();
        projectFile = folder.getNonexistentChildFile("AMPSURD project " + juce::Time::getCurrentTime().formatted("%Y-%m-%d %H-%M-%S"), ".ampsurdproject");
    }
    // what the PROJECTS list shows
    juce::StringArray what;
    if (player.hasBacking()) what.add(player.getBackingName());
    what.add(clock(player.getLengthSeconds()));
    if (player.takeHasVideo()) what.add("VIDEO");
    tree.setProperty("title", what.joinIntoString("  -  "), nullptr);
    if (projectFile.replaceWithText(tree.toXmlString()))
    {
        lastProjectXml = xml;
        lastProjectFiles = files;
    }
}

void PlayerPanel::showProjects()
{
    autosaveProject(); // the current state first (it is in the list then)
    auto files = player.getRecordingsFolder().getChildFile("Projects").findChildFiles(juce::File::findFiles, false, "*.ampsurdproject");
    std::sort(files.begin(), files.end(), [](const juce::File& a, const juce::File& b) { return a.getLastModificationTime() > b.getLastModificationTime(); });
    juce::PopupMenu m;
    m.addItem(1, "NEW PROJECT (an empty player; Ctrl+Z goes back)", !player.isEmptyProject());
    m.addSeparator();
    if (files.isEmpty()) m.addItem(-1, "No projects yet: they are saved by themselves when you record", false, false);
    else m.addSectionHeader("OPEN A PROJECT (newest first)");
    const int shown = juce::jmin(40, files.size());
    for (int i = 0; i < shown; ++i)
    {
        juce::String title;
        if (auto xml = juce::parseXML(files[i])) title = xml->getStringAttribute("title");
        const auto when = files[i].getLastModificationTime().formatted("%d %b %Y  %H:%M");
        m.addItem(100 + i, when + (title.isNotEmpty() ? "   " + title : juce::String()), true, files[i] == projectFile);
    }
    if (files.size() > shown) m.addItem(-1, juce::String(files.size() - shown) + " older projects: Documents / AMPSURD / Recordings / Projects", false, false);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&projectsButton),
                    [sp = juce::Component::SafePointer<PlayerPanel>(this), files](int r) {
                        if (sp == nullptr || r <= 0) return;
                        if (r == 1)
                        {
                            if (sp->cameraWindow != nullptr) sp->cameraWindow->view().stopPlayback();
                            sp->autosaveProject();
                            sp->player.newProject(); // (the next recording shares no file with it: a new project file)
                            sp->savedTakeVideo = juce::File();
                            sp->setStatus("New project: the player is empty (the last one is kept in PROJECTS; Ctrl+Z goes back).");
                            return;
                        }
                        if (r >= 100 && r - 100 < files.size()) sp->openProjectFile(files[r - 100]);
                    });
}

void PlayerPanel::openProjectFile(const juce::File& f)
{
    auto xml = juce::parseXML(f);
    const auto tree = xml != nullptr ? juce::ValueTree::fromXml(*xml) : juce::ValueTree();
    if (!tree.isValid()) { setStatus("This project cannot be read: " + f.getFileName()); return; }
    if (cameraWindow != nullptr) cameraWindow->view().stopPlayback();
    autosaveProject(); // the one open now stays as it is
    const auto err = player.openProject(tree);
    if (err == "This is not an AMPSURD project." || err == "Not while recording.") { setStatus(err); return; }
    projectFile = f;
    lastProjectFiles = PlayerRecorder::projectFiles(tree);
    lastProjectXml.clear(); // saved again in its current form
    savedTakeVideo = juce::File();
    timeline.fit();
    const auto title = tree.getProperty("title").toString();
    setStatus("Project opened" + (title.isNotEmpty() ? " (" + title + ")" : juce::String()) + (err.isNotEmpty() ? ". " + err : juce::String(".")) + " Ctrl+Z goes back.");
    proc.getEventLog().add("Player", "Project opened: " + f.getFileName() + (err.isNotEmpty() ? " - " + err : juce::String()));
}

void PlayerPanel::loadBacking()
{
    chooser = std::make_unique<juce::FileChooser>("Load a backing track", juce::File::getSpecialLocation(juce::File::userMusicDirectory),
                                                  "*.wav;*.flac;*.mp3;*.ogg;*.aif;*.aiff");
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this](const juce::FileChooser& fc) {
        const auto f = fc.getResult();
        if (!f.existsAsFile()) return;
        const auto err = player.loadBackingAsStep(f);
        setStatus(err.isEmpty() ? "Backing track loaded." : err);
    });
}

PlayerPanel::~PlayerPanel()
{
    if (videoRecording) finishVideoTake();
    if (refilm.active) finishRefilm();
    player.onDiskProblem = nullptr; // (the player lives on in the processor)
    player.onPrinted = nullptr;
    autosaveProject(); // (the latest state, when AMPSURD closes)
    cameraWindow.reset();
    camera.close();
    camera2.close();
}

void PlayerPanel::setVideo(bool on)
{
    if (!on && demoRecording) finishDemoVideo(); // closing the camera window ends (and saves) a session recording
    videoButton.setToggleState(on, juce::dontSendNotification);
    replaceArmedAt = -1.0;
    if (on)
    {
        if (cameraWindow == nullptr)
            cameraWindow = std::make_unique<CameraWindow>(camera, screenCap, player, [this] {
                juce::MessageManager::callAsync([sp = juce::Component::SafePointer<PlayerPanel>(this)] {
                    if (sp == nullptr) return;
                    if (!sp->videoRecording) { sp->setVideo(false); return; }
                    // closing the window during a take (owner 2026-11-29): the take is stopped and saved; the camera
                    // stays on a moment longer so it finishes its file, then the window closes
                    sp->proc.getEventLog().add("Video", "Camera window closed during a video take: the take is stopped and saved");
                    sp->recordPressed(true);
                    juce::Timer::callAfterDelay(3000, [sp] {
                        if (sp != nullptr && !sp->videoRecording && sp->videoButton.getToggleState()) sp->setVideo(false);
                    });
                });
            });
        auto& v = cameraWindow->view();
        v.setSecondCamera(&camera2);
        v.onRec = [this] { recordPressed(true); };
        v.onArm = [this](int t) { armPressed(t); };
        v.onListen = [this] { setInput2Listen(!player.isInput2Listen()); };
        v.onKey = [this](const juce::KeyPress& k) { return onKey && onKey(k); };
        v.onBoxMovedAfterTake = [this](juce::Rectangle<float> r) {
            // the box moved after the take: the take's box is there for its whole length (shown / hidden times stay)
            auto ov = player.getTakeScreen();
            if (!player.takeHasVideo() || ov.file == juce::File()) return;
            const double aspect = cameraWindow != nullptr ? cameraWindow->view().previewAspect() : 0.0;
            for (auto& k : ov.keys) { k.rect = r; k.aspect = aspect; }
            player.setTakeScreen(ov);
            setStatus("The screen box moved. SAVE AS... with MP4 VIDEO saves the take again with the box there.");
        };
        v.onSoundChoice = [this](int id) { contentBox.setSelectedId(id, juce::sendNotificationSync); };
        v.onShowFile = [this] { if (lastSavedVideo.existsAsFile()) lastSavedVideo.revealToUser(); };
        v.hasSavedFile = [this] { return lastSavedVideo.existsAsFile(); };
        v.replaceArmed = [this] { return replaceArmedAt > 0.0 && juce::Time::getMillisecondCounterHiRes() - replaceArmedAt < 3000.0; };
        v.setSoundChoice(contentBox.getSelectedId());
        // the video editor (EDIT tab, owner 2026-12-05)
        v.onEditRefilm = [this](double a, double b, bool ws) { startRefilm(a, b, ws); return refilm.active; };
        v.onEditAddVideo = [this](double a, double b) { addVideo(a, b); };
        v.onEditSave = [this] {
            if (player.isBusy() || videoMixing) { setStatus("Still saving - SAVE MP4 works again in a moment."); return; }
            saveVideo();
        };
        v.onUndo = [this] { proc.undo(); };
        v.onRedo = [this] { proc.redo(); };
        v.canUndo = [this] { return proc.canUndo(); };
        v.canRedo = [this] { return proc.canRedo(); };
        v.canSave = [this] { return player.takeHasVideo() && !videoRecording && !refilm.active && !player.isBusy() && !videoMixing; };
        cameraWindow->toFront(true);
        v.setWantsKeyboardFocus(true);
        v.grabKeyboardFocus(); // R / Ctrl+R / Space work in the camera window too
        setStatus("VIDEO on: press REC in the camera window (or in the player) - picture from the camera, sound from AMPSURD.");
    }
    else
    {
        if (videoRecording) { player.stop(); finishVideoTake(); }
        if (refilm.active) { player.stop(); finishRefilm(); }
        cameraWindow.reset();
        camera.close();
        camera2.close();
        screenCap.close();
        setStatus("VIDEO off.");
    }
}

void PlayerPanel::setStatus(const juce::String& s)
{
    status = s;
    repaint();
    if (cameraWindow != nullptr) cameraWindow->view().setStatus(s);
}

void PlayerPanel::startVideoTake()
{
    using S = PlayerRecorder::State;
    if (player.isBusy() || videoMixing) { setStatus("Still saving - REC works again in a moment."); return; }
    // a video take is one continuous take from the playhead (owner 2026-11-12: anywhere in the song, not only
    // from the start); while playing: from where the song is now
    // free disk space (owner 2026-12-24: a full disk must never end a take unnoticed): too little = no take; little =
    // a warning with about how many minutes fit (camera + screen + sound, and room to save the video afterwards)
    juce::String spaceNote;
    {
        const auto takes = player.getRecordingsFolder().getChildFile("Takes");
        takes.createDirectory();
        const juce::int64 freeB = takes.getBytesFreeOnVolume();
        const double mbPerMin = (45.0 + (screenCap.isOpen() ? 60.0 : 0.0) + (camera2.isOpen() ? 45.0 : 0.0) + 35.0) * 2.0;
        const double freeMb = (double) freeB / 1048576.0, minutes = freeMb / mbPerMin;
        if (freeB > 0 && freeMb < 300.0)
        {
            setStatus("Not enough free disk space for a video take (" + juce::String(juce::roundToInt(freeMb)) + " MB free). Free some space and press REC again.");
            if (cameraWindow != nullptr) cameraWindow->view().showNotice("NOT ENOUGH DISK SPACE FOR A VIDEO TAKE", 8.0, false);
            proc.getEventLog().add("Video", "REC refused: " + juce::String(juce::roundToInt(freeMb)) + " MB free on the disk");
            return;
        }
        if (freeB > 0 && freeMb < 2048.0)
        {
            spaceNote = "Only " + juce::String(freeMb / 1024.0, 1) + " GB free on the disk - room for about " + juce::String(juce::jmax(1, (int) minutes))
                        + " minutes of video (saving needs room too). ";
            proc.getEventLog().add("Video", spaceNote.trim());
            if (cameraWindow != nullptr) cameraWindow->view().showNotice("LITTLE DISK SPACE - ABOUT " + juce::String(juce::jmax(1, (int) minutes)) + " MINUTES OF VIDEO", 8.0, false);
        }
    }
    const double at = player.getPositionSeconds();
    if (player.getState() != S::stopped) player.stop();
    player.renderNow(); // a take that was just cleared must really be gone, or REC would punch into it
    player.setPositionSeconds(at);
    const auto err = camera.startRecording(player.getRecordingsFolder().getChildFile("Takes"));
    if (err.isNotEmpty()) { setStatus(err); return; }
    videoRecording = true;
    if (camera2.isOpen())
    {
        const auto e2 = camera2.startRecording(player.getRecordingsFolder().getChildFile("Takes"));
        proc.getEventLog().add("Video", e2.isEmpty() ? juce::String("CAMERA 2 records with the take") : "CAMERA 2 could not record: " + e2);
    }
    if (videoActivity < 0)
        videoActivity = proc.getEventLog().beginActivity(screenCap.isOpen() ? "a video take (camera + screen recording; if it pops: ECO on some amps or buffer 1024 while filming)"
                                                                            : "a video take (camera recording; if it pops: ECO on some amps or buffer 1024 while filming)");
    screenProblem.clear();
    // SCREEN BOX: the chosen screen is recorded too (the box can be shown / hidden / moved during the take)
    juce::String screenErr;
    if (screenCap.isOpen()) screenErr = screenCap.startRecording(player.getRecordingsFolder().getChildFile("Takes"));
    if (cameraWindow != nullptr)
    {
        cameraWindow->view().beginTakeKeys();
        if (videoSavesRunning > 0) cameraWindow->view().showNotice({}, 0.0); // "SAVING THE VIDEO..." of the last take: it goes on quietly
    }
    player.record();
    if (player.getState() != S::recording) { finishVideoTake(); setStatus("The recording could not start."); return; }
    setStatus(spaceNote + (screenErr.isNotEmpty() ? "Recording a video take - but the screen: " + screenErr
                                                   : juce::String("Recording a video take... press STOP (or REC, or Space) when you are done.")));
}

void PlayerPanel::recordPressed(bool fromCameraWindow)
{
    // REC in the camera window and in the player do the same since 2026-11-12
    using S = PlayerRecorder::State;
    if (refilm.active) { player.stop(); finishRefilm(); return; } // RE-FILM: REC / STOP ends it
    if (videoButton.getToggleState() || videoRecording)
    {
        const auto st0 = player.getState();
        proc.getEventLog().add("Video", juce::String(fromCameraWindow ? "REC / STOP pressed in the camera window" : "REC / STOP pressed in the player")
                                            + " - " + (videoRecording ? "a video take is recording (" + juce::String((int) player.getPositionSeconds() / 60) + ":"
                                                                            + juce::String((int) player.getPositionSeconds() % 60).paddedLeft('0', 2) + ")"
                                                                      : juce::String("no video take running"))
                                            + (st0 == S::recording || st0 == S::pausedRec ? "" : ", the player is not recording"));
        // a running video take always stops at once - nothing (saving, bouncing...) may hold that up (owner
        // 2026-11-29: after a long take STOP did not react)
        if (videoRecording)
        {
            if (cameraWindow != nullptr) cameraWindow->view().stopPlayback();
            if (st0 == S::recording || st0 == S::pausedRec || st0 == S::playing || st0 == S::pausedPlay) player.stop();
            finishVideoTake();
            return;
        }
    }
    if (player.isBusy())
    {
        setStatus("Still saving / bouncing (" + juce::String(juce::roundToInt(player.getProgress() * 100.0f)) + " %) - REC works again when it is done.");
        return;
    }
    // SESSION RECORDING holds the camera / screen (owner 2027-01-02): REC records and overdubs audio as usual while it
    // runs (takes, punch-ins, silence over a part) - the session films it all; no video take meanwhile
    const bool videoTakes = videoButton.getToggleState() && !demoRecording;
    const auto st = player.getState();
    if (!player.anyArmed() && st != S::recording && st != S::pausedRec)
    {
        setStatus("Nothing is armed: switch on ARM (the circle) next to GUITAR or INPUT 2, then REC.");
        return;
    }
    if (player.isArmed(1) && !player.isInput2Available() && st != S::recording && st != S::pausedRec)
    {
        setStatus("INPUT 2 is armed, but no input is chosen for it: click INPUT 2 (left of its track).");
        return;
    }
    // the armed tracks with something recorded (a video take replaces them)
    bool armedMaterial = false;
    int armedCount = 0, lastArmed = 0;
    for (int t = 0; t < PlayerRecorder::kTracks; ++t)
        if (player.isArmed(t)) { ++armedCount; lastArmed = t; armedMaterial = armedMaterial || player.hasMaterial(t); }
    auto clearArmed = [&] { player.clearTake(armedCount > 1 ? -1 : lastArmed); };
    // a correction on a video take (owner 2026-12-02): playing it (or VIDEO off), REC punches in like on an audio take -
    // the picture stays as it was, only the sound changes; the video is saved again once the player stops
    const bool correctingVideo = player.takeHasVideo() && !videoRecording && (st != S::stopped || !videoTakes);
    if (videoTakes && !correctingVideo)
    {
        if (cameraWindow != nullptr) cameraWindow->view().stopPlayback();
        if (st == S::recording || st == S::pausedRec) { player.stop(); return; } // (an audio pass while VIDEO is on)
        if (!camera.isOpen()) { setStatus("VIDEO: no camera is open - see the camera window."); return; }
        if (videoMixing)
        {
            setStatus("Preparing the sound of the last video - REC works again in a few seconds.");
            return;
        }
        // saved, or its MP4 is being made right now (from a copy of the sound): nothing is lost by a new take
        const bool saved = player.takeHasVideo()
                           && (player.getTakeVideo() == savedTakeVideo || videosBeingSaved.contains(player.getTakeVideo()));
        if (saved)
        {
            // this take is saved as an MP4 already: nothing is lost, so a new take starts right away (owner 2026-10-24)
            replaceArmedAt = -1.0;
            clearArmed();
            startVideoTake();
            if (videoRecording)
                setStatus(videoSavesRunning > 0
                              ? juce::String("Recording a new video take - the previous one is still being saved in the background. STOP (or REC) ends it.")
                              : "Recording a new video take - the previous one is saved"
                                    + (lastSavedVideo.existsAsFile() ? " as " + lastSavedVideo.getFileName() : juce::String()) + ". STOP (or REC) ends it.");
            return;
        }
        if (armedMaterial)
        {
            // an audio take, or a video take whose MP4 could not be saved: it would be lost (UNDO only)
            const double now = juce::Time::getMillisecondCounterHiRes();
            if (!(replaceArmedAt > 0.0 && now - replaceArmedAt < 3000.0))
            {
                replaceArmedAt = now;
                setStatus("The take is not saved yet: press REC again within 3 s to replace it with a new video take (UNDO brings the old one back).");
                return;
            }
            replaceArmedAt = -1.0;
            clearArmed();
        }
        startVideoTake();
        return;
    }
    const bool punchIn = correctingVideo && st != S::recording && st != S::pausedRec;
    player.record();
    if (punchIn && (player.getState() == S::recording || player.getState() == S::pausedRec))
    {
        videoCorrectionPending = true;
        savedTakeVideo = juce::File(); // the corrected sound is not in any MP4 yet: a new take must not throw it away unasked
        proc.getEventLog().add("Video", "Correction punched in on the video take at " + juce::String((int) player.getPositionSeconds() / 60) + ":"
                                            + juce::String((int) player.getPositionSeconds() % 60).paddedLeft('0', 2));
        setStatus("Recording a correction on the video take - REC again = punch out. When you STOP, the video is saved again "
                  "with the corrected sound (as a new file; the earlier video stays).");
    }
}

void PlayerPanel::twoPlayersChanged(bool on)
{
    player.setTwoPlayers(on && player.isInput2Available()); // (the audio sets it too) - the labels change now
    timeline.repaint();
    repaint();
    if (!on)
    {
        setStatus("TWO PLAYERS off: one guitar through all amps; INPUT 2 records its input as it comes in again.");
        return;
    }
    if (!player.isInput2Available())
    {
        setStatus("TWO PLAYERS: choose the input player 2 plugs into.");
        chooseInput2(true);
        return;
    }
    player.setArmed(1, true);
    setStatus("TWO PLAYERS on: player 2 plays into " + input2Name() + " through the amps marked P2; PLAYER 1 and PLAYER 2 are recorded on their own tracks.");
}

void PlayerPanel::setInput2Listen(bool on)
{
    player.setInput2Listen(on);
    listenButton.setButtonText(on ? "LISTEN" : "MUTED");
    listenButton.setToggleState(on, juce::dontSendNotification);
    juce::PropertiesFile::Options o;
    o.applicationName = "AMPSURD"; o.filenameSuffix = ".settings"; o.osxLibrarySubFolder = "Application Support";
    juce::PropertiesFile f(o);
    if (f.getBoolValue("input2Listen", true) != on) { f.setValue("input2Listen", on); f.saveIfNeeded(); }
    if (isShowing())
        setStatus(on ? juce::String("INPUT 2 LISTEN: you hear INPUT 2 while it is armed.")
                     : juce::String("INPUT 2 MUTED: not on the speakers (no feedback from a microphone) - still recorded when armed."));
}

void PlayerPanel::armPressed(int t)
{
    using S = PlayerRecorder::State;
    const auto st = player.getState();
    const bool on = !player.isArmed(t);
    if (t == 1 && on && !player.isInput2Available()) { chooseInput2(true); return; } // first: which input
    if (st == S::recording || st == S::pausedRec)
    {
        // while recording: this track alone starts / stops recording now (owner 2026-11-12)
        const auto name = PlayerRecorder::trackName(t, player.isTwoPlayers());
        if (!player.setArmed(t, on)) { setStatus(name + " could not start recording (the Takes folder is not writable?)."); return; }
        setStatus(on ? name + " records from here on." : name + " stopped recording here - the other track goes on.");
        timeline.repaint();
        return;
    }
    player.setArmed(t, on);
    if (t == 1)
        setStatus(on ? "INPUT 2 armed (" + input2Name() + "): " + (player.isInput2Listen() ? "you hear it now, " : "MUTED - not heard, ") + "REC records it"
                           + (player.isArmed(0) ? juce::String(" together with the guitar.") : juce::String(" alone (GUITAR is not armed)."))
                     : juce::String("INPUT 2 is not armed: not recorded, not heard."));
    else
        setStatus(on ? juce::String("GUITAR armed: REC records it.")
                     : juce::String("GUITAR is not armed: REC records only INPUT 2 - your guitar take plays along."));
    timeline.repaint();
}

juce::String PlayerPanel::input2Name() const
{
    if (!player.isInput2Available()) return {};
    if (auto* sa = proc.getStandaloneAudio(); sa != nullptr && sa->input2DeviceInput)
    {
        const int i = sa->input2DeviceInput();
        const auto names = sa->inputNames();
        if (i >= 0 && i < names.size()) return names[i];
    }
    return "input " + juce::String(2 - proc.getGuitarInput()); // no device names (tests)
}

juce::String PlayerPanel::guitarInputName() const
{
    if (auto* sa = proc.getStandaloneAudio(); sa != nullptr && sa->guitarDeviceInput)
    {
        const int i = sa->guitarDeviceInput();
        const auto names = sa->inputNames();
        if (i >= 0 && i < names.size()) return names[i];
    }
    return "input " + juce::String(proc.getGuitarInput() + 1);
}

void PlayerPanel::chooseGuitarInput()
{
    auto* sa = proc.getStandaloneAudio();
    if (sa == nullptr || !sa->setGuitarDeviceInput)
    {
        setStatus("The guitar input is chosen in your DAW (the track's input).");
        return;
    }
    const auto names = sa->inputNames();
    const int cur = sa->guitarDeviceInput(), in2 = player.isInput2Available() && sa->input2DeviceInput ? sa->input2DeviceInput() : -1;
    juce::PopupMenu m;
    m.addSectionHeader(player.isTwoPlayers() ? "PLAYER 1 plays into:" : "The guitar is on:");
    for (int i = 0; i < names.size() && i < 64; ++i)
        m.addItem(10 + i, names[i] + (i == in2 ? (player.isTwoPlayers() ? "  (player 2)" : "  (INPUT 2)") : ""), i != in2, i == cur);
    if (names.isEmpty()) m.addItem(1, "No inputs (audio settings)", false, false);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&timeline), [sp = juce::Component::SafePointer<PlayerPanel>(this)](int r) {
        if (sp == nullptr || r < 10) return;
        if (auto* a = sp->proc.getStandaloneAudio(); a != nullptr && a->setGuitarDeviceInput) a->setGuitarDeviceInput(r - 10);
        sp->setStatus((sp->player.isTwoPlayers() ? "PLAYER 1 = " : "Guitar = ") + sp->guitarInputName() + ".");
        sp->timeline.repaint();
    });
}

void PlayerPanel::chooseInput2(bool armAfter)
{
    auto* sa = proc.getStandaloneAudio();
    if (sa == nullptr || !sa->setInput2DeviceInput)
    {
        setStatus("INPUT 2 can be chosen in the AMPSURD app (with an audio interface).");
        return;
    }
    const auto names = sa->inputNames();
    const int guitar = sa->guitarDeviceInput(), cur = sa->input2DeviceInput();
    juce::PopupMenu m;
    m.addSectionHeader("INPUT 2 records (a mic, a keyboard...):");
    for (int i = 0; i < names.size() && i < 64; ++i)
        m.addItem(10 + i, names[i] + (i == guitar ? (player.isTwoPlayers() ? "  (player 1)" : "  (guitar)") : ""), i != guitar, i == cur);
    if (names.size() < 2) m.addItem(1, "Your interface has only one input", false, false);
    m.addSeparator();
    m.addItem(2, "None (INPUT 2 off)", true, cur < 0);
    m.addSeparator();
    m.addItem(3, "TWO PLAYERS: a second guitarist here, through the amps marked P2", onSetTwoPlayers != nullptr, proc.isTwoPlayersOn());
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&timeline),
                    [sp = juce::Component::SafePointer<PlayerPanel>(this), armAfter](int r) {
        if (sp == nullptr || r == 0) return;
        auto* a = sp->proc.getStandaloneAudio();
        if (a == nullptr) return;
        if (r == 3)
        {
            if (sp->onSetTwoPlayers) sp->onSetTwoPlayers(!sp->proc.isTwoPlayersOn());
            return;
        }
        if (r == 2)
        {
            a->setInput2DeviceInput(-1);
            sp->player.setArmed(1, false);
            sp->setStatus("INPUT 2 off.");
        }
        else if (r >= 10)
        {
            a->setInput2DeviceInput(r - 10);
            if (!sp->player.isInput2Available()) { sp->setStatus("This input could not be opened next to the guitar input."); return; }
            if (armAfter) sp->player.setArmed(1, true);
            sp->setStatus("INPUT 2 = " + sp->input2Name() + (sp->player.isArmed(1) ? ". Armed: you hear it, REC records it." : ". Switch on its ARM to hear and record it."));
        }
        sp->timeline.repaint();
    });
}

void PlayerPanel::checkVideoTake()
{
    using S = PlayerRecorder::State;
    const auto st = player.getState();
    // a correction was recorded on a video take: once the player is stopped and the corrected sound is ready, the video
    // is saved again as a new MP4 (the earlier one stays) - owner 2026-12-02
    if (videoCorrectionPending)
    {
        if (!player.takeHasVideo() || videoRecording)
            videoCorrectionPending = false; // the take was deleted / replaced
        else if (st == S::stopped && !player.isRendering() && !player.isBusy() && !videoMixing
                 && !videosBeingSaved.contains(player.getTakeVideo()))
        {
            videoCorrectionPending = false;
            proc.getEventLog().add("Video", "The video take was corrected - saving it again with the corrected sound");
            saveVideo();
        }
    }
    if (videoRecording && st != S::recording && st != S::pausedRec)
    {
        proc.getEventLog().add("Video", "The player stopped recording - the video take is finished and saved");
        finishVideoTake();
    }
}

void PlayerPanel::showSaveProgress()
{
    const float p = videoSaveProgress();
    const int pct = p < -1.5f ? -2 : p < 0.0f ? -1 : juce::jlimit(0, 99, (int) (p * 100.0f));
    if (pct == shownSaveProgress) return;
    shownSaveProgress = pct;
    if (pct < -1 || videoRecording) return; // nothing being saved, or a new take is shown
    const juce::String t = pct < 0 ? juce::String("SAVING THE VIDEO... preparing the sound")
                                   : "SAVING THE VIDEO... " + juce::String(pct) + " %";
    if (cameraWindow != nullptr) cameraWindow->view().showNotice(t, 600.0);
    setStatus(t.substring(0, 1) + t.substring(1).toLowerCase() + " - keep AMPSURD open until it says saved.");
}

void PlayerPanel::backgroundTick()
{
    player.poll();
    checkVideoTake();
    updateRefilm();
    showSaveProgress();
    if (cameraWindow != nullptr) cameraWindow->view().refresh(); // REC / STOP text, blinking sign, title also with the panel closed
}

void PlayerPanel::endVideoTakeForQuit()
{
    if (demoRecording) finishDemoVideo();
    if (videoCorrectionPending && !videoRecording) { player.stop(); return; } // a corrected video take: stop, it is saved, then AMPSURD quits
    if (!videoRecording) return;
    player.stop();
    finishVideoTake();
}

void PlayerPanel::startDemoVideo()
{
    if (videoRecording || refilm.active) { setStatus("A video take is recording - stop it first."); return; }
    if (!camera.isOpen() && !screenCap.isOpen())
    {
        setVideo(true);
        setStatus("REC SESSION: choose a SCREEN (and / or a camera) in the camera window, then press REC SESSION again.");
        return;
    }
    if (videoMixing) { setStatus("Preparing the sound of the last video - try again in a few seconds."); return; }
    const auto takes = player.getRecordingsFolder().getChildFile("Takes");
    takes.createDirectory();
    if (const auto freeB = takes.getBytesFreeOnVolume(); freeB > 0 && freeB < (juce::int64) 300 * 1048576)
    {
        setStatus("Not enough free disk space for a session recording. Free some space and try again.");
        return;
    }
    const auto stamp = juce::Time::getCurrentTime().formatted("%Y-%m-%d %H-%M-%S");
    juce::String err;
    if (camera.isOpen()) err = camera.startRecording(takes);
    if (err.isNotEmpty()) { setStatus(err); return; }
    juce::String screenErr;
    if (screenCap.isOpen()) screenErr = screenCap.startRecording(takes);
    if (!camera.isRecording() && !screenCap.isRecording())
    {
        setStatus("The session could not start: " + (screenErr.isNotEmpty() ? screenErr : juce::String("neither the camera nor the screen records.")));
        return;
    }
    const auto se = player.startDemoSound(takes.getNonexistentChildFile("Session sound " + stamp, ".wav"));
    if (se.isNotEmpty())
    {
        juce::File f, sf;
        if (camera.isRecording()) camera.stopRecording(f);
        if (screenCap.isRecording()) screenCap.stopRecording(sf);
        f.deleteFile();
        sf.deleteFile();
        setStatus(se);
        return;
    }
    demoRecording = true;
    sessionStartMs = juce::Time::getMillisecondCounterHiRes();
    if (videoActivity < 0) videoActivity = proc.getEventLog().beginActivity("a session recording (screen / camera + AMPSURD's sound)");
    if (cameraWindow != nullptr) cameraWindow->view().beginTakeKeys();
    proc.getEventLog().add("Video", "Session recording started (" + juce::String(camera.isRecording() ? "camera" : "") + (camera.isRecording() && screenCap.isRecording() ? " + " : "")
                                        + (screenCap.isRecording() ? "screen" : "") + ")");
    setStatus((screenErr.isNotEmpty() ? "Screen: " + screenErr + " - " : juce::String())
              + "RECORDING THE SESSION: everything you hear and do is recorded (PLAY, REAMP, jumps, tone changes) - your tracks stay as they are. STOP SESSION ends it.");
    refresh();
}

void PlayerPanel::finishDemoVideo()
{
    if (!demoRecording) return;
    demoRecording = false;
    if (videoActivity >= 0) { proc.getEventLog().endActivity(videoActivity); videoActivity = -1; }
    juce::File f, sf;
    const bool hadCamera = camera.isRecording();
    auto firstFrame = hadCamera ? camera.stopRecording(f) : (juce::int64) 0;
    const auto screenFirst = screenCap.isRecording() ? screenCap.stopRecording(sf) : (juce::int64) 0;
    const auto stopMs = juce::Time::currentTimeMillis();
    const auto sound = player.stopDemoSound();
    auto* log = &proc.getEventLog();
    refresh();
    // no camera: the screen recording is the picture
    const bool screenOnly = (f == juce::File() || firstFrame <= 0) && sf.existsAsFile() && screenFirst > 0;
    if (screenOnly) { f = sf; firstFrame = screenFirst; }
    if (f == juce::File() || firstFrame <= 0 || sound.samples <= 0 || sound.firstSampleWallMs <= 0)
    {
        setStatus("The session recording could not be saved: " + juce::String(f == juce::File() ? "no picture was recorded." : "no sound was recorded."));
        log->add("Video", "Session recording not saved (picture: " + f.getFileName() + ", sound samples: " + juce::String(sound.samples) + ")");
        return;
    }
    // the screen box, in camera video time (the same as for a take)
    ampsurd::screen::Overlay ov;
    if (hadCamera && !screenOnly)
        for (const auto& p : camera.getRecordedParts())
            if (p.file != f && p.firstFrameMs > firstFrame) ov.cameraParts.push_back({ p.file, (double) (p.firstFrameMs - firstFrame) / 1000.0 });
    if (!screenOnly && sf.existsAsFile() && screenFirst > 0 && cameraWindow != nullptr)
    {
        ov.file = sf;
        ov.offsetSeconds = (double) (screenFirst - firstFrame) / 1000.0;
        ov.previewAspect = cameraWindow->view().previewAspect();
        for (const auto& k : cameraWindow->view().takeKeys())
        {
            auto key = k.key;
            key.t = (double) (k.epochMs - firstFrame) / 1000.0;
            ov.keys.push_back(key);
        }
    }
    const double sr = player.getSampleRate();
    // the interface's clock against the computer's (the pictures' times): measured over the session like a take
    // (owner 2026-12-24: -208 ppm = 125 ms in 10 minutes), used from 60 s on within 500 ppm
    {
        const double wallS = (double) (stopMs - sound.firstSampleWallMs) / 1000.0, audioS = (double) sound.samples / sr;
        const double rate = wallS > 0.0 ? audioS / wallS : 1.0;
        if (wallS >= 60.0 && std::abs(rate - 1.0) < 0.0005)
        {
            ov.clockRate = rate; // the pictures' own times (computer clock) in camera video time, as finishVideoTake does
            ov.offsetSeconds *= rate;
            for (auto& k : ov.keys) k.t *= rate;
            for (auto& p : ov.cameraParts) p.start *= rate;
        }
        log->add("Video", "Session clocks (audio interface vs computer): " + juce::String((rate - 1.0) * 1.0e6, 0) + " ppm over " + juce::String(wallS, 0)
                              + " s" + (juce::exactlyEqual(ov.clockRate, 1.0) ? juce::String(" (not used)") : juce::String(" (corrected)")));
    }
    const double lead = player.demoAudioLeadSeconds(sound.firstSampleWallMs, firstFrame);
    const double seconds = (double) sound.samples / sr + std::max(0.0, lead);
    auto folder = player.getRecordingsFolder();
    const auto out = folder.getNonexistentChildFile("AMPSURD session " + juce::Time::getCurrentTime().formatted("%Y-%m-%d %H-%M-%S"), ".mp4");
    log->add("Video", "Saving the session recording " + out.getFileName() + " (" + juce::String(seconds, 1) + " s, sound " + sound.file.getFileName()
                          + ", lead " + juce::String(lead, 3) + " s" + (ov.file.existsAsFile() ? ", with the screen recording" : "") + ")");
    videoMixing = true;
    ++videoSavesRunning;
    auto prog = std::make_shared<std::atomic<float>>(0.0f);
    saveProgress = prog;
    shownSaveProgress = -2;
    if (cameraWindow != nullptr) cameraWindow->view().showNotice("SAVING THE SESSION RECORDING...", 600.0);
    setStatus("Saving the session recording " + out.getFileName() + "...");
    juce::Thread::launch(juce::Thread::Priority::low, [sp = juce::Component::SafePointer<PlayerPanel>(this), video = f, wav = sound.file, ov, sr, lead, out, prog, log, seconds] {
        juce::String e;
        juce::AudioBuffer<float> mix;
        {
            juce::AudioFormatManager fm;
            fm.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> r(fm.createReaderFor(wav));
            if (r == nullptr || r->lengthInSamples <= 0) e = "the session sound could not be read";
            else
            {
                mix.setSize(2, (int) r->lengthInSamples);
                r->read(&mix, 0, (int) r->lengthInSamples, 0, true, true);
            }
        }
        juce::MessageManager::callAsync([sp] { if (sp != nullptr) sp->videoMixing = false; });
        if (e.isEmpty())
            e = muxVideoToMp4(video, mix, sr, lead, out, [prog](float p) { prog->store(p); }, &ov,
                              nullptr, seconds);
        const bool ok = e.isEmpty() && out.existsAsFile();
        log->add("Video", ok ? "Saved the session recording " + out.getFileName() + " (" + juce::String(out.getSize() / (1024 * 1024)) + " MB)"
                             : "Saving the session recording FAILED: " + (e.isNotEmpty() ? e : juce::String("no file was written")));
        juce::MessageManager::callAsync([sp, ok, e, out] {
            if (sp == nullptr) return;
            sp->videoSavesRunning = std::max(0, sp->videoSavesRunning - 1);
            sp->shownSaveProgress = -2;
            if (ok) sp->lastSavedVideo = out;
            if (sp->cameraWindow != nullptr)
            {
                sp->cameraWindow->view().refreshVideoList();
                sp->cameraWindow->view().showNotice(ok ? juce::String::charToString((juce::juce_wchar) 0x2713) + "  SESSION SAVED: " + out.getFileNameWithoutExtension()
                                                       : juce::String("THE SESSION COULD NOT BE SAVED - the status line says why"), ok ? 6.0 : 20.0, ok);
            }
            if (!sp->videoRecording)
                sp->setStatus(ok ? "Session saved: " + out.getFileName() + " (in Recordings; your tracks are unchanged)."
                                 : "The session recording could not be saved: " + (e.isNotEmpty() ? e : juce::String("no file was written")));
        });
    });
}

void PlayerPanel::finishVideoTake()
{
    videoRecording = false;
    if (videoActivity >= 0) { proc.getEventLog().endActivity(videoActivity); videoActivity = -1; }
    juce::File f, sf, f2;
    const auto firstFrame = camera.stopRecording(f);
    const auto firstFrame2 = camera2.isRecording() ? camera2.stopRecording(f2) : (juce::int64) 0;
    const bool screenWasRecording = screenCap.isRecording();
    const auto screenFirst = screenCap.stopRecording(sf);
    if (f == juce::File())
    {
        setStatus("VIDEO: the camera was not recording - no video for this take.");
        return;
    }
    player.attachVideo(f, firstFrame);
    // the sound's clock against the computer's during the take: the camera and screen times (computer clock) are
    // turned into camera video time (the sound's clock) with it, so long takes stay in sync (owner 2026-12-24)
    juce::String clockWhy;
    const double clockRate = player.measuredClockRate(&clockWhy);
    proc.getEventLog().add("Video", "Clocks (audio interface vs computer): " + clockWhy);
    auto onSoundClock = [clockRate](double computerSeconds) { return computerSeconds * clockRate; };
    // CAMERA 2 (phase 3): its file is another picture of the take, from its own first picture on
    if (f2 != juce::File())
    {
        if (firstFrame2 > 0 && firstFrame > 0)
        {
            const ampsurd::video::Angle a { f2, onSoundClock((double) (firstFrame2 - firstFrame) / 1000.0), ampsurd::video::Angle::camera2, "CAM 2" };
            player.addVideoAngle(a, {}, false);
            proc.getEventLog().add("Video", "CAMERA 2 recorded " + f2.getFileName() + " (starts " + juce::String(a.start, 2) + " s after camera 1)");
        }
        else
            proc.getEventLog().add("Video", "CAMERA 2's file " + f2.getFileName() + " has no start time - not used");
    }
    // the camera switched during the take (owner 2026-12-02): the later camera files and when each took over
    std::vector<ampsurd::screen::CameraPart> cameraParts;
    {
        const auto& parts = camera.getRecordedParts();
        for (size_t i = 1; i < parts.size(); ++i)
        {
            const double start = onSoundClock((double) (parts[i].firstFrameMs - firstFrame) / 1000.0);
            if (parts[i].firstFrameMs > 0 && firstFrame > 0 && start > 0.0 && (cameraParts.empty() || start > cameraParts.back().start))
                cameraParts.push_back({ parts[i].file, start });
            else
                proc.getEventLog().add("Video", "Camera file " + parts[i].file.getFileName() + " left out of the video (no start time)");
        }
        if (!cameraParts.empty())
        {
            juce::String list;
            for (const auto& cp : cameraParts) list << ", " << cp.file.getFileName() << " from " << juce::String(cp.start, 2) << " s";
            proc.getEventLog().add("Video", "The camera was switched during the take: " + juce::String((int) cameraParts.size() + 1) + " camera files ("
                                                + f.getFileName() + " from 0 s" + list + ")");
            ampsurd::screen::Overlay ov;
            ov.cameraParts = cameraParts;
            player.setTakeScreen(ov); // the screen box below replaces it, keeping the parts
        }
    }
    if (sf.existsAsFile() && screenFirst > 0 && firstFrame > 0 && cameraWindow != nullptr)
    {
        // SCREEN BOX: the screen file's place and the box's states, in camera video time
        ampsurd::screen::Overlay ov;
        ov.cameraParts = cameraParts;
        ov.file = sf;
        ov.offsetSeconds = onSoundClock((double) (screenFirst - firstFrame) / 1000.0);
        ov.previewAspect = cameraWindow->view().previewAspect();
        for (const auto& k : cameraWindow->view().takeKeys())
        {
            auto key = k.key;
            key.t = onSoundClock((double) (k.epochMs - firstFrame) / 1000.0);
            ov.keys.push_back(key);
        }
        player.setTakeScreen(ov);
        proc.getEventLog().add("Video", "Screen box attached: " + sf.getFileName() + ", " + juce::String(ov.keys.size()) + " box states, offset "
                                            + juce::String(ov.offsetSeconds, 2) + " s, preview shape " + juce::String(ov.previewAspect, 2)
                                            + (ov.keys.empty() ? juce::String() : " (first box state: " + ov.keys.front().rect.toString() + " in a "
                                                                                      + juce::String(ov.keys.front().aspect, 2) + " area)")
                                            + (ov.isUsed() ? "" : " (the box was never shown)"));
    }
    else if (screenWasRecording)
    {
        const auto why = !sf.existsAsFile() ? (screenCap.getLastError().isNotEmpty() ? screenCap.getLastError() : juce::String("no screen file was written"))
                                            : juce::String("the screen's or the camera's start time is missing");
        proc.getEventLog().add("Video", "Screen box NOT in the video: " + why);
        screenProblem = why;
        setStatus("Video take recorded - WITHOUT the screen (" + why + "). Saving...");
        if (cameraWindow != nullptr) cameraWindow->view().showNotice("THE SCREEN WAS NOT RECORDED - see the log", 8.0, false);
    }
    else
        setStatus("Video take recorded - the video with its sound is being made...");
    {
        auto ov = player.getTakeScreen(); // (with or without a screen: the camera's own times need it too)
        ov.clockRate = clockRate;
        player.setTakeScreen(ov);
    }
    // the camera finishes its file a moment after STOP: check that it really exists
    videoSavePending = true;
    juce::Timer::callAfterDelay(2500, [sp = juce::Component::SafePointer<PlayerPanel>(this), f] {
        if (sp == nullptr) return;
        sp->videoSavePending = false;
        if (!f.existsAsFile() || f.getSize() < 1024)
            sp->setStatus("VIDEO: the camera did not write a video file (" + f.getFileName()
                          + "). Is the camera used by another app? Please report it with your camera's name.");
        else
            sp->saveVideo(); // the video WITH its sound, right away (owner 2026-10-23; no SAVE button since 2026-10-24)
    });
}

// ---- RE-FILM (video punch-in, phase 2) ----
void PlayerPanel::startRefilm(double fromVideo, double toVideo, bool withSound)
{
    using S = PlayerRecorder::State;
    if (refilm.active || videoRecording) return;
    if (player.isBusy() || videoMixing) { setStatus("Still saving - RE-FILM works in a moment."); return; }
    if (!camera.isOpen())
    {
        setStatus("RE-FILM: the camera is not open - switch VIDEO on and choose the camera in the camera window, then choose RE-FILM again.");
        return;
    }
    if (withSound && !player.anyArmed())
    {
        setStatus("RE-FILM with the sound: arm a track first (ARM next to GUITAR or INPUT 2) - or choose RE-FILM picture only.");
        return;
    }
    if (cameraWindow != nullptr) cameraWindow->view().stopPlayback();
    if (player.getState() != S::stopped) player.stop();
    player.renderNow();
    constexpr double preroll = 3.0;
    const double songFrom = player.songTimeOfVideo(fromVideo);
    player.setPositionSeconds(std::max(0.0, songFrom - preroll));
    const auto err = camera.startRecording(player.getRecordingsFolder().getChildFile("Takes"));
    if (err.isNotEmpty()) { setStatus("RE-FILM: " + err); return; }
    refilm = {};
    refilm.active = true;
    refilm.from = fromVideo;
    refilm.to = toVideo;
    refilm.withSound = withSound;
    player.play();
    const auto range = clock(songFrom) + " - " + clock(player.songTimeOfVideo(toVideo));
    proc.getEventLog().add("Video", "RE-FILM " + range + (withSound ? " (picture + sound)" : " (picture only)") + " started");
    setStatus("RE-FILM " + range + ": it plays from a moment before - play along; the camera films the part again"
              + (withSound ? " and the armed tracks are punched in there" : "") + ". STOP (or REC) ends it.");
    if (cameraWindow != nullptr) cameraWindow->view().showNotice("RE-FILM " + range + (withSound ? " (PICTURE + SOUND)" : " (PICTURE)"), preroll + (toVideo - fromVideo) + 1.0);
}

void PlayerPanel::updateRefilm()
{
    using S = PlayerRecorder::State;
    if (!refilm.active) return;
    const auto st = player.getState();
    const bool running = st == S::playing || st == S::recording;
    if (!running) { finishRefilm(); return; } // STOP (or the song ended)
    const double v = player.videoTimeOfSong(player.getPositionSeconds());
    refilm.reached = std::max(refilm.reached, v);
    if (refilm.withSound)
    {
        if (!refilm.punched && v >= refilm.from)
        {
            player.record(); // punch in on the armed tracks (as REC while playing a take)
            refilm.punched = true;
        }
        else if (refilm.punched && !refilm.punchedOut && v >= refilm.to && st == S::recording)
        {
            player.record(); // punch out
            refilm.punchedOut = true;
        }
    }
    if (v >= refilm.to + 0.5)
    {
        player.stop();
        finishRefilm();
    }
}

void PlayerPanel::finishRefilm()
{
    if (!refilm.active) return;
    const auto r = refilm;
    refilm.active = false;
    juce::File f;
    const auto first = camera.stopRecording(f);
    if (cameraWindow != nullptr) cameraWindow->view().refilmDone(); // started from the editor: back to EDIT
    const double to = std::min(r.to, r.reached);
    if (f == juce::File() || first <= 0 || to - r.from < 0.3)
    {
        proc.getEventLog().add("Video", "RE-FILM ended before the part (or the camera wrote nothing) - the picture stays as it was");
        setStatus("RE-FILM stopped before the part - the picture stays as it was." + juce::String(r.punched ? " (The sound you punched in is kept - Ctrl+Z takes it back.)" : ""));
        return;
    }
    int n = 1;
    for (const auto& a : player.getVideoAngles()) n += a.kind == ampsurd::video::Angle::refilm ? 1 : 0;
    const ampsurd::video::Angle a { f, player.cameraTimeOfWallClock(first), ampsurd::video::Angle::refilm, "RE-FILM " + juce::String(n) };
    player.addVideoAngle(a, { { r.from, to, 0 } });
    proc.getEventLog().add("Video", a.name + ": " + f.getFileName() + " starts at camera time " + juce::String(a.start, 2) + " s, shown "
                                        + juce::String(r.from, 2) + " - " + juce::String(to, 2) + " s");
    setStatus(a.name + " done: the new picture is shown from " + clock(player.songTimeOfVideo(r.from)) + " to " + clock(player.songTimeOfVideo(to))
              + " (UNDO takes it back; in EDIT VIDEO select it and use SYNC < / > if it is early / late). The video is saved again in a moment.");
    timeline.repaint();
    savedTakeVideo = juce::File();
    // the camera finishes its file a moment after STOP; then the video is saved again (as after a correction)
    juce::Timer::callAfterDelay(2500, [sp = juce::Component::SafePointer<PlayerPanel>(this)] {
        if (sp != nullptr && sp->player.takeHasVideo()) sp->videoCorrectionPending = true;
    });
}

// ---- a video from elsewhere (phone ...), lined up by its sound (phase 3) ----
void PlayerPanel::addVideo(double fromVideo, double toVideo)
{
    if (addingVideo) { setStatus("Still lining up the last video..."); return; }
    if (!ampsurd::video::toolsSupported()) { setStatus("Adding videos is not available on this system."); return; }
    chooser = std::make_unique<juce::FileChooser>("Add a video to the take - it is lined up by its sound",
                                                  juce::File::getSpecialLocation(juce::File::userMoviesDirectory), "*.mp4;*.mov;*.m4v;*.wmv;*.avi");
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                         [this, fromVideo, toVideo](const juce::FileChooser& fc) {
        const auto f = fc.getResult();
        if (!f.existsAsFile()) return;
        addingVideo = true;
        setStatus("Lining up " + f.getFileName() + " by its sound... (a few seconds)");
        auto* log = &proc.getEventLog();
        log->add("Video", "Adding " + f.getFileName() + " (" + juce::String(f.getSize() / (1024 * 1024)) + " MB), lining it up by its sound");
        juce::Thread::launch([sp = juce::Component::SafePointer<PlayerPanel>(this), pl = &player, f, fromVideo, toVideo, log] {
            constexpr double rate = 8000.0;
            const auto info = ampsurd::video::probe(f);
            juce::String err = info.ok ? juce::String() : info.error;
            std::vector<float> theirs, ours;
            if (err.isEmpty()) err = ampsurd::video::readSound(f, rate, theirs);
            juce::AudioBuffer<float> mix;
            int start = 0;
            const double sr = pl->getSampleRate();
            if (err.isEmpty()) err = pl->renderMix(true, mix, start);
            if (err.isEmpty() && mix.getNumSamples() > 0)
            {
                std::vector<float> mono((size_t) mix.getNumSamples());
                for (int i = 0; i < mix.getNumSamples(); ++i)
                {
                    float m = 0.0f;
                    for (int c = 0; c < mix.getNumChannels(); ++c) m += mix.getSample(c, i);
                    mono[(size_t) i] = m / (float) std::max(1, mix.getNumChannels());
                }
                const double ratio = sr / rate;
                const int n = (int) std::floor((double) mono.size() / ratio);
                ours.resize((size_t) std::max(0, n));
                juce::LagrangeInterpolator li;
                if (n > 0) li.process(ratio, mono.data(), ours.data(), n);
            }
            ampsurd::video::SyncResult res;
            if (err.isEmpty()) res = ampsurd::video::findSoundOffset(ours, theirs, rate);
            log->add("Video", err.isNotEmpty() ? "Adding " + f.getFileName() + " failed: " + err
                                               : "Adding " + f.getFileName() + ": " + juce::String(info.duration, 1) + " s, " + juce::String(info.width) + " x "
                                                     + juce::String(info.height) + ", turned " + juce::String(info.rotation) + ", "
                                                     + (res.found ? "lined up at " + juce::String(res.offset, 3) + " s of the take's sound (sure: "
                                                                        + juce::String(juce::roundToInt(res.confidence * 100.0f)) + " %)"
                                                                  : juce::String("NOT lined up")));
            juce::MessageManager::callAsync([sp, pl, f, fromVideo, toVideo, err, res, start, sr] {
                if (sp == nullptr) return;
                sp->addingVideo = false;
                if (err.isNotEmpty()) { sp->setStatus("The video could not be added: " + err); return; }
                if (!res.found)
                {
                    sp->setStatus("The video could not be lined up: its sound and the take's are too short or too different.");
                    return;
                }
                if (!pl->takeHasVideo()) return;
                int n = 0;
                for (const auto& a : pl->getVideoAngles()) n += a.kind == ampsurd::video::Angle::imported ? 1 : 0;
                const ampsurd::video::Angle a { f, pl->videoTimeOfSong((double) start / sr + res.offset), ampsurd::video::Angle::imported,
                                                n == 0 ? juce::String("PHONE") : "VIDEO " + juce::String(n + 1) };
                std::vector<ampsurd::video::Use> uses;
                if (toVideo > fromVideo) uses.push_back({ fromVideo, toVideo, 0 });
                pl->addVideoAngle(a, uses);
                sp->savedTakeVideo = juce::File();
                sp->timeline.repaint();
                const int sure = juce::roundToInt(res.confidence * 100.0f);
                sp->setStatus(a.name + " added, lined up by its sound (sure: " + juce::String(sure) + " %"
                              + (res.confidence < 0.25f ? " - NOT SURE: watch it; in EDIT VIDEO select it and use SYNC < / >" : "") + "). "
                              + (uses.empty() ? "EDIT VIDEO: mark a part, then SHOW " + a.name + "." : juce::String("UNDO takes it back.")));
            });
        });
    });
}

void PlayerPanel::saveVideo()
{
    if (!player.takeHasVideo())
    {
        setStatus("No video take yet: switch VIDEO on and record one (or wait a moment until the camera file is written).");
        return;
    }
    if (videoMixing) { setStatus("The video is still being saved..."); return; }
    if (videosBeingSaved.contains(player.getTakeVideo())) { setStatus("This video take is being saved already..."); return; }
    // straight into Recordings, no dialog: a file dialog could open behind the camera window (which stays on
    // top) and block the app (owner, 2026-10-23). SHOW FILE in the camera window opens the folder.
    const bool withBacking = contentBox.getSelectedId() == 1;
    auto folder = player.getRecordingsFolder();
    folder.createDirectory();
    const auto stamp = juce::Time::getCurrentTime().formatted("%Y-%m-%d %H-%M-%S");
    const auto f = folder.getNonexistentChildFile((withBacking ? "AMPSURD video " : "AMPSURD video guitar ") + stamp, ".mp4");
    const double sr = player.getSampleRate();
    const auto video = player.getTakeVideo();
    const auto screen = player.getTakeScreen(); // SCREEN BOX (when it was shown during the take)
    const auto edit = player.getVideoEdit();    // VIDEO TRACK: cuts, other pictures
    const auto& cuts = edit.cuts;
    videoMixing = true;
    ++videoSavesRunning;
    videosBeingSaved.add(video);
    auto prog = std::make_shared<std::atomic<float>>(-1.0f);
    saveProgress = prog;
    shownSaveProgress = -2;
    auto* log = &proc.getEventLog();
    const double takeSeconds = player.getTakeLengthSeconds(0) > 0.0 ? player.getTakeLengthSeconds(0) : player.getTakeLengthSeconds(1);
    log->add("Video", "Saving " + f.getFileName() + " (a take of " + juce::String((int) takeSeconds / 60) + ":"
                          + juce::String((int) takeSeconds % 60).paddedLeft('0', 2) + "; camera file " + video.getFileName() + ", "
                          + juce::String(video.getSize() / (1024 * 1024)) + " MB)");
    setStatus("Saving the video " + f.getFileName() + "... (about as long as the video itself; REC starts a new take in a few seconds)");
    if (cameraWindow != nullptr) cameraWindow->view().showNotice("SAVING THE VIDEO...", 600.0);
    // the sound is rendered here too, in the background: a long song must not freeze the window. Once the sound
    // is mixed (seconds), REC may start a new take; the MP4 is made from the copy, at low priority so a new take
    // keeps the CPU it needs
    if (!cuts.empty())
    {
        juce::String list;
        for (const auto& c : cuts)
            list << (list.isEmpty() ? "" : ", ") << juce::String(c.from, 2) << "-" << juce::String(c.to, 2) << " s" << (c.withSound ? " (with sound)" : " (picture only)");
        log->add("Video", "Saving " + f.getFileName() + " with " + juce::String((int) cuts.size()) + " cut(s): " + list);
    }
    // the camera may have stopped before the sound (owner 2026-12-10: a camera switched itself off after ~10 minutes and
    // the saved video was cut there): the video lasts as long as the recorded sound, the rest shows the screen / black
    const double takeEnd = player.videoTakeEndSeconds();
    juce::String cameraShort;
    double cameraEnd = 0.0;
    if (ampsurd::video::toolsSupported() && takeEnd > 0.0)
    {
        cameraEnd = ampsurd::video::probe(video).duration * screen.clockRate;
        for (const auto& p : screen.cameraParts) cameraEnd = std::max(cameraEnd, p.start + ampsurd::video::probe(p.file).duration * screen.clockRate);
        if (cameraEnd > 0.0 && takeEnd - cameraEnd > 1.0)
        {
            auto mmss = [](double t) { return juce::String((int) t / 60) + ":" + juce::String((int) t % 60).paddedLeft('0', 2); };
            cameraShort = "the camera picture ends at " + mmss(cameraEnd) + " of " + mmss(takeEnd)
                          + (screen.file.existsAsFile() ? " - from there the video shows the screen recording" : " - from there the video is black");
            log->add("Video", "Saving " + f.getFileName() + ": " + cameraShort);
        }
    }
    if (!edit.uses.empty())
    {
        juce::String list;
        for (const auto& u : edit.uses)
            list << (list.isEmpty() ? "" : ", ") << juce::String(u.from, 2) << "-" << juce::String(u.to, 2) << " s: "
                 << (juce::isPositiveAndBelow(u.angle, (int) edit.angles.size()) ? edit.angles[(size_t) u.angle].name + " (" + edit.angles[(size_t) u.angle].file.getFileName() + ")" : juce::String("?"));
        log->add("Video", "Saving " + f.getFileName() + " with other pictures: " + list);
    }
    // the sound only for the video's own length (its camera / parts / the recorded sound), not the whole song
    const auto window = player.videoMixWindow(std::max(takeEnd, cameraEnd));
    juce::Thread::launch(juce::Thread::Priority::low, [sp = juce::Component::SafePointer<PlayerPanel>(this), pl = &player, withBacking, video, screen, edit, sr, f, prog, log, takeEnd, cameraShort, window] {
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        juce::AudioBuffer<float> mix;
        int start = 0;
        auto e = pl->renderMix(withBacking, mix, start, window);
        double lead = pl->videoAudioLeadSeconds(start);
        if (e.isEmpty()) ampsurd::video::cutAudio(edit.cuts, mix, sr, lead); // the parts cut with the sound
        log->add("Video", e.isEmpty() ? "Saving " + f.getFileName() + ": sound mixed in " + juce::String((juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0, 1)
                                            + " s, making the MP4"
                                      : "Saving " + f.getFileName() + ": the sound could not be mixed: " + e);
        juce::MessageManager::callAsync([sp] {
            if (sp != nullptr) sp->videoMixing = false;
        });
        prog->store(0.0f);
        int lastLogged = 0;
        if (e.isEmpty())
            e = muxVideoToMp4(video, mix, sr, lead, f, [prog, log, &lastLogged, f](float p) {
                prog->store(p);
                const int tenth = (int) (p * 10.0f);
                if (tenth > lastLogged && tenth < 10) { lastLogged = tenth; log->add("Video", "Saving " + f.getFileName() + ": " + juce::String(tenth * 10) + " %"); }
            }, &screen, &edit, takeEnd);
        const double took = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
        log->add("Video", e.isEmpty() && f.existsAsFile()
                              ? "Saved " + f.getFileName() + " (" + juce::String(f.getSize() / (1024 * 1024)) + " MB) in " + juce::String((int) took / 60) + ":"
                                    + juce::String((int) took % 60).paddedLeft('0', 2)
                              : "Saving " + f.getFileName() + " FAILED after " + juce::String((int) took) + " s: " + (e.isNotEmpty() ? e : juce::String("no file was written")));
        juce::MessageManager::callAsync([sp, e, f, video, cameraShort] {
            if (sp == nullptr) return;
            sp->videoSavesRunning = std::max(0, sp->videoSavesRunning - 1);
            sp->shownSaveProgress = -2;
            sp->videosBeingSaved.removeFirstMatchingValue(video);
            if (sp->videoRecording)
            {
                // a new take is being recorded: say it quietly, the camera window keeps showing the new take
                sp->setStatus(e.isEmpty() && f.existsAsFile()
                                  ? "Recording a video take... (the previous one is saved: " + f.getFileName() + ")"
                                  : "Recording a video take... (the previous one could not be saved: " + (e.isNotEmpty() ? e : juce::String("no file was written")) + ")");
                if (e.isEmpty() && f.existsAsFile())
                {
                    sp->lastSavedVideo = f;
                    sp->savedTakeVideo = video;
                    if (sp->cameraWindow != nullptr) sp->cameraWindow->view().refreshVideoList();
                }
                return;
            }
            if (e.isEmpty() && f.existsAsFile())
            {
                sp->lastSavedVideo = f;
                sp->savedTakeVideo = video;
                if (sp->cameraWindow != nullptr)
                {
                    sp->cameraWindow->view().refreshVideoList();
                    sp->cameraWindow->view().showNotice(juce::String::charToString((juce::juce_wchar) 0x2713) + "  VIDEO SAVED: " + f.getFileNameWithoutExtension(), 6.0);
                    if (cameraShort.isNotEmpty())
                        sp->cameraWindow->view().showNotice("VIDEO SAVED - but " + cameraShort.toUpperCase().upToFirstOccurrenceOf(" - ", false, false)
                                                                + ". The status line says more.", 20.0, false);
                }
                if (cameraShort.isNotEmpty())
                {
                    sp->setStatus("Saved: " + f.getFileName() + " - but " + cameraShort + " (the camera stopped during the take).");
                    return;
                }
                sp->setStatus("Saved: " + f.getFileName() + " (Documents / AMPSURD / Recordings)"
                              + (sp->screenProblem.isNotEmpty() ? " - WITHOUT the screen: " + sp->screenProblem : juce::String(". SHOW FILE opens the folder.")));
                if (sp->screenProblem.isNotEmpty() && sp->cameraWindow != nullptr)
                    sp->cameraWindow->view().setStatus("Saved without the screen: " + sp->screenProblem + " (details: settings menu > Show log)");
            }
            else
            {
                sp->setStatus("The video could not be saved: " + (e.isNotEmpty() ? e : juce::String("no file was written")) + ". Please report this text.");
                if (sp->cameraWindow != nullptr) sp->cameraWindow->view().showNotice("THE VIDEO COULD NOT BE SAVED - see the line below", 10.0, false);
            }
        });
    });
}

void PlayerPanel::saveAs()
{
    if (formatBox.getSelectedItemIndex() >= PlayerRecorder::formatNames().size()) { saveVideo(); return; }
    PlayerRecorder::ExportOptions o;
    o.format = formatBox.getSelectedItemIndex();
    o.rate = (double) rateBox.getSelectedId();
    o.withBacking = contentBox.getSelectedId() == 1;
    o.diOnly = contentBox.getSelectedId() == 3; // the dry guitar (owner 2026-12-30)
    const bool flac = o.format >= 3;
    auto folder = player.getRecordingsFolder();
    folder.createDirectory();
    const auto suggested = folder.getNonexistentChildFile(o.diOnly ? "AMPSURD DI" : o.withBacking ? "AMPSURD mix" : "AMPSURD guitar", flac ? ".flac" : ".wav");
    chooser = std::make_unique<juce::FileChooser>("Save the recording", suggested, flac ? "*.flac" : "*.wav");
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                         [this, o, flac](const juce::FileChooser& fc) {
                             auto f = fc.getResult();
                             if (f == juce::File()) return;
                             f = f.withFileExtension(flac ? ".flac" : ".wav");
                             setStatus("Saving...");
                             player.exportAudio(f, o, [this, f](const juce::String& err) {
                                 setStatus(err.isEmpty() ? "Saved: " + f.getFileName() : err);
                             });
                         });
}

// =============================================================================================
// IrPanel
// =============================================================================================
double IrPanel::attackMs() const
{
    return juce::jlimit(0.0, (double) ampsurd::kIrAttackMaxMs, (double) ampsurd::kIrAttackMaxMs - attackKnob.getValue());
}

IrPanel::IrPanel(AmpsurdProcessor& p) : proc(p), graph(p), copyButton(p)
{
    addAndMakeVisible(copyButton);
    addAndMakeVisible(graph);
    for (auto* b : { &ampsurdIrsButton, &loadButton, &irOnButton, &removeButton, &eqOnButton, &flatButton, &closeButton, &exportButton })
        addAndMakeVisible(*b);
    attackKnob.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    attackKnob.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    attackKnob.setPopupDisplayEnabled(true, true, nullptr);
    attackKnob.setRange(0.0, (double) ampsurd::kIrAttackMaxMs, 0.1);
    attackKnob.setValue((double) ampsurd::kIrAttackMaxMs, juce::dontSendNotification);
    attackKnob.setDoubleClickReturnValue(true, (double) ampsurd::kIrAttackMaxMs);
    attackKnob.setWantsKeyboardFocus(false);
    attackKnob.setTooltip("IR ATTACK: fully right = the full pick attack (0 ms, the IR as it is). Turned left, the attack gets softer "
                          "without changing the EQ - the highs arrive up to 5 ms later than the lows, so a hard pick is spread out "
                          "instead of hitting at once. 1-2 ms subtle, 3-5 ms clearly smoother. Double-click: full attack");
    attackKnob.textFromValueFunction = [](double v) {
        const double ms = (double) ampsurd::kIrAttackMaxMs - v;
        return ms < 0.05 ? juce::String("0 ms (full attack)") : juce::String(ms, 1) + " ms softer";
    };
    attackKnob.onDragStart = [this] { if (attackAtt) attackAtt->beginGesture(); };
    attackKnob.onDragEnd = [this] { if (attackAtt) attackAtt->endGesture(); };
    attackKnob.onValueChange = [this] {
        if (attackAtt)
        {
            const float ms = (float) attackMs();
            if (attackKnob.isMouseButtonDown()) attackAtt->setValueAsPartOfGesture(ms);
            else attackAtt->setValueAsCompleteGesture(ms);
        }
        repaint();
    };
    addAndMakeVisible(attackKnob);
    exportButton.onClick = [this] { exportIr(); };
    exportButton.setTooltip("Saves this amp's IR as you hear it - with its ATTACK and, when it is on, its IR EQ - as a WAV into "
                            "Documents / AMPSURD / IRs (to use it in any other IR loader)");
    ampsurdIrsButton.onClick = [this] { if (slot >= 0 && onAmpsurdIrs) onAmpsurdIrs(slot); };
    ampsurdIrsButton.setTooltip("AMPSURD's own cabinet IRs: a map of 3 speakers x 3 microphones x mic positions - click, drag or "
                                "just hover to hear them (no file needed)");
    irOnButton.setClickingTogglesState(true);
    eqOnButton.setClickingTogglesState(true);
    loadButton.onClick = [this] { chooseFile(); };
    removeButton.onClick = [this] { if (slot >= 0) proc.removeIr(slot); };
    closeButton.onClick = [this] { if (onClose) onClose(); };
    flatButton.onClick = [this] {
        if (slot < 0) return;
        const int t = AmpsurdProcessor::irEqTarget(slot);
        const auto d = ampsurd::ParametricEq::defaultBands();
        for (int b = 0; b < ampsurd::ParametricEq::kNumBands; ++b)
        {
            setParamValue(proc, AmpsurdProcessor::bandParamId(t, b, "gain"), 0.0f);
            setParamValue(proc, AmpsurdProcessor::bandParamId(t, b, "freq"), d[(size_t) b].freqHz);
            setParamValue(proc, AmpsurdProcessor::bandParamId(t, b, "q"), d[(size_t) b].q);
        }
        setParamValue(proc, AmpsurdProcessor::slotParamId(t, "eqOut"), 0.0f); // and its VOLUME
    };
    loadButton.setTooltip("Load a cabinet impulse response (WAV, AIFF or FLAC) - or drop the file here");
    irOnButton.setTooltip("IR ON / bypass (bypassing the IR also bypasses its EQ)");
    removeButton.setTooltip("Remove the IR from this amp");
    eqOnButton.setTooltip("Switch this IR's EQ on or off");
    flatButton.setTooltip("Reset all ten bands of this IR's EQ");
    closeButton.setTooltip("Close the IR editor and return to the gate and tuner");
    closeButton.getProperties().set("redAlways", true);
    setSlot(-1);
}

void IrPanel::setSlot(int s)
{
    slot = s;
    irOnAtt.reset();
    eqOnAtt.reset();
    attackAtt.reset();
    exportMessage.clear();
    graph.setSlot(s >= 0 ? AmpsurdProcessor::irEqTarget(s) : -1);
    copyButton.setTarget(s >= 0 ? AmpsurdProcessor::irEqTarget(s) : -1);
    if (s >= 0)
    {
        irOnAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc.params, AmpsurdProcessor::slotParamId(s, "irOn"), irOnButton);
        eqOnAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
            proc.params, AmpsurdProcessor::slotParamId(AmpsurdProcessor::irEqTarget(s), "eqOn"), eqOnButton);
        if (auto* prm = proc.params.getParameter(AmpsurdProcessor::slotParamId(s, "irAttack")))
        {
            attackAtt = std::make_unique<juce::ParameterAttachment>(*prm, [this](float ms) {
                attackKnob.setValue((double) ampsurd::kIrAttackMaxMs - (double) ms, juce::dontSendNotification);
                repaint();
            });
            attackAtt->sendInitialUpdate();
        }
    }
    shown = {};
    refresh();
    repaint();
}

void IrPanel::resized()
{
    auto r = getLocalBounds().reduced(16, 12);
    auto header = r.removeFromTop(26);
    closeButton.setBounds(header.removeFromRight(72));
    r.removeFromTop(10);
    auto left = r.removeFromLeft(r.getWidth() / 2 - 12);
    r.removeFromLeft(24);
    // right: IR EQ
    auto eqHeader = r.removeFromTop(26);
    flatButton.setBounds(eqHeader.removeFromRight(64));
    eqHeader.removeFromRight(8);
    copyButton.setBounds(eqHeader.removeFromRight(100)); // wide enough for CANCEL COPY
    eqHeader.removeFromRight(8);
    eqOnButton.setBounds(eqHeader.removeFromRight(64));
    r.removeFromTop(8);
    graph.setBounds(r);
    // left: buttons at the bottom
    auto buttons = left.removeFromBottom(28);
    const int bw = (buttons.getWidth() - 24) / 4;
    ampsurdIrsButton.setBounds(buttons.removeFromLeft(bw));
    buttons.removeFromLeft(8);
    loadButton.setBounds(buttons.removeFromLeft(bw));
    buttons.removeFromLeft(8);
    irOnButton.setBounds(buttons.removeFromLeft(bw));
    buttons.removeFromLeft(8);
    removeButton.setBounds(buttons);
    // above them: ATTACK knob + EXPORT IR
    left.removeFromBottom(10);
    auto att = left.removeFromBottom(52);
    attackKnob.setBounds(att.removeFromLeft(52));
    exportButton.setBounds(att.removeFromRight(bw).withSizeKeepingCentre(bw, 28));
}

void IrPanel::paint(juce::Graphics& g)
{
    using S0 = AmpsurdProcessor::IrState;
    g.setColour(line);
    g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(sectionBorder * 0.5f), 3.0f, sectionBorder);
    if (slot < 0) return;
    auto r = getLocalBounds().reduced(16, 12);
    auto header = r.removeFromTop(26);
    drawLabel(g, "IR  /  AMP " + juce::String(slot + 1), header.removeFromLeft(130), accent, juce::Justification::centredLeft, 11.0f);
    g.setColour(textDim);
    g.setFont(Fonts::get().regular(12.5f));
    g.drawText(namName, header.withTrimmedRight(90), juce::Justification::centredLeft, true);
    r.removeFromTop(10);
    auto left = r.removeFromLeft(r.getWidth() / 2 - 12);
    r.removeFromLeft(24);

    // right header
    const bool irActive = shown.state == AmpsurdProcessor::IrState::loaded && proc.isIrOn(slot);
    drawLabel(g, "IR EQ", r.removeFromTop(26).withTrimmedRight(150), irActive ? text : textFaint, juce::Justification::centredLeft, 11.0f);

    // left: the IR
    left.removeFromBottom(28 + 10);
    {
        auto att = left.removeFromBottom(52).withTrimmedLeft(60);
        att.removeFromRight(exportButton.getWidth() + 8);
        const bool has = shown.state == S0::loaded;
        drawLabel(g, "ATTACK", att.removeFromTop(22), has ? text : textFaint, juce::Justification::bottomLeft, 11.0f);
        g.setColour(has ? textDim : textFaint);
        g.setFont(Fonts::get().regular(12.5f));
        const double v = attackMs();
        g.drawText(exportMessage.isNotEmpty() ? exportMessage
                   : v < 0.05 ? juce::String("0 ms - full attack (the IR as it is)") : juce::String(v, 1) + " ms - softer pick attack, same EQ",
                   att, juce::Justification::topLeft, true);
    }
    left.removeFromBottom(14);
    drawLabel(g, "CABINET IR", left.removeFromTop(18), textDim);
    left.removeFromTop(8);
    using S = AmpsurdProcessor::IrState;
    if (shown.state == S::none)
    {
        g.setColour(textFaint);
        g.setFont(Fonts::get().regular(13.0f));
        g.drawFittedText("No IR loaded.\n\nFor captures of an amp WITHOUT its cabinet: choose one of AMPSURD's own IRs "
                         "(AMPSURD IRs), or load a cabinet impulse response (WAV, AIFF or FLAC) - or drop the file here or on "
                         "the slot.\nFull-rig captures need no IR.",
                         left, juce::Justification::topLeft, 6);
        return;
    }
    FilenameLayout::draw(g, shown.fileName, left.removeFromTop(64).toFloat(), shown.state == S::loaded && proc.isIrOn(slot) ? text : textFaint);
    left.removeFromTop(8);
    juce::String info = shown.info;
    if (shown.state == S::missing) info = "File not found:\n" + shown.path + "\nLoad it again (or the file it was replaced by).";
    if (shown.state == S::loaded && !proc.isIrOn(slot)) info = "BYPASSED (IR and IR EQ)\n" + info;
    g.setColour(textDim);
    g.setFont(Fonts::get().regular(12.5f));
    g.drawFittedText(info, left, juce::Justification::topLeft, 6);
}

void IrPanel::refresh()
{
    if (slot < 0) return;
    const auto st = proc.getIrStatus(slot);
    const auto nam = proc.getSlotStatus(slot).fileName;
    const bool on = proc.isIrOn(slot);
    if (st.state != shown.state || st.path != shown.path || st.info != shown.info || nam != namName
        || on != (bool) getProperties().getWithDefault("on", true))
    {
        shown = st;
        namName = nam;
        getProperties().set("on", on);
        const bool has = st.state != AmpsurdProcessor::IrState::none;
        loadButton.setButtonText(has ? "REPLACE IR" : "LOAD IR");
        irOnButton.setEnabled(st.state == AmpsurdProcessor::IrState::loaded);
        removeButton.setEnabled(has);
        attackKnob.setEnabled(st.state == AmpsurdProcessor::IrState::loaded);
        exportButton.setEnabled(st.state == AmpsurdProcessor::IrState::loaded);
        const bool eqUsable = st.state == AmpsurdProcessor::IrState::loaded && on;
        eqOnButton.setEnabled(eqUsable);
        flatButton.setEnabled(st.state == AmpsurdProcessor::IrState::loaded);
        copyButton.setEnabled(st.state == AmpsurdProcessor::IrState::loaded);
        graph.setAlpha(eqUsable ? 1.0f : 0.45f);
        repaint();
    }
    graph.refreshIfChanged();
}

void IrPanel::exportIr()
{
    if (slot < 0) return;
    const auto st = proc.getIrStatus(slot);
    const double att = proc.getIrAttackMs(slot);
    auto base = juce::File::createLegalFileName(st.fileName.isNotEmpty() ? st.fileName : juce::String("IR amp ") + juce::String(slot + 1));
    if (att >= 0.05) base << " ATTACK " << juce::String(att, 1) << "ms";
    std::array<ampsurd::EqBand, ampsurd::ParametricEq::kNumBands> eqBands {};
    if (proc.irEqForExport(slot, eqBands)) base << " + EQ";
    const auto f = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("AMPSURD").getChildFile("IRs")
                       .getNonexistentChildFile(base, ".wav", false);
    juce::String err;
    const bool ok = proc.exportIr(slot, f, err);
    exportMessage = ok ? "Saved: " + f.getFileName() + "  (Documents / AMPSURD / IRs)" : err;
    repaint();
    if (ok) f.revealToUser();
    juce::Timer::callAfterDelay(6000, [sp = juce::Component::SafePointer<IrPanel>(this)] {
        if (sp != nullptr) { sp->exportMessage.clear(); sp->repaint(); }
    });
}

void IrPanel::chooseFile()
{
    if (slot < 0) return;
    auto start = juce::File(proc.getIrStatus(slot).path).getParentDirectory();
    if (!start.isDirectory()) start = juce::File(proc.getSlotStatus(slot).path).getParentDirectory();
    chooser = std::make_unique<juce::FileChooser>("Load cabinet IR for amp " + juce::String(slot + 1), start, "*.wav;*.aif;*.aiff;*.flac");
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                         [this](const juce::FileChooser& fc) {
                             const auto f = fc.getResult();
                             if (f.existsAsFile() && slot >= 0) proc.loadIr(slot, f);
                         });
}

bool IrPanel::isInterestedInFileDrag(const juce::StringArray& files)
{
    return slot >= 0 && files.size() == 1 && juce::File(files[0]).hasFileExtension(".wav;.aif;.aiff;.flac");
}

void IrPanel::filesDropped(const juce::StringArray& files, int, int)
{
    if (slot >= 0 && !files.isEmpty()) proc.loadIr(slot, juce::File(files[0]));
}

// ---------------------------------------------------------------------------------------------
GlobalEqButton::GlobalEqButton(AmpsurdProcessor& p) : proc(p)
{
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    setTooltip("Open GLOBAL: tuner, Global EQ and the effects (delays, reverb, flanger, pitch) for the complete sound");
}

void GlobalEqButton::refresh()
{
    const bool eq = proc.isGlobalEqOn();
    const bool flat = ampsurd::ParametricEq::isFlat(proc.getEqBands(AmpsurdProcessor::kGlobalEq));
    juce::StringArray parts;
    if (eq) parts.add(flat ? "EQ (FLAT)" : "EQ");
    if (proc.isFxActive(3)) parts.add("FLG");
    if (proc.isFxActive(0) || proc.isFxActive(1)) parts.add("DLY");
    if (proc.isFxActive(2)) parts.add("REV");
    if (proc.isFxActive(4)) parts.add("PITCH");
    const auto fxText = parts.joinIntoString(" + ");
    const bool on = !parts.isEmpty();
    if (on != shownOn || flat != shownFlat || fxText != shownFx) { shownOn = on; shownFlat = flat; shownFx = fxText; repaint(); }
}

void GlobalEqButton::paint(juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced(0.5f);
    const bool hover = isMouseOver();
    // ON: lit background and strong outline, so an active Global EQ can't be overlooked.
    if (shownOn)
    {
        g.setColour(text.withAlpha(hover ? 0.20f : 0.14f));
        g.fillRoundedRectangle(r, 3.0f);
        g.setColour(lineStrong);
        g.drawRoundedRectangle(r, 3.0f, 1.2f);
    }
    else
    {
        g.setColour(hover ? raised : background);
        g.fillRoundedRectangle(r, 3.0f);
        g.setColour(hover ? lineStrong : line);
        g.drawRoundedRectangle(r, 3.0f, 1.0f);
    }

    // status dot at the top
    const float cx = r.getCentreX();
    g.setColour(shownOn ? text : textFaint);
    if (shownOn) g.fillEllipse(cx - 4.0f, r.getY() + 12.0f, 8.0f, 8.0f);
    else g.drawEllipse(cx - 4.0f, r.getY() + 12.0f, 8.0f, 8.0f, 1.2f);

    // vertical text, reading bottom to top
    const juce::String label = juce::String("GLOBAL   ") + (shownOn ? shownFx : juce::String("OFF"));
    const auto area = r.withTrimmedTop(28.0f).reduced(0.0f, 8.0f);
    juce::Graphics::ScopedSaveState ss(g);
    g.addTransform(juce::AffineTransform::rotation(-juce::MathConstants<float>::halfPi, area.getCentreX(), area.getCentreY()));
    const auto rotated = juce::Rectangle<float>(area.getHeight(), area.getWidth()).withCentre(area.getCentre());
    g.setColour(shownOn ? text : textDim);
    g.setFont(Fonts::get().semibold(12.0f).withExtraKerningFactor(0.08f));
    g.drawText(label, rotated, juce::Justification::centred, false);
}

void GlobalEqButton::mouseUp(const juce::MouseEvent& e)
{
    if (getLocalBounds().contains(e.getPosition()) && onClick) onClick();
}

// =============================================================================================
// Gate
// =============================================================================================
namespace
{
constexpr float kGateMinDb = -96.0f, kGateMaxDb = 0.0f;
}

GatePanel::GatePanel(AmpsurdProcessor& p) : proc(p)
{
    // a strip in the master section, always visible: meter + threshold marker (drag it), state,
    // THRESHOLD and DECAY on the right. The GATE button of the master row switches it on / off.
    for (auto* s : { &thresholdSlider, &decaySlider })
    {
        s->setSliderStyle(juce::Slider::LinearHorizontal);
        s->setTextBoxStyle(juce::Slider::TextBoxRight, false, 64, 20);
        addAndMakeVisible(*s);
    }
    thrAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(p.params, "gateThreshold", thresholdSlider);
    decAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(p.params, "gateDecay", decaySlider);
    thresholdSlider.textFromValueFunction = [](double v) { return juce::String(v, 1) + " dB"; };
    decaySlider.textFromValueFunction = [](double v) { return juce::String(juce::roundToInt(v)) + " ms"; };
    thresholdSlider.setDoubleClickReturnValue(true, ampsurd::NoiseGate::kDefaultThresholdDb);
    decaySlider.setDoubleClickReturnValue(true, ampsurd::NoiseGate::kDefaultDecayMs);
    thresholdSlider.updateText();
    decaySlider.updateText();
    thresholdSlider.setTooltip("The gate opens above this guitar level and closes gently when the guitar has faded about 8 dB "
                               "below it. Set it just above the noise you hear between notes (or drag the marker on the meter)");
    decaySlider.setTooltip("How quickly the sound fades out when the gate closes");
}

namespace
{
constexpr int kGateLabelW = 92, kGateStateW = 64, kGateThrLabelW = 78, kGateThrW = 196, kGateDecLabelW = 50, kGateDecW = 160;
}

juce::Rectangle<float> GatePanel::meterArea() const
{
    const float right = (float) (getWidth() - 16 - kGateDecW - kGateDecLabelW - 14 - kGateThrW - kGateThrLabelW - 14 - kGateStateW - 10);
    return { 16.0f + (float) kGateLabelW, 11.0f, right - 16.0f - (float) kGateLabelW, 8.0f };
}

float GatePanel::xForDb(float db) const
{
    const auto m = meterArea();
    return m.getX() + m.getWidth() * (juce::jlimit(kGateMinDb, kGateMaxDb, db) - kGateMinDb) / (kGateMaxDb - kGateMinDb);
}

float GatePanel::dbForX(float x) const
{
    const auto m = meterArea();
    return kGateMinDb + (kGateMaxDb - kGateMinDb) * juce::jlimit(0.0f, 1.0f, (x - m.getX()) / m.getWidth());
}

void GatePanel::resized()
{
    auto r = getLocalBounds().reduced(16, 0);
    decaySlider.setBounds(r.removeFromRight(kGateDecW).withSizeKeepingCentre(kGateDecW, 24));
    r.removeFromRight(kGateDecLabelW + 14);
    thresholdSlider.setBounds(r.removeFromRight(kGateThrW).withSizeKeepingCentre(kGateThrW, 24));
}

void GatePanel::paint(juce::Graphics& g)
{
    const bool on = paramValue(proc, "gateOn") > 0.5f;
    drawLabel(g, "NOISE GATE", { 16, 0, kGateLabelW, getHeight() }, on ? accent : textFaint, juce::Justification::centredLeft, 11.0f);

    // guitar level vs threshold (drag the marker to set the threshold)
    const auto m = meterArea();
    g.setColour(line);
    g.drawRect(m, 1.0f);
    const float lvlDb = juce::Decibels::gainToDecibels(level, -120.0f);
    g.setColour(textDim);
    g.fillRect(juce::Rectangle<float>(m.getX() + 1.0f, m.getY() + 1.0f, juce::jmax(0.0f, xForDb(lvlDb) - m.getX() - 1.0f), m.getHeight() - 2.0f));
    const float thr = paramValue(proc, "gateThreshold");
    const float tx = xForDb(thr);
    g.setColour(on ? text : textFaint);
    g.fillRect(tx - 1.0f, m.getY() - 4.0f, 2.0f, m.getHeight() + 8.0f);
    juce::Path tri;
    tri.addTriangle(tx - 4.0f, m.getY() - 8.0f, tx + 4.0f, m.getY() - 8.0f, tx, m.getY() - 3.0f);
    g.fillPath(tri);
    g.setFont(Fonts::get().regular(9.5f));
    g.setColour(textFaint);
    for (float db : { -96.0f, -72.0f, -48.0f, -24.0f, 0.0f })
        g.drawText(juce::String((int) db), juce::Rectangle<float>(xForDb(db) - 18.0f, m.getBottom() + 3.0f, 36.0f, 12.0f),
                   juce::Justification::centred, false);

    // state: shown as text, never only by colour
    const juce::String state = !on ? "OFF" : gain > 0.98f ? "OPEN" : gain < 0.02f ? "CLOSED" : "CLOSING";
    drawLabel(g, state, { (int) m.getRight() + 10, 0, kGateStateW, getHeight() }, on ? text : textFaint, juce::Justification::centredLeft, 10.5f);
    drawLabel(g, "THRESHOLD", { thresholdSlider.getX() - kGateThrLabelW, 0, kGateThrLabelW, getHeight() }, on ? text : textFaint);
    drawLabel(g, "DECAY", { decaySlider.getX() - kGateDecLabelW - 6, 0, kGateDecLabelW, getHeight() }, on ? text : textFaint);
}

void GatePanel::mouseDown(const juce::MouseEvent& e)
{
    const auto m = meterArea().expanded(4.0f, 10.0f);
    if (!m.contains(e.position)) return;
    draggingThreshold = true;
    if (auto* p = proc.params.getParameter("gateThreshold"))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost(p->convertTo0to1(juce::jlimit(-96.0f, -20.0f, dbForX(e.position.x))));
    }
}

void GatePanel::mouseDrag(const juce::MouseEvent& e)
{
    if (!draggingThreshold) return;
    if (auto* p = proc.params.getParameter("gateThreshold"))
        p->setValueNotifyingHost(p->convertTo0to1(juce::jlimit(-96.0f, -20.0f, dbForX(e.position.x))));
    repaint();
}

void GatePanel::mouseUp(const juce::MouseEvent&)
{
    if (!draggingThreshold) return;
    draggingThreshold = false;
    if (auto* p = proc.params.getParameter("gateThreshold")) p->endChangeGesture();
}

void GatePanel::refresh()
{
    const float pk = proc.getAndResetGateKeyPeak();
    level = pk > level ? pk : level * 0.8f;
    gain = proc.getGateGain();
    repaint();
}

// =============================================================================================
// Tuner
// =============================================================================================
TunerPanel::TunerPanel(AmpsurdProcessor& p) : proc(p)
{
    muteButton.setClickingTogglesState(true);
    addAndMakeVisible(muteButton);
    muteAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.params, "tunerMute", muteButton);
    muteButton.setTooltip("Silence AMPSURD's output while the tuner is shown");
    // TWO PLAYERS (owner 2026-11-24): the tuner listens to the player chosen here - no automatic switching
    addChildComponent(playerButton);
    playerButton.setClickingTogglesState(true);
    playerButton.setWantsKeyboardFocus(false);
    playerButton.setToggleState(proc.isTunerOnPlayer2(), juce::dontSendNotification);
    playerButton.onClick = [this] {
        proc.setTunerOnPlayer2(playerButton.getToggleState());
        playerButton.setButtonText(playerButton.getToggleState() ? "P2" : "P1");
        shown.valid = false; lastNote = -1; recentCount = 0; // no reading of the other guitar left over
        repaint();
    };
    playerButton.setTooltip("TWO PLAYERS: whose guitar the tuner listens to. P1 = player 1 (the guitar input), "
                            "P2 = player 2 (input 2). Click to switch.");
}

void TunerPanel::resized()
{
    muteButton.setBounds(getWidth() - 16 - 116, 12, 116, 24);
    playerButton.setBounds(68, 14, 34, 20); // after "TUNER", clear of MUTE OUTPUT
}

void TunerPanel::refresh()
{
    {
        const bool two = proc.isTwoPlayersActive();
        if (playerButton.isVisible() != two) playerButton.setVisible(two);
        const bool on2 = proc.isTunerOnPlayer2();
        if (playerButton.getToggleState() != on2) playerButton.setToggleState(on2, juce::dontSendNotification);
        const juce::String pt = on2 ? "P2" : "P1";
        if (playerButton.getButtonText() != pt) playerButton.setButtonText(pt);
    }
    const auto r = proc.analyseTuner();
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (r.valid)
    {
        if (r.midiNote != lastNote) { recentCount = 0; lastNote = r.midiNote; }
        recentCents[(size_t) (recentCount++ % (int) recentCents.size())] = r.cents;
        // median of the last readings: steady needle without lag
        const int n = juce::jmin(recentCount, (int) recentCents.size());
        std::array<double, 5> tmp = recentCents;
        std::sort(tmp.begin(), tmp.begin() + n);
        shown = r;
        shown.cents = tmp[(size_t) (n / 2)];
        lastValidMs = now;
    }
    else if (now - lastValidMs > 600.0)
    {
        shown.valid = false;
        lastNote = -1;
        recentCount = 0;
    }
    repaint();
}

void TunerPanel::paint(juce::Graphics& g)
{
    drawLabel(g, "TUNER", { 16, 12, 50, 24 }, accent, juce::Justification::centredLeft, 11.5f); // TWO PLAYERS: P1 / P2 button next to it
    const auto area = getLocalBounds().reduced(16, 0).withTrimmedTop(44);

    // note name
    const auto noteArea = area.withHeight(88);
    if (!shown.valid)
    {
        g.setColour(textFaint);
        g.setFont(Fonts::get().semibold(64.0f));
        g.drawText("-", noteArea, juce::Justification::centred, false);
    }
    else
    {
        const juce::String name(shown.noteName());
        g.setColour(text);
        g.setFont(Fonts::get().semibold(64.0f));
        const int w = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), name);
        g.drawText(name, noteArea, juce::Justification::centred, false);
        g.setFont(Fonts::get().medium(18.0f));
        g.setColour(textDim);
        g.drawText(juce::String(shown.octave()), juce::Rectangle<int>(noteArea.getCentreX() + w / 2 + 4, noteArea.getY() + 52, 30, 24),
                   juce::Justification::centredLeft, false);
    }

    // cents scale -50..+50
    const auto scale = juce::Rectangle<float>((float) area.getX() + 20.0f, (float) noteArea.getBottom() + 18.0f,
                                              (float) area.getWidth() - 40.0f, 26.0f);
    auto xFor = [&](double c) { return scale.getX() + scale.getWidth() * (float) ((juce::jlimit(-50.0, 50.0, c) + 50.0) / 100.0); };
    for (int c = -50; c <= 50; c += 10)
    {
        const float x = xFor(c);
        const float h = c == 0 ? scale.getHeight() : 10.0f;
        g.setColour(c == 0 ? textDim : line);
        g.fillRect(x - 0.5f, scale.getCentreY() - h / 2.0f, 1.0f, h);
    }
    g.setFont(Fonts::get().medium(14.0f));
    g.setColour(textDim);
    g.drawText("b", juce::Rectangle<float>(scale.getX() - 20.0f, scale.getY(), 16.0f, scale.getHeight()),
               juce::Justification::centred, false);
    g.drawText("#", juce::Rectangle<float>(scale.getRight() + 4.0f, scale.getY(), 16.0f, scale.getHeight()),
               juce::Justification::centred, false);

    if (shown.valid)
    {
        const bool inTune = std::abs(shown.cents) <= 2.0;
        const float x = xFor(shown.cents);
        g.setColour(text);
        if (inTune)
            g.fillRoundedRectangle(x - 9.0f, scale.getY() - 2.0f, 18.0f, scale.getHeight() + 4.0f, 2.0f);
        else
            g.fillRoundedRectangle(x - 2.0f, scale.getY() - 2.0f, 4.0f, scale.getHeight() + 4.0f, 1.5f);

        const auto info = juce::Rectangle<int>(area.getX(), (int) scale.getBottom() + 12, area.getWidth(), 18);
        g.setFont(Fonts::get().medium(13.0f));
        g.setColour(inTune ? text : textDim);
        const juce::String cents = inTune ? juce::String("IN TUNE")
                                          : (shown.cents > 0 ? "+" : "") + juce::String(shown.cents, 1) + " cents";
        g.drawText(cents + "     " + juce::String(shown.frequencyHz, 1) + " Hz", info, juce::Justification::centred, false);
    }
    else
    {
        g.setColour(textDim);
        g.setFont(Fonts::get().regular(12.5f));
        g.drawText("Play a single open string", juce::Rectangle<int>(area.getX(), (int) scale.getBottom() + 12, area.getWidth(), 18),
                   juce::Justification::centred, false);
    }
}

// =============================================================================================
// Create Frankenstein
// =============================================================================================
namespace
{
constexpr double kMapLo = 20.0, kMapHi = 20000.0;
}

FrankensteinPanel::FrankensteinPanel(AmpsurdProcessor& p) : proc(p)
{
    for (int i = 0; i < 4; ++i)
    {
        auto& b = sectionButtons[(size_t) i];
        addAndMakeVisible(b);
        b.onClick = [this, i] { proc.setFrankensteinSections(i + 2); };
        b.setTooltip("Number of sections (amps) across the spectrum");
    }
    addAndMakeVisible(exitButton);
    exitButton.onClick = [this] { proc.setFrankenstein(false); };
    exitButton.setTooltip("Back to the normal blend (faders)");
    widthSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    widthSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 56, 20);
    addAndMakeVisible(widthSlider);
    widthAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(p.params, "frankWidth", widthSlider);
    widthSlider.textFromValueFunction = [](double v) { return juce::String(juce::roundToInt(v)) + " %"; };
    widthSlider.updateText();
    widthSlider.setTooltip("How gradually one amp hands over to the next: 0 % = abrupt, 90 % = smooth morph");
    for (auto* b : { &toneButton, &notesButton }) addAndMakeVisible(*b);
    toneButton.onClick = [this] { setParamValue(proc, "frankMode", 0.0f); };
    notesButton.onClick = [this] { setParamValue(proc, "frankMode", 1.0f); };
    toneButton.setTooltip("TONE: every note goes through all amps; each amp plays its part of the SOUND's spectrum");
    notesButton.setTooltip("NOTES: the guitar is split before the amps; each NOTE RANGE is played through its own amp "
                           "(low notes -> left section, high notes -> right section)");
}

juce::Rectangle<float> FrankensteinPanel::bandArea() const
{
    const auto m = mapArea();
    return { m.getX(), m.getBottom() + 4.0f, m.getWidth(), 12.0f };
}

juce::Rectangle<float> FrankensteinPanel::mapArea() const
{
    return getLocalBounds().toFloat().reduced(16.0f, 0.0f).withTrimmedTop(52.0f).withTrimmedBottom(46.0f);
}

float FrankensteinPanel::xForHz(double hz) const
{
    const auto m = mapArea();
    return m.getX() + m.getWidth() * (float) (std::log(hz / kMapLo) / std::log(kMapHi / kMapLo));
}

double FrankensteinPanel::hzForX(float x) const
{
    const auto m = mapArea();
    return kMapLo * std::pow(kMapHi / kMapLo, (double) juce::jlimit(0.0f, 1.0f, (x - m.getX()) / m.getWidth()));
}

void FrankensteinPanel::resized()
{
    auto r = getLocalBounds().reduced(16, 12).removeFromTop(26);
    exitButton.setBounds(r.removeFromRight(64));
    r.removeFromRight(20);
    widthSlider.setBounds(r.removeFromRight(170));
    r.removeFromRight(56);
    for (int i = 3; i >= 0; --i)
    {
        sectionButtons[(size_t) i].setBounds(r.removeFromRight(30));
        r.removeFromRight(4);
    }
    r.removeFromRight(76);
    notesButton.setBounds(r.removeFromRight(62));
    r.removeFromRight(4);
    toneButton.setBounds(r.removeFromRight(56));
}

int FrankensteinPanel::dividerAt(juce::Point<float> p) const
{
    const auto m = mapArea();
    if (p.y < m.getY() - 4 || p.y > m.getBottom() + 4) return -1;
    int best = -1;
    float bestD = 8.0f;
    for (int j = 0; j < layout.numVisible - 1; ++j)
    {
        const float d = std::abs(p.x - xForHz(layout.visibleDividersHz[(size_t) j]));
        if (d < bestD) { bestD = d; best = j; }
    }
    return best;
}

void FrankensteinPanel::paint(juce::Graphics& g)
{
    g.setColour(line);
    g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(sectionBorder * 0.5f), 3.0f, sectionBorder);
    drawLabel(g, "FRANKENSTEIN", { 16, 12, 200, 26 }, accent, juce::Justification::centredLeft, 11.5f);
    drawLabel(g, "SECTIONS", { sectionButtons[0].getX() - 76, 12, 70, 26 }, textDim, juce::Justification::centredRight);
    drawLabel(g, "SPLIT", { toneButton.getX() - 50, 12, 44, 26 }, textDim, juce::Justification::centredRight);
    drawLabel(g, "WIDTH", { widthSlider.getX() - 56, 12, 50, 26 }, textDim, juce::Justification::centredRight);

    const auto m = mapArea();
    g.setColour(line);
    g.drawRect(m, 1.0f);

    // overlap zones (hatched), where two amps blend
    for (int j = 0; j < layout.numVisible - 1; ++j)
    {
        const float x0 = xForHz(layout.crossoverHz[(size_t) (2 * j)]), x1 = xForHz(layout.crossoverHz[(size_t) (2 * j + 1)]);
        if (x1 - x0 < 2.0f) continue;
        juce::Graphics::ScopedSaveState ss(g);
        g.reduceClipRegion(juce::Rectangle<float>(x0, m.getY() + 1, x1 - x0, m.getHeight() - 2).toNearestInt());
        g.setColour(grid.brighter(0.15f));
        for (float x = x0 - m.getHeight(); x < x1; x += 7.0f)
            g.drawLine(x, m.getBottom(), x + m.getHeight(), m.getY(), 1.0f);
    }

    // sections
    for (int i = 0; i < layout.numVisible; ++i)
    {
        const auto& sec = layout.visibleSections[(size_t) i];
        const float x0 = xForHz(sec.loHz), x1 = xForHz(sec.hiHz);
        auto col = juce::Rectangle<float>(x0, m.getY(), x1 - x0, m.getHeight()).reduced(8.0f, 10.0f);
        const auto st = proc.getSlotStatus(sec.slot);
        g.setColour(text);
        g.setFont(Fonts::get().semibold(28.0f));
        g.drawText(juce::String(sec.slot + 1), col.removeFromTop(40.0f), juce::Justification::centred, false);
        g.setFont(Fonts::get().medium(13.0f));
        g.setColour(textDim);
        g.drawFittedText(st.fileName, col.removeFromTop(54.0f).toNearestInt(), juce::Justification::centredTop, 3, 1.0f);
    }

    // dividers
    for (int j = 0; j < layout.numVisible - 1; ++j)
    {
        const float x = xForHz(layout.visibleDividersHz[(size_t) j]);
        const bool merged = layout.dividerIsMerged[(size_t) j];
        const bool hot = j == hoverDivider || j == dragDivider;
        g.setColour(merged ? textFaint : text);
        if (merged)
        {
            for (float y = m.getY(); y < m.getBottom(); y += 8.0f)
                g.fillRect(x - 0.5f, y, 1.0f, 4.0f);
        }
        else
        {
            g.fillRect(x - (hot ? 1.5f : 1.0f), m.getY(), hot ? 3.0f : 2.0f, m.getHeight());
            g.fillRoundedRectangle(x - 5.0f, m.getY() - 6.0f, 10.0f, 12.0f, 2.0f);
        }
        const double hz = layout.visibleDividersHz[(size_t) j];
        const juce::String lbl = hz >= 1000.0 ? juce::String(hz / 1000.0, 2) + " kHz" : juce::String(juce::roundToInt(hz)) + " Hz";
        g.setFont(Fonts::get().medium(11.5f));
        g.drawText(lbl, juce::Rectangle<float>(x - 40.0f, m.getBottom() - 18.0f, 80.0f, 14.0f), juce::Justification::centred, false);
    }

    // live note band: the spectrum of what is played (clean guitar), the played note marked
    {
        const auto b = bandArea();
        g.setColour(raised);
        g.fillRect(b);
        for (int i = 0; i < (int) spectrum.size(); ++i)
        {
            const float v = spectrum[(size_t) i];
            if (v <= 0.0f) continue;
            g.setColour(textDim.withAlpha(juce::jlimit(0.0f, 1.0f, v)));
            g.fillRect(b.getX() + (float) i, b.getY(), 1.0f, b.getHeight());
        }
        if (noteHz > 0.0f)
        {
            const float x = xForHz(noteHz);
            g.setColour(text);
            g.fillRect(x - 1.0f, b.getY() - 3.0f, 2.0f, b.getHeight() + 6.0f);
            g.setFont(Fonts::get().semibold(11.0f));
            const auto lr = juce::Rectangle<float>(x + 5.0f, b.getY() - 1.0f, 90.0f, b.getHeight() + 2.0f);
            g.setColour(background.withAlpha(0.85f));
            g.fillRect(lr.withWidth(juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), noteName) + 6.0f));
            g.setColour(text);
            g.drawText(noteName, lr.translated(3.0f, 0.0f), juce::Justification::centredLeft, false);
        }
    }

    // frequency axis
    g.setFont(Fonts::get().regular(11.0f));
    g.setColour(textDim);
    const float axisY = bandArea().getBottom();
    for (double f : { 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0 })
    {
        const float x = xForHz(f);
        g.fillRect(x - 0.5f, axisY, 1.0f, 4.0f);
        g.drawText(f >= 1000 ? juce::String((int) (f / 1000)) + "k" : juce::String((int) f),
                   juce::Rectangle<float>(x - 20.0f, axisY + 5.0f, 40.0f, 13.0f), juce::Justification::centred, false);
    }

    // sections beyond the available amps are simply not offered; "hidden" = a section whose amp is muted
    const int hidden = juce::jmin(juce::jlimit(2, 5, (int) std::lround(proc.params.getRawParameterValue("frankSections")->load())),
                                  juce::jmax(2, availableAmps)) - layout.numVisible;
    g.setFont(Fonts::get().regular(11.5f));
    g.setColour(textDim);
    const juce::String hint = layout.numVisible == 0 ? juce::String("All amps used here are muted or empty")
                            : hidden > 0 ? juce::String(hidden) + " section(s) hidden (muted or empty amp)"
                                         : juce::String("Drag a divider to move the hand-over. Click a section to choose its amp.");
    g.drawFittedText(hint, juce::Rectangle<float>(130.0f, 12.0f, (float) toneButton.getX() - 50.0f - 136.0f, 26.0f).toNearestInt(),
                     juce::Justification::centredLeft, 2, 0.9f);
}

void FrankensteinPanel::refresh()
{
    const auto l = proc.getFrankensteinLayout();
    const int K = juce::jlimit(2, 5, (int) std::lround(proc.params.getRawParameterValue("frankSections")->load()));
    // only as many sections as there are loaded, unmuted amps (the stored choice comes back with more amps)
    int avail = 0;
    for (int s = 0; s < AmpsurdProcessor::kNumSlots; ++s) avail += proc.isSlotAudible(s) ? 1 : 0;
    const int usable = juce::jmax(2, avail);
    for (int i = 0; i < 4; ++i)
    {
        auto& b = sectionButtons[(size_t) i];
        b.setEnabled(avail >= 2 && i + 2 <= usable);
        b.setToggleState(i + 2 == juce::jmin(K, usable), juce::dontSendNotification);
    }
    availableAmps = avail;
    // repaint the map only when the layout really changed (no constant redrawing / flicker)
    const bool changed = std::memcmp(&l.crossoverHz, &layout.crossoverHz, sizeof(l.crossoverHz)) != 0 || l.numVisible != layout.numVisible
                         || std::memcmp(&l.visibleDividersHz, &layout.visibleDividersHz, sizeof(l.visibleDividersHz)) != 0
                         || l.dividerIsMerged != layout.dividerIsMerged;
    bool slotsChanged = false;
    for (int i = 0; i < l.numVisible; ++i) slotsChanged = slotsChanged || l.visibleSections[(size_t) i].slot != layout.visibleSections[(size_t) i].slot;
    layout = l;
    const bool notes = paramValue(proc, "frankMode") > 0.5f;
    toneButton.setToggleState(!notes, juce::dontSendNotification);
    notesButton.setToggleState(notes, juce::dontSendNotification);
    if (changed || slotsChanged) repaint();

    // note band: spectrum of the clean guitar per pixel column, relative to its loudest part
    std::vector<float> mags;
    double binHz = 1.0;
    proc.getInputSpectrum(mags, binHz);
    const auto b = bandArea();
    spectrum.assign((size_t) b.getWidth(), 0.0f);
    float peak = -200.0f;
    for (auto v : mags) peak = std::max(peak, v);
    if (peak > -75.0f)
        for (int i = 0; i < (int) spectrum.size(); ++i)
        {
            const double f0 = hzForX(b.getX() + (float) i), f1 = hzForX(b.getX() + (float) i + 1.0f);
            const int k0 = juce::jlimit(1, (int) mags.size() - 1, (int) (f0 / binHz)), k1 = juce::jlimit(k0, (int) mags.size() - 1, (int) (f1 / binHz));
            float m = -200.0f;
            for (int k = k0; k <= k1; ++k) m = std::max(m, mags[(size_t) k]);
            spectrum[(size_t) i] = juce::jlimit(0.0f, 1.0f, (m - (peak - 45.0f)) / 45.0f); // the top 45 dB
        }
    const auto res = proc.analyseTuner();
    noteHz = res.valid && peak > -75.0f ? (float) res.frequencyHz : 0.0f;
    noteName = noteHz > 0.0f ? juce::String(res.noteName()) + juce::String(res.octave()) + "  " + juce::String(juce::roundToInt(noteHz)) + " Hz" : juce::String();
    repaint(bandArea().expanded(4.0f, 4.0f).withRight((float) getWidth()).toNearestInt());
}

void FrankensteinPanel::mouseMove(const juce::MouseEvent& e)
{
    const int d = dividerAt(e.position);
    hoverDivider = (d >= 0 && !layout.dividerIsMerged[(size_t) d]) ? d : -1;
    setMouseCursor(hoverDivider >= 0 ? juce::MouseCursor::LeftRightResizeCursor
                   : mapArea().contains(e.position) ? juce::MouseCursor::PointingHandCursor
                                                    : juce::MouseCursor::NormalCursor);
}

void FrankensteinPanel::mouseDown(const juce::MouseEvent& e)
{
    const int d = dividerAt(e.position);
    if (d >= 0 && !layout.dividerIsMerged[(size_t) d])
    {
        dragDivider = d;
        dragParam = layout.visibleSections[(size_t) d + 1].sourceIndex - 1; // boundary below section k = divider k-1
        if (auto* p = proc.params.getParameter("frankDiv" + juce::String(dragParam + 1))) p->beginChangeGesture();
        return;
    }
    if (!mapArea().contains(e.position)) return;
    for (int i = 0; i < layout.numVisible; ++i)
        if (e.position.x >= xForHz(layout.visibleSections[(size_t) i].loHz) && e.position.x < xForHz(layout.visibleSections[(size_t) i].hiHz))
            chooseAmpForSection(i);
}

void FrankensteinPanel::mouseDrag(const juce::MouseEvent& e)
{
    if (dragDivider < 0 || dragParam < 0) return;
    // Limits come only from the VISIBLE neighbouring dividers (1/6 octave apart). Boundaries of hidden
    // sections (muted / empty amps) never block the drag: they are pushed along, keeping their order.
    const int K = juce::jlimit(2, 5, (int) std::lround(proc.params.getRawParameterValue("frankSections")->load()));
    const double gap = std::pow(2.0, 1.0 / 6.0);
    double lo = 30.0, hi = 16000.0;
    if (dragDivider > 0) lo = layout.visibleDividersHz[(size_t) dragDivider - 1] * gap;
    if (dragDivider < layout.numVisible - 2) hi = layout.visibleDividersHz[(size_t) dragDivider + 1] / gap;
    const double hz = juce::jlimit(lo, juce::jmax(lo, hi), hzForX(e.position.x));
    auto div = [this](int k) { return (double) proc.params.getRawParameterValue("frankDiv" + juce::String(k + 1))->load(); };
    auto setDiv = [this](int k, double v) {
        if (auto* p = proc.params.getParameter("frankDiv" + juce::String(k + 1)))
            p->setValueNotifyingHost(p->convertTo0to1((float) juce::jlimit(30.0, 16000.0, v)));
    };
    setDiv(dragParam, hz);
    const double step = std::pow(2.0, 1.0 / 12.0);
    for (int k = dragParam + 1; k < K - 1; ++k) // hidden boundaries above: keep them above
        if (div(k) < div(k - 1) * step) setDiv(k, div(k - 1) * step);
    for (int k = dragParam - 1; k >= 0; --k)    // and below
        if (div(k) > div(k + 1) / step) setDiv(k, div(k + 1) / step);
    refresh();
}

void FrankensteinPanel::mouseUp(const juce::MouseEvent&)
{
    if (dragParam >= 0)
        if (auto* p = proc.params.getParameter("frankDiv" + juce::String(dragParam + 1))) p->endChangeGesture();
    dragDivider = dragParam = -1;
}

void FrankensteinPanel::chooseAmpForSection(int visibleIndex)
{
    const int k = layout.visibleSections[(size_t) visibleIndex].sourceIndex;
    juce::PopupMenu menu;
    menu.addSectionHeader("Section " + juce::String(visibleIndex + 1) + " plays:");
    for (int s = 0; s < AmpsurdProcessor::kNumSlots; ++s)
    {
        const auto st = proc.getSlotStatus(s);
        const bool usable = st.state == AmpsurdProcessor::SlotState::loaded;
        menu.addItem(s + 1, juce::String(s + 1) + "   " + (usable ? st.fileName : juce::String("(empty)")), usable,
                     s == layout.visibleSections[(size_t) visibleIndex].slot);
    }
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition(), [this, k](int r) {
        if (r > 0)
            if (auto* p = proc.params.getParameter("frankAmp" + juce::String(k + 1)))
            {
                p->beginChangeGesture();
                p->setValueNotifyingHost(p->convertTo0to1((float) (r - 1)));
                p->endChangeGesture();
            }
    });
}

// =============================================================================================
// =============================================================================================
// Meters, master
// =============================================================================================
void LevelMeter::setPeak(float linear)
{
    const float v = linear > level ? linear : level * 0.82f;
    if (v > hold) { hold = v; holdCount = 30; }
    else if (--holdCount <= 0) hold *= 0.9f;
    if (std::abs(v - level) > 1e-4f || holdCount == 29) repaint();
    level = v;
}

void LevelMeter::paint(juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour(line);
    g.drawRect(r, 1.0f);
    auto toX = [&](float lin) {
        const float db = juce::Decibels::gainToDecibels(lin, -60.0f);
        return r.getX() + r.getWidth() * juce::jlimit(0.0f, 1.0f, (db + 60.0f) / 60.0f);
    };
    g.setColour(textDim);
    g.fillRect(juce::Rectangle<float>(r.getX(), r.getY() + 1.0f, toX(level) - r.getX(), r.getHeight() - 2.0f));
    g.setColour(text);
    g.fillRect(toX(hold) - 1.0f, r.getY(), 2.0f, r.getHeight());
}

MasterPanel::MasterPanel(AmpsurdProcessor& p) : proc(p), gate(p)
{
    addAndMakeVisible(gate);
    for (auto* s : { &inputSlider, &outputSlider })
    {
        s->setSliderStyle(juce::Slider::LinearHorizontal);
        s->setTextBoxStyle(juce::Slider::TextBoxRight, false, 64, 20);
        addAndMakeVisible(*s);
    }
    inAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(p.params, "input", inputSlider);
    outAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(p.params, "output", outputSlider);
    for (auto* s : { &inputSlider, &outputSlider })
    {
        s->textFromValueFunction = [](double v) { return (v > 0 ? "+" : "") + juce::String(v, 1) + " dB"; };
        s->updateText();
        s->setDoubleClickReturnValue(true, 0.0);
    }
    addAndMakeVisible(inMeter);
    addAndMakeVisible(outMeterL);
    addAndMakeVisible(outMeterR);
    outMeterL.setTooltip("Output, left channel");
    outMeterR.setTooltip("Output, right channel");
    bypassButton.setClickingTogglesState(true);
    addAndMakeVisible(bypassButton);
    bypassAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.params, "bypass", bypassButton);
    addAndMakeVisible(muteButton);
    muteButton.getProperties().set("redWhenOn", true);
    muteButton.onClick = [this] { proc.setOutputMuted(!proc.isOutputMuted()); muteButton.setToggleState(proc.isOutputMuted(), juce::dontSendNotification); };
    muteButton.setTooltip("MUTE: the whole output to silence (amps, effects and the player). Red = muted. Never saved with a preset");
    gateButton.setClickingTogglesState(true);
    addAndMakeVisible(gateButton);
    gateAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.params, "gateOn", gateButton);
    gateButton.setTooltip("Noise gate on/off (its meter, THRESHOLD and DECAY are right above)");
    addAndMakeVisible(frankButton);
    frankButton.onClick = [this] { if (onFrankClick) onFrankClick(); else proc.setFrankenstein(!proc.isFrankensteinOn()); };
    frankButton.setTooltip("Split the spectrum between the amps: e.g. lows from one amp, mids from another, highs from a third");
    if (AmpsurdProcessor::hasRootModule())
    {
        addAndMakeVisible(rootButton);
        rootButton.onClick = [this] { if (onRootClick) onRootClick(); };
        rootButton.setTooltip("ROOT (experimental): makes the lowest note of a power chord deeper. Lit = on");
    }
    if (AmpsurdProcessor::hasDoublerModule())
    {
        addAndMakeVisible(doublerButton);
        doublerButton.onClick = [this] { if (onDoublerClick) onDoublerClick(); };
        doublerButton.setTooltip("DOUBLER (experimental): double tracking - second takes of your guitar left and right. Lit = on");
    }
    addAndMakeVisible(enhanceButton);
    enhanceButton.onClick = [this] { if (onEnhanceClick) onEnhanceClick(); };
    addAndMakeVisible(monoButton);
    monoButton.getProperties().set("redWhenOn", true); // clearly lit: the output is mono
    monoButton.onClick = [this] { proc.setMonoCheck(!proc.isMonoCheckOn()); refresh(); };
    monoButton.setTooltip(juce::JUCEApplicationBase::isStandaloneApp()
                              ? "MONO: hear the mix in mono to check it (only what you hear - not in recordings, not saved). Red = on"
                              : "MONO: the plugin's output in mono to check the mix (also what the DAW records). Not saved. Red = on");
    enhanceButton.setTooltip("ENHANCE: quick help for a dull tone - clearer highs, a clearer pick attack, less boom. Lit = on");
    inputSlider.setTooltip("Input level into all five amps (how hard they are driven)");
    addChildComponent(inputHint);
    inputHint.setColour(juce::TextButton::textColourOffId, colours::accent);
    inputHint.onClick = [this] {
        proc.setGuitarInput(1 - proc.getGuitarInput());
        otherInputOnly = 0;
        inputHint.setVisible(false);
        inputSlider.setVisible(true);
        inMeter.setVisible(true);
    };
    outputSlider.setTooltip("Output level. AMPSURD never outputs above -1 dBFS");
}

void MasterPanel::resized()
{
    gate.setBounds(getLocalBounds().removeFromTop(kGateRowH));
    const auto row = controlsRow();
    const int mid = row.getCentreY();
    auto r = row.reduced(16, 0);
    auto block = [&](juce::Slider& s, LevelMeter& m) {
        auto b = r.removeFromLeft(212); // narrower since DOUBLER, MUTE, ENHANCE and MONO joined the buttons on the right
        b.removeFromLeft(56);
        auto sl = b.removeFromLeft(108); // the value is shown inside the slider: it needs this much to keep a usable track
        s.setBounds(sl.withSizeKeepingCentre(sl.getWidth(), 24));
        b.removeFromLeft(12);
        m.setBounds(b.withSizeKeepingCentre(b.getWidth(), 6));
        r.removeFromLeft(14);
    };
    block(inputSlider, inMeter);
    inputHint.setBounds(inputSlider.getX(), mid - 14, inMeter.getRight() - inputSlider.getX(), 28);
    block(outputSlider, outMeterL);
    // output: left above right (two thin bars), so a louder side is visible at a glance
    const auto ob = outMeterL.getBounds();
    outMeterL.setBounds(ob.getX() + 12, mid - 6, ob.getWidth() - 12, 5);
    outMeterR.setBounds(ob.getX() + 12, mid + 1, ob.getWidth() - 12, 5);
    r.removeFromLeft(66); // room for the LIMIT indicator next to the output meter (with the 14 px gap: 80 >= 8 + 66)
    monoButton.setBounds(r.removeFromLeft(50).withSizeKeepingCentre(50, 28));
    r.removeFromLeft(6);
    frankButton.setBounds(r.removeFromLeft(108).withSizeKeepingCentre(108, 28));
    r.removeFromLeft(6);
    if (AmpsurdProcessor::hasRootModule())
    {
        rootButton.setBounds(r.removeFromLeft(60).withSizeKeepingCentre(60, 28));
        r.removeFromLeft(6);
    }
    if (AmpsurdProcessor::hasDoublerModule())
    {
        doublerButton.setBounds(r.removeFromLeft(78).withSizeKeepingCentre(78, 28));
        r.removeFromLeft(6);
    }
    enhanceButton.setBounds(r.removeFromLeft(78).withSizeKeepingCentre(78, 28));
    r.removeFromLeft(6);
    gateButton.setBounds(r.removeFromLeft(58).withSizeKeepingCentre(58, 28));
    r.removeFromLeft(6);
    bypassButton.setBounds(r.removeFromLeft(70).withSizeKeepingCentre(70, 28));
    r.removeFromLeft(6);
    muteButton.setBounds(r.removeFromLeft(58).withSizeKeepingCentre(58, 28));
}

void MasterPanel::paint(juce::Graphics& g)
{
    g.setColour(line);
    g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(sectionBorder * 0.5f), 3.0f, sectionBorder);
    g.setColour(grid);
    g.fillRect(16.0f, (float) kGateRowH, (float) getWidth() - 32.0f, 1.0f); // gate strip | controls
    const auto row = controlsRow();
    drawLabel(g, "INPUT", { 16, row.getY(), 60, row.getHeight() }, textDim);
    drawLabel(g, "OUTPUT", { outputSlider.getX() - 56, row.getY(), 54, row.getHeight() }, textDim);

    // safety limiter: shown as text, never only by colour
    drawLabel(g, "L", { outMeterL.getX() - 11, outMeterL.getY() - 3, 9, 11 }, textDim, juce::Justification::centredLeft, 8.5f);
    drawLabel(g, "R", { outMeterR.getX() - 11, outMeterR.getY() - 3, 9, 11 }, textDim, juce::Justification::centredLeft, 8.5f);
    const auto lim = juce::Rectangle<int>(outMeterL.getRight() + 8, row.getCentreY() - 8, 66, 16);
    if (limitHold > 0)
    {
        g.setColour(onFill);
        g.fillRoundedRectangle(lim.toFloat(), 2.0f);
        drawLabel(g, "LIMIT " + juce::String(-limitDb, 1), lim, onText, juce::Justification::centred, 10.5f);
    }
    else
        drawLabel(g, "LIMIT", lim, textFaint, juce::Justification::centred, 10.5f);

}

void MasterPanel::refresh()
{
    gate.refresh();
    inMeter.setPeak(proc.getAndResetInputPeak());
    {
        // "Guitar on input 2?": the other input has a signal (above -40 dBFS) while the guitar input is
        // silent (below -60 dBFS) for 1 s; stays 5 s after the signal stops, gone once the guitar input
        // has a signal or after a click
        const float sel = proc.getAndResetSelectedInputRawPeak(), other = proc.getAndResetOtherInputRawPeak();
        const int gi = proc.getGuitarInput();
        if (sel > 0.003f) otherInputOnly = 0;
        else if (other > 0.01f && sel < 0.001f) otherInputOnly = juce::jmin(otherInputOnly + 1, 30 + 150);
        else if (otherInputOnly > 0) --otherInputOnly;
        if (gi != shownGuitarInput)
        {
            shownGuitarInput = gi;
            const juce::String n(2 - gi); // the other input's number
            inputHint.setButtonText("GUITAR ON INPUT " + n + "?  USE INPUT " + n);
            inputHint.setTooltip("Only interface input " + n + " has a signal. Click to take the guitar from input " + n
                                 + " (settings menu: Guitar input).");
            inMeter.setTooltip("Guitar input level (interface input " + juce::String(gi + 1) + ")");
        }
        // not when the other input is the player's INPUT 2 (a mic, a keyboard...: a signal there is wanted)
        const bool input2InUse = (proc.getPlayer() != nullptr && proc.getPlayer()->isInput2Available()) || proc.isTwoPlayersOn();
        const bool showHint = otherInputOnly > 30 && proc.hasSecondInput() && !input2InUse;
        if (showHint != inputHint.isVisible())
        {
            // the hint takes the place of the INPUT slider and meter while it is shown
            inputHint.setVisible(showHint);
            inputSlider.setVisible(!showHint);
            inMeter.setVisible(!showHint);
        }
    }
    proc.getAndResetOutputPeak();
    outMeterL.setPeak(proc.getAndResetOutputPeakL());
    outMeterR.setPeak(proc.getAndResetOutputPeakR());
    const float gr = proc.getAndResetLimiterReductionDb();
    const int oldHold = limitHold;
    if (gr > 0.05f) { limitDb = juce::jmax(gr, limitHold > 0 ? limitDb : 0.0f); limitHold = 30; }
    else if (limitHold > 0) --limitHold;
    frankButton.setToggleState(proc.isFrankensteinOn() && !proc.isTwoPlayersOn(), juce::dontSendNotification);
    frankButton.setEnabled(!proc.isTwoPlayersOn()); // TWO PLAYERS: no Frankenstein (each player's amps are blended)
    rootButton.setToggleState(proc.isRootOn(), juce::dontSendNotification);
    doublerButton.setToggleState(proc.isDoublerOn(), juce::dontSendNotification);
    enhanceButton.setToggleState(proc.isEnhanceOn(), juce::dontSendNotification);
    monoButton.setToggleState(proc.isMonoCheckOn(), juce::dontSendNotification);
    muteButton.setToggleState(proc.isOutputMuted(), juce::dontSendNotification);
    if (limitHold != oldHold || limitHold > 0) repaint();
}

// =============================================================================================
// Header
// =============================================================================================
HeaderBar::HeaderBar(AmpsurdProcessor& p) : proc(p)
{
    logo = juce::Drawable::createFromImageData(BinaryData::ampsurd_logo_svg, (size_t) BinaryData::ampsurd_logo_svgSize);
    for (auto* b : { &presetButton, &saveButton, &saveAsButton, &settingsButton })
        addAndMakeVisible(*b);
    presetButton.onClick = [this] { showPresetMenu(); };
    saveButton.onClick = [this] { save(false); };
    saveAsButton.onClick = [this] { save(true); };
    saveAsButton.setTooltip("Save the preset, or a pack with its NAM captures and IRs");
    settingsButton.onClick = [this] { showSettings(); };
    presetButton.setTooltip("Presets store the complete rig: captures, mix, EQ, alignment and master");
    settingsButton.setTooltip("Settings");
    addAndMakeVisible(matchButton);
    matchButton.onClick = [this] { if (onMatchTone) onMatchTone(); };
    matchButton.setTooltip("Find the capture, INPUT, IR and EQ closest to a recorded guitar sound (and record your own guitar)");

    for (juce::TextButton* b : { (juce::TextButton*) &undoButton, (juce::TextButton*) &redoButton, &aButton, &bButton, &copyAbButton })
    {
        addAndMakeVisible(*b);
        b->setWantsKeyboardFocus(false);
    }
    undoButton.onClick = [this] { proc.undo(); refresh(); };
    redoButton.onClick = [this] { proc.redo(); refresh(); };
    aButton.onClick = [this] { proc.selectAb(0); refresh(); };
    bButton.onClick = [this] { proc.selectAb(1); refresh(); };
    copyAbButton.onClick = [this] { proc.copyAbToOther(); refresh(); };
   #if JUCE_MAC
    undoButton.setTooltip("Undo (Cmd+Z): the last step, whatever it was - a change of the sound, a recording, BOUNCE, deleting a track");
    redoButton.setTooltip("Redo (Cmd+Shift+Z or Cmd+Y)");
   #else
    undoButton.setTooltip("Undo (Ctrl+Z): the last step, whatever it was - a change of the sound, a recording, BOUNCE, deleting a track");
    redoButton.setTooltip("Redo (Ctrl+Y)");
   #endif
    aButton.setTooltip("A / B compare: two complete rigs of this session. Switch between them to compare");
    bButton.setTooltip("A / B compare: B starts as a copy of A the first time");
    copyAbButton.setTooltip("Copy the rig you hear now to the other side (A -> B or B -> A)");
}

void HeaderBar::resized()
{
    auto r = getLocalBounds().reduced(24, 12);
    settingsButton.setBounds(r.removeFromRight(32));
    r.removeFromRight(10);
    saveAsButton.setBounds(r.removeFromRight(80));
    r.removeFromRight(8);
    saveButton.setBounds(r.removeFromRight(64));
    r.removeFromRight(12);
    presetButton.setBounds(r.removeFromRight(190));
    r.removeFromRight(64); // "PRESET" label
    matchButton.setBounds(r.removeFromRight(104)); // MATCH TONE (owner 2026-12-25)
    r.removeFromRight(12);
    copyAbButton.setBounds(r.removeFromRight(84));
    r.removeFromRight(6);
    bButton.setBounds(r.removeFromRight(32));
    r.removeFromRight(4);
    aButton.setBounds(r.removeFromRight(32));
    r.removeFromRight(10);
    redoButton.setBounds(r.removeFromRight(32));
    r.removeFromRight(6);
    undoButton.setBounds(r.removeFromRight(32));
}

void DiskButton::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    getLookAndFeel().drawButtonBackground(g, *this, findColour(juce::TextButton::buttonColourId), highlighted, down);
    // a floppy disk: body with a cut corner, the shutter at the top, the label below
    const auto r = getLocalBounds().toFloat().withSizeKeepingCentre(12.0f, 12.0f);
    juce::Path body;
    body.startNewSubPath(r.getX(), r.getY());
    body.lineTo(r.getRight() - 3.0f, r.getY());
    body.lineTo(r.getRight(), r.getY() + 3.0f);
    body.lineTo(r.getRight(), r.getBottom());
    body.lineTo(r.getX(), r.getBottom());
    body.closeSubPath();
    g.setColour(isEnabled() ? (highlighted ? colours::text : colours::textDim) : colours::textFaint);
    g.strokePath(body, juce::PathStrokeType(1.3f));
    g.fillRect(r.getX() + 3.0f, r.getY() + 0.5f, 5.0f, 3.5f);                        // the shutter
    g.drawRect(r.getX() + 2.5f, r.getY() + 7.0f, r.getWidth() - 5.0f, 4.5f, 1.0f); // the label
}

void ArrowButton::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    getLookAndFeel().drawButtonBackground(g, *this, findColour(juce::TextButton::buttonColourId), highlighted, down);
    // curved arrow: an arc with an arrow head at its end (mirrored for redo)
    auto r = getLocalBounds().toFloat().reduced(9.0f, 8.0f);
    const float cx = r.getCentreX(), cy = r.getCentreY() + 1.5f, rad = r.getHeight() * 0.42f;
    juce::Path arc;
    arc.addCentredArc(cx, cy, rad, rad, 0.0f, -2.1f, 0.9f, true);
    juce::Path head;
    const float hx = cx + rad * std::sin(-2.1f), hy = cy - rad * std::cos(-2.1f);
    head.addTriangle(hx - 4.0f, hy - 0.5f, hx + 2.0f, hy - 5.0f, hx + 2.5f, hy + 2.5f);
    if (redo)
    {
        const auto flip = juce::AffineTransform::scale(-1.0f, 1.0f, cx, cy);
        arc.applyTransform(flip);
        head.applyTransform(flip);
    }
    g.setColour(isEnabled() ? colours::text : colours::textFaint);
    g.strokePath(arc, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.fillPath(head);
}

juce::Rectangle<float> HeaderBar::logoArea() const
{
    // the logo (10483 x 2136: capitals 1510 high, the "p" stem 626 below them) as large as fits before PLAYER /
    // REC (x 210): 176 px wide, the capitals centred on the buttons' middle line (y 28), the stem below
    constexpr float w = 176.0f, h = w * 2135.9f / 10483.2f, capsAbove = h * 1510.0f / 2135.9f;
    return { 24.0f, 28.0f - capsAbove * 0.5f, w, h };
}

void HeaderBar::paint(juce::Graphics& g)
{
    if (logo != nullptr) logo->drawWithin(g, logoArea(), juce::RectanglePlacement::xLeft | juce::RectanglePlacement::yTop, 1.0f);
    else
    {
        g.setColour(accent);
        g.setFont(Fonts::get().semibold(24.0f).withExtraKerningFactor(0.16f));
        g.drawText("AMPSURD", getLocalBounds().reduced(24, 0), juce::Justification::centredLeft, false);
    }
    drawLabel(g, "PRESET", { presetButton.getX() - 60, 0, 54, getHeight() }, textDim, juce::Justification::centredRight);
    if (status.isNotEmpty()) // MIDI learn / last footswitch action, under the buttons
    {
        g.setColour(accent);
        g.setFont(Fonts::get().regular(11.0f));
        g.drawText(status, juce::Rectangle<int>(undoButton.getX(), undoButton.getBottom() + 1, presetButton.getRight() - undoButton.getX(), 12),
                   juce::Justification::centredLeft, true);
    }

    // preset name inside its button (left aligned, with a small caret)
    auto pr = presetButton.getBounds().reduced(12, 0);
    g.setColour(text);
    g.setFont(Fonts::get().medium(13.0f));
    g.drawText(presetName, pr.withTrimmedRight(18), juce::Justification::centredLeft, true);
    juce::Path caret;
    const float cx = (float) pr.getRight() - 5.0f, cy = (float) pr.getCentreY();
    caret.addTriangle(cx - 4.0f, cy - 2.0f, cx + 4.0f, cy - 2.0f, cx, cy + 3.0f);
    g.fillPath(caret);

    // settings icon: three thin lines with sliders
    auto sb = settingsButton.getBounds().toFloat().reduced(9.0f, 10.0f);
    g.setColour(text);
    for (int i = 0; i < 3; ++i)
    {
        const float y = sb.getY() + (float) i * sb.getHeight() / 2.0f;
        g.fillRect(sb.getX(), y - 0.5f, sb.getWidth(), 1.0f);
        const float kx = sb.getX() + sb.getWidth() * (i == 1 ? 0.7f : 0.3f);
        g.fillRect(kx - 1.5f, y - 3.0f, 3.0f, 6.0f);
    }
}

void HeaderBar::refresh()
{
    const auto n = proc.getCurrentPresetName();
    if (n != presetName) { presetName = n; repaint(); }
    undoButton.setEnabled(proc.canUndo());
    redoButton.setEnabled(proc.canRedo());
    aButton.setToggleState(proc.getAbSlot() == 0, juce::dontSendNotification);
    bButton.setToggleState(proc.getAbSlot() == 1, juce::dontSendNotification);
    const juce::String ab = proc.getAbSlot() == 0 ? "COPY TO B" : "COPY TO A";
    if (copyAbButton.getButtonText() != ab) copyAbButton.setButtonText(ab);
    const auto st = proc.getMidiStatus();
    if (st != status) { status = st; repaint(); }
}

void HeaderBar::showPresetMenu()
{
    juce::PopupMenu m;
    m.addItem(1, "Init (empty rig)");
    const auto files = proc.listPresets();
    if (!files.isEmpty()) m.addSeparator();
    for (int i = 0; i < files.size(); ++i)
        m.addItem(100 + i, files[i].getFileNameWithoutExtension(), true, files[i] == proc.getCurrentPresetFile());
    m.addSeparator();
    m.addItem(3, "Export pack (preset + captures + IRs)...");
    m.addItem(4, "Import pack...");
    m.addSeparator();
    m.addItem(2, "Open preset folder");
    m.addItem(5, "Open packs folder");
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&presetButton).withMinimumWidth(presetButton.getWidth()),
                    [this, files](int r) {
                        if (r == 1) proc.loadInitPreset();
                        else if (r == 2) { proc.getPresetFolder().createDirectory(); proc.getPresetFolder().revealToUser(); }
                        // file dialogs open a moment after the menu has really closed: on macOS a dialog opened from
                        // inside the menu's callback could stay unclickable (tester 2026-10-28, macOS Tahoe)
                        else if (r == 3 || r == 4)
                            juce::Timer::callAfterDelay(150, [sp = juce::Component::SafePointer<HeaderBar>(this), r] {
                                if (sp != nullptr) { if (r == 3) sp->exportPack(); else sp->importPack(); }
                            });
                        else if (r == 5) { proc.getPacksFolder().createDirectory(); proc.getPacksFolder().revealToUser(); }
                        else if (r >= 100 && r - 100 < files.size()) proc.loadPreset(files[r - 100]);
                        refresh();
                    });
}

bool HeaderBar::saveAsFile(const juce::File& f, juce::String& error)
{
    if (f.hasFileExtension(".ampsurdpack")) return proc.exportPack(f, error); // preset + NAMs + IRs + README
    return proc.savePreset(f.hasFileExtension(".ampsurd") ? f : f.withFileExtension(".ampsurd"), &error);
}

void HeaderBar::exportPack()
{
    const auto name = proc.getCurrentPresetName() == "Init" ? juce::String("My rig") : proc.getCurrentPresetName();
    const auto start = juce::File::getSpecialLocation(juce::File::userDesktopDirectory).getChildFile(name + ".ampsurdpack");
    chooser = std::make_unique<juce::FileChooser>("Export AMPSURD pack (preset + captures + IRs)", start, "*.ampsurdpack");
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                             | juce::FileBrowserComponent::warnAboutOverwriting,
                         [this](const juce::FileChooser& fc) {
                             const auto f = fc.getResult();
                             if (f == juce::File()) return;
                             juce::String err;
                             if (proc.exportPack(f, err))
                                 juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "Pack exported",
                                     f.withFileExtension(".ampsurdpack").getFullPathName()
                                         + "\n\nIt contains the preset and the capture / IR files it uses. Share it only when the "
                                           "licences of these files allow it.");
                             else
                                 juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Export pack", err);
                         });
}

void HeaderBar::importPack()
{
    chooser = std::make_unique<juce::FileChooser>("Import AMPSURD pack",
                                                  juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Downloads"), "*.ampsurdpack");
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                         [this](const juce::FileChooser& fc) {
                             const auto f = fc.getResult();
                             if (f == juce::File()) return;
                             juce::String err;
                             if (!proc.importPack(f, err))
                                 juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Import pack", err);
                             refresh();
                         });
}

// AMPSURD amp builder: a folder of recordings named as in the recording sheet -> Documents/AMPSURD/Amps/<name>.ampsurdamp
void HeaderBar::buildAmpDialog()
{
    chooser = std::make_unique<juce::FileChooser>("Folder with the gain captures (.nam) and tone sweeps (.wav)",
                                                  juce::File::getSpecialLocation(juce::File::userDocumentsDirectory));
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this](const juce::FileChooser& fc) {
        const auto folder = fc.getResult();
        if (!folder.isDirectory()) return;
        auto* w = new juce::AlertWindow("Build an AMPSURD amp", "Name of the amp (e.g. My Amp CH3):", juce::MessageBoxIconType::NoIcon, this);
        w->addTextEditor("name", folder.getFileName());
        w->addTextEditor("author", "", "Author (optional):");
        w->addButton("BUILD", 1, juce::KeyPress(juce::KeyPress::returnKey));
        w->addButton("CANCEL", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        w->enterModalState(true, juce::ModalCallbackFunction::create([sp = juce::Component::SafePointer<HeaderBar>(this), w, folder](int result) {
            if (sp == nullptr || result != 1) return;
            const auto name = juce::File::createLegalFileName(w->getTextEditorContents("name").trim());
            const auto author = w->getTextEditorContents("author").trim();
            if (name.isEmpty()) return;
            const auto out = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("AMPSURD").getChildFile("Amps")
                                 .getChildFile(name + ".ampsurdamp");
            juce::Thread::launch([sp, folder, name, author, out] {
                juce::String report, error;
                const bool ok = ampsurd::amp::build(folder, name, author, out, report, error);
                juce::MessageManager::callAsync([sp, ok, report, error, out] {
                    if (sp == nullptr) return;
                    if (ok)
                    {
                        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "AMPSURD amp built",
                            out.getFullPathName() + "\n\nLoad it into a slot like a NAM (LOAD NAM, or drop it on a slot).\n\n" + report);
                        out.revealToUser();
                    }
                    else juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Build an AMPSURD amp", error + "\n\n" + report);
                });
            });
        }), true);
    });
}

void HeaderBar::save(bool saveAs)
{
    const auto current = proc.getCurrentPresetFile();
    if (!saveAs && current.existsAsFile())
    {
        juce::String err;
        if (!proc.savePreset(current, &err))
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Save preset", err);
        refresh();
        return;
    }
    proc.getPresetFolder().createDirectory();
    const auto suggestion = proc.getPresetFolder().getChildFile((proc.getCurrentPresetName() == "Init" ? juce::String("My rig")
                                                                                                       : proc.getCurrentPresetName()) + ".ampsurd");
    // file type .ampsurd = the preset, .ampsurdpack = a pack with the NAM captures and IRs (owner 2026-10-23):
    // two separate "Save as type" entries (Windows) / a Format pop-up (macOS)
    if (hasTypedSaveDialog())
    {
        int type = -1;
        const auto f = showTypedSaveDialog(this, "Save AMPSURD preset or pack", suggestion,
                                           { "AMPSURD preset", "AMPSURD pack with NAMs and IRs" }, { "ampsurd", "ampsurdpack" }, type);
        if (f == juce::File()) return;
        juce::String err;
        const bool ok = saveAsFile(f, err);
        if (!ok)
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Save as", err);
        else if (f.hasFileExtension(".ampsurdpack"))
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "Pack saved",
                f.getFullPathName() + "\n\nIt contains the preset and the capture / IR files it uses. Share it only "
                                      "when the licences of these files allow it.");
        refresh();
        return;
    }
    chooser = std::make_unique<juce::FileChooser>("Save AMPSURD preset (.ampsurd) or pack with NAMs and IRs (.ampsurdpack)", suggestion,
                                                  kSaveAsPatterns);
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                             | juce::FileBrowserComponent::warnAboutOverwriting,
                         [this](const juce::FileChooser& fc) {
                             const auto f = fc.getResult();
                             if (f == juce::File()) return;
                             juce::String err;
                             const bool ok = saveAsFile(f, err);
                             if (!ok)
                                 juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Save as", err);
                             else if (f.hasFileExtension(".ampsurdpack"))
                                 juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "Pack saved",
                                     f.getFullPathName() + "\n\nIt contains the preset and the capture / IR files it uses. Share it only "
                                                           "when the licences of these files allow it.");
                             refresh();
                         });
}

void HeaderBar::showSettings()
{
    juce::PopupMenu m;
    const bool lm = proc.params.getRawParameterValue("levelMatch")->load() > 0.5f;
    m.addItem(1, "Level match (recommended)", true, lm);
    m.addSeparator();
    // input calibration: drive every capture at the level it was recorded at
    const bool cal = proc.isInputCalibrationOn();
    const double dbu = proc.getInterfaceInputDbu();
    m.addItem(10, "Calibrate input to each capture", true, cal);
    juce::PopupMenu levels;
    for (int i = 0; i <= 56; ++i)
    {
        const double v = i * 0.5; // 0 ... +28 dBu
        if (std::fmod(v, 1.0) != 0.0 && (v < 6.0 || v > 22.0)) continue;
        levels.addItem(100 + i, (v > 0 ? "+" : "") + juce::String(v, 1) + " dBu" + (i == 24 ? "  (NAM default)" : ""),
                       true, std::abs(v - dbu) < 0.01);
    }
    m.addSubMenu("My interface's input level: " + juce::String(dbu, 1) + " dBu", levels, true);
    m.addItem(50, "Load A2 captures as Lite (ECO) - like TONE3000", true, proc.isEcoByDefault());
    m.addItem(90, "Build an AMPSURD amp from recordings...");
    {
        // which interface input the guitar is plugged into
        juce::PopupMenu gin;
        const int gi = proc.getGuitarInput();
        if (auto* sa = proc.getStandaloneAudio(); sa != nullptr && !sa->inputNames().isEmpty())
        {
            // standalone: any input of the audio interface, by its name
            const auto names = sa->inputNames();
            const int cur = sa->guitarDeviceInput();
            for (int i = 0; i < names.size() && i < 64; ++i)
                gin.addItem(200 + i, names[i], true, i == cur);
            gin.addSeparator();
            gin.addItem(72, "Audio / MIDI settings...");
            m.addSubMenu("Guitar input: " + (cur >= 0 && cur < names.size() ? names[cur] : juce::String("?")), gin);
        }
        else
        {
            gin.addItem(70, "Input 1", true, gi == 0);
            gin.addItem(71, "Input 2 (e.g. the guitar / INST jack of a Scarlett Solo)" + juce::String(proc.hasSecondInput() ? "" : " - not available here"),
                        proc.hasSecondInput(), gi == 1);
            m.addSubMenu("Guitar input: input " + juce::String(gi + 1), gin);
        }
    }
    m.addSeparator();
    const bool mc = proc.isMultiCoreOn();
    {
        // MIDI: footswitches / controllers (program change selects presets; learn any action to a CC)
        juce::PopupMenu midi;
        midi.addItem(60, "Program Change selects presets (PC 1 = first preset)", true, proc.isProgramChangeOn());
        midi.addItem(61, "Latching footswitches (on / off) - else momentary", true, proc.isFootswitchLatching());
        midi.addSeparator();
        midi.addSectionHeader("MIDI learn (choose, then press the footswitch):");
        const auto& acts = AmpsurdProcessor::midiActions();
        for (int i = 0; i < (int) acts.size(); ++i)
        {
            const int cc = proc.getMidiCcFor(acts[(size_t) i].id);
            midi.addItem(1000 + i, acts[(size_t) i].name + (cc >= 0 ? "    [CC " + juce::String(cc) + "]" : juce::String()), true,
                         proc.getMidiLearnAction() == acts[(size_t) i].id);
        }
        midi.addSeparator();
        if (proc.getMidiLearnAction().isNotEmpty()) midi.addItem(62, "Cancel MIDI learn");
        midi.addItem(63, "Clear all MIDI assignments");
        m.addSubMenu("MIDI footswitch / controller", midi);
        m.addSeparator();
    }
    m.addItem(30, "Show dragon", true, proc.isDragonShown());
    m.addItem(20, "Use several CPU cores" + (mc ? " (" + juce::String(proc.getNumWorkerThreads() + 1) + " in use)" : juce::String()), true, mc);
    m.addSeparator();
    m.addItem(2, "Open preset folder");
   #if JUCE_MAC
    const juce::String fsKeys = "F11 or Ctrl+Cmd+F";
   #else
    const juce::String fsKeys = "F11";
   #endif
    if (onToggleFullScreen)
        m.addItem(95, "Full screen  (" + fsKeys + ", Esc leaves it)", true, isFullScreen && isFullScreen());
    if (onToggleTwoPlayers)
        m.addItem(96, "Two players  (player 2 on input 2, own amps: P1 / P2 on the cards)", true, proc.isTwoPlayersOn());
    m.addItem(41, "Show log (dropouts, problems)...");
    m.addItem(40, "Check for updates...");
    m.addItem(3, "About AMPSURD");
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&settingsButton), [this, lm, cal, dbu](int r) {
        if (r == 1) setParamValue(proc, "levelMatch", lm ? 0.0f : 1.0f);
        if (r == 10) proc.setInputCalibration(!cal, dbu);
        if (r == 20) proc.setMultiCore(!proc.isMultiCoreOn());
        if (r == 30) proc.setDragonShown(!proc.isDragonShown());
        if (r == 50) proc.setEcoByDefault(!proc.isEcoByDefault());
        if (r == 90) juce::Timer::callAfterDelay(150, [sp = juce::Component::SafePointer<HeaderBar>(this)] { if (sp != nullptr) sp->buildAmpDialog(); });
        if (r == 70 || r == 71) proc.setGuitarInput(r - 70);
        if (auto* sa = proc.getStandaloneAudio())
        {
            if (r >= 200 && r < 264) sa->setGuitarDeviceInput(r - 200);
            if (r == 72) sa->showAudioSettings();
        }
        if (r == 60) proc.setProgramChangeOn(!proc.isProgramChangeOn());
        if (r == 61) proc.setFootswitchLatching(!proc.isFootswitchLatching());
        if (r == 62) proc.cancelMidiLearn();
        if (r == 63) proc.clearMidiAssignments();
        if (r >= 1000 && r - 1000 < (int) AmpsurdProcessor::midiActions().size())
            proc.startMidiLearn(AmpsurdProcessor::midiActions()[(size_t) (r - 1000)].id);
        if (r == 41 && onShowLog) onShowLog();
        if (r == 95 && onToggleFullScreen) onToggleFullScreen();
        if (r == 96 && onToggleTwoPlayers) onToggleTwoPlayers();
        if (r == 40)
            ampsurd::checkForUpdates([sp = juce::Component::SafePointer<HeaderBar>(this)](const ampsurd::UpdateInfo& u) {
                const juce::String current = JucePlugin_VersionString;
                if (!u.ok && sp != nullptr) sp->proc.getEventLog().add("UPDATE", "update check failed: " + u.error);
                if (!u.ok)
                    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Check for updates", u.error);
                else if (u.latest.isNotEmpty() && ampsurd::isNewerVersion(u.latest, current))
                    juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::InfoIcon, "AMPSURD " + u.latest + " is available",
                                                       "You have " + current + ". Open the download page?", "Download", "Later", nullptr,
                                                       juce::ModalCallbackFunction::create([url = u.pageUrl](int result) {
                                                           if (result == 1) juce::URL(url).launchInDefaultBrowser();
                                                       }));
                else
                    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "Check for updates",
                                                           "AMPSURD " + current + " is the latest version.");
            });
        if (r >= 100 && r <= 156) proc.setInputCalibration(true, (r - 100) * 0.5);
        if (r == 2) { proc.getPresetFolder().createDirectory(); proc.getPresetFolder().revealToUser(); }
        if (r == 3)
            juce::AlertWindow::showMessageBoxAsync(
                juce::MessageBoxIconType::NoIcon, "AMPSURD " JucePlugin_VersionString,
                juce::String("Five NAM captures, blended into one guitar sound.\n\n"
                "Free software under the GNU AGPLv3.\n"
                "Uses NeuralAmpModelerCore (MIT), JUCE (AGPLv3), the VST3 SDK (MIT), Eigen (MPL-2.0) "
                "the Inter typeface (SIL OFL 1.1) and the \"Big Rusty\" drum samples (CC0 public domain).\n\n"
                "Level match: every capture is measured by AMPSURD and played at the same perceived loudness.\n"
                "Calibrate input: captures that store their recording input level (dBu) are driven exactly as "
                "recorded - set your interface's input level (the dBu that gives 0 dBFS) once.\n"
                "Mix: percentages are kept at a constant overall loudness.\n\n")
                    + juce::String::fromUTF8("Author: Radovan Glov\xc5\x88" "a"));
    });
}

// =============================================================================================
// Dragon
// =============================================================================================
namespace
{
juce::Image loadAsset(const juce::String& file)
{
    for (int k = 0; k < BinaryData::namedResourceListSize; ++k)
        if (file == BinaryData::originalFilenames[k])
        {
            int size = 0;
            if (const char* data = BinaryData::getNamedResource(BinaryData::namedResourceList[k], size))
                return juce::ImageCache::getFromMemory(data, size);
        }
    return {};
}
// eye centre (x, y) and radius per head, 1200 x 800 layout units (tools/dragon/make_dragon.py -> dragon_eyes.txt)
constexpr float kDragonEyes[5][3] = { { 142.89f, 92.89f, 4.6f }, { 383.81f, 142.87f, 4.6f }, { 580.34f, 158.15f, 4.6f },
                                      { 833.16f, 150.34f, 4.6f }, { 1072.47f, 180.07f, 4.6f } };
} // namespace

DragonLayer::DragonLayer()
{
    body = loadAsset("dragon_body.png");
    for (int i = 0; i < 5; ++i)
    {
        heads[(size_t) i][0] = loadAsset("dragon_head" + juce::String(i + 1) + "_asleep.png");
        heads[(size_t) i][1] = loadAsset("dragon_head" + juce::String(i + 1) + "_awake.png");
    }
}

bool DragonLayer::setStates(const std::array<int, 5>& s)
{
    if (s == states) return false;
    states = s;
    rebuild();
    return true;
}

void DragonLayer::rebuild()
{
    if (!body.isValid()) return;
    cache = juce::Image(juce::Image::ARGB, body.getWidth(), body.getHeight(), true);
    juce::Graphics g(cache);
    g.drawImageAt(body, 0, 0);
    for (int i = 0; i < 5; ++i)
    {
        const auto& h = heads[(size_t) i][states[(size_t) i] == asleep ? 0 : 1];
        if (h.isValid()) g.drawImageAt(h, 0, 0);
    }
}

void DragonLayer::draw(juce::Graphics& g, juce::Rectangle<float> area) const
{
    if (!cache.isValid()) return;
    g.setOpacity(kStrength);
    g.setImageResamplingQuality(juce::Graphics::mediumResamplingQuality);
    g.drawImage(cache, area);
    g.setOpacity(1.0f);
}

void DragonLayer::drawEyes(juce::Graphics& g, juce::Rectangle<float> area) const
{
    // red eyes: SOLO / EDIT on that slot
    const float sx = area.getWidth() / 1200.0f, sy = area.getHeight() / 800.0f;
    for (int i = 0; i < 5; ++i)
        if (states[(size_t) i] == redEye)
        {
            const float x = area.getX() + kDragonEyes[i][0] * sx, y = area.getY() + kDragonEyes[i][1] * sy, r = kDragonEyes[i][2] * sx;
            g.setColour(accent.withAlpha(0.9f));
            g.fillEllipse(x - r, y - r * 0.7f, 2 * r, 1.4f * r);
            g.setColour(background);
            g.drawLine(x, y - r * 0.6f, x, y + r * 0.6f, 1.0f * sx);
        }
}

// =============================================================================================
// Footer
// =============================================================================================
BrandingFooter::BrandingFooter()
{
    for (int i = 0; i < 3; ++i)
        for (const char* ext : { ".svg", ".png" })
        {
            const juce::String name = "logo_" + juce::String(i + 1) + ext;
            for (int k = 0; k < BinaryData::namedResourceListSize && logos[(size_t) i] == nullptr; ++k)
                if (name == BinaryData::originalFilenames[k])
                {
                    int size = 0;
                    if (const char* data = BinaryData::getNamedResource(BinaryData::namedResourceList[k], size))
                        logos[(size_t) i] = juce::Drawable::createFromImageData(data, (size_t) size);
                }
        }
    shopButton.setWantsKeyboardFocus(false);
    shopButton.setColour(juce::TextButton::textColourOffId, accent);
    shopButton.setTooltip("Opens www.ampsurd.com in your web browser");
    shopButton.onClick = [] { juce::URL(kShopUrl).launchInDefaultBrowser(); };
    addAndMakeVisible(shopButton);
}

namespace
{
constexpr int kLogoBoxW = 168, kLogoBoxH = 26, kLogoGap = 12, kLogoLabelW = 140, kShopW = 184, kFooterMargin = 24;
}

juce::Rectangle<int> BrandingFooter::logoArea() const
{
    // a little left of centre, never closer than 24 px to the shop button
    const int total = kLogoLabelW + 3 * kLogoBoxW + 2 * kLogoGap;
    const int x = juce::jmax(kFooterMargin + kShopW + 24, (getWidth() - total) / 2 - 40);
    return { x, (getHeight() - kLogoBoxH) / 2 + 1, total, kLogoBoxH };
}

void BrandingFooter::resized()
{
    shopButton.setBounds(kFooterMargin, (getHeight() - kLogoBoxH) / 2 + 1, kShopW, kLogoBoxH);
}

void BrandingFooter::mouseUp(const juce::MouseEvent& e)
{
    if (e.getPosition().x > getWidth() - 260 && e.mouseWasClicked() && onCpuClicked) onCpuClicked();
}

void BrandingFooter::mouseMove(const juce::MouseEvent& e)
{
    setMouseCursor(e.getPosition().x > getWidth() - 260 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
}

void BrandingFooter::paint(juce::Graphics& g)
{
    g.setColour(line);
    g.fillRect(0.0f, 0.0f, (float) getWidth(), 1.0f);

    g.setColour(textDim);
    g.setFont(Fonts::get().regular(12.0f));
    g.drawText(cpuText, getLocalBounds().reduced(24, 0), juce::Justification::centredRight, false);

    static const char* names[3] = { "THE BLACK DEATH ENSEMBLE", "DARK MATTERS", "SYMBIORBIS" };
    const int boxW = kLogoBoxW, boxH = kLogoBoxH, gap = kLogoGap, labelW = kLogoLabelW;
    const auto area = logoArea();
    int x = area.getX();
    const int y = area.getY();
    drawLabel(g, "BROUGHT TO YOU BY", { x, y, labelW - 12, boxH }, text, juce::Justification::centredRight, 10.5f);
    x += labelW;
    for (int i = 0; i < 3; ++i)
    {
        const juce::Rectangle<int> box(x, y, boxW, boxH);
        if (logos[(size_t) i] != nullptr)
            logos[(size_t) i]->drawWithin(g, box.toFloat().reduced(2.0f), juce::RectanglePlacement::centred, 0.85f);
        else
        {
            g.setColour(textFaint);
            g.drawRect(box, 1);
            drawLabel(g, names[i], box, text, juce::Justification::centred, 10.0f);
        }
        x += boxW + gap;
    }
}

} // namespace ampsurd::ui
