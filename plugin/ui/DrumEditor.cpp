#include "DrumEditor.h"

#include <cmath>

namespace ampsurd::ui
{
using namespace colours;
namespace dr = ampsurd::drums;

namespace
{
constexpr int kNameW = 136, kRowH = 30, kMargin = 16, kGridTop = 108;
constexpr int kSongHead = 76; // the SONG panel: title + buttons row, the explanation line, then the boxes
juce::String letter(int p) { return juce::String::charToString((juce::juce_wchar) ('A' + p)); }
} // namespace

DrumEditor::DrumEditor(PlayerRecorder& p) : player(p)
{
    song = player.getDrums();
    setWantsKeyboardFocus(true);
    for (int i = 0; i < dr::kMaxPatterns; ++i)
    {
        auto& b = patternButtons[(size_t) i];
        b.setButtonText(letter(i));
        b.setClickingTogglesState(false);
        b.setWantsKeyboardFocus(false);
        b.setTooltip("Show / edit pattern " + letter(i));
        b.onClick = [this, i] { showPattern(i); };
        addAndMakeVisible(b);
    }
    for (int i = 0; i < dr::kMaxBars; ++i)
    {
        auto& b = barsButtons[(size_t) i];
        b.setButtonText(juce::String(i + 1));
        b.setWantsKeyboardFocus(false);
        b.setTooltip("How many bars this pattern has (" + juce::String(i + 1) + ")");
        b.onClick = [this, i] { edit([this, i](dr::Song& s) { s.patterns[(size_t) shown].bars = i + 1; }, true); };
        addAndMakeVisible(b);
    }
    groovesButton.getProperties().set("menuArrow", true);
    groovesButton.setTooltip("Start from a factory groove: it replaces this pattern (Ctrl+Z brings the old one back)");
    groovesButton.onClick = [this] {
        juce::PopupMenu m;
        const auto& g = dr::factoryGrooves();
        for (int i = 0; i < (int) g.size(); ++i) m.addItem(i + 1, g[(size_t) i].name);
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&groovesButton), [sp = juce::Component::SafePointer<DrumEditor>(this)](int r) {
            if (sp == nullptr || r <= 0) return;
            const auto pat = dr::factoryGrooves()[(size_t) (r - 1)].pattern;
            sp->edit([pat, p = sp->shown](dr::Song& s) { s.patterns[(size_t) p] = pat; }, true);
        });
    };
    clearButton.setTooltip("Clear this pattern (Ctrl+Z brings it back)");
    clearButton.onClick = [this] { edit([this](dr::Song& s) { s.patterns[(size_t) shown] = dr::Pattern {}; }, true); };
    copyButton.getProperties().set("menuArrow", true);
    copyButton.setTooltip("Copy this pattern into another one (to make a variation of it)");
    copyButton.onClick = [this] {
        juce::PopupMenu m;
        for (int i = 0; i < dr::kMaxPatterns; ++i)
            if (i != shown) m.addItem(i + 1, "Pattern " + letter(i) + (song.patterns[(size_t) i].isEmpty() ? juce::String() : juce::String(" (replaces it)")));
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&copyButton), [sp = juce::Component::SafePointer<DrumEditor>(this)](int r) {
            if (sp == nullptr || r <= 0) return;
            const int from = sp->shown, to = r - 1;
            sp->edit([from, to](dr::Song& s) { s.patterns[(size_t) to] = s.patterns[(size_t) from]; }, true);
            sp->showPattern(to);
        });
    };
    swing.setSliderStyle(juce::Slider::LinearHorizontal);
    swing.setTextBoxStyle(juce::Slider::TextBoxRight, false, 48, 20);
    swing.setRange(0.0, 100.0, 1.0);
    swing.setTextValueSuffix(" %");
    swing.setDoubleClickReturnValue(true, 0.0);
    swing.setTooltip("SWING: plays the off-beat 16ths (or 8ths with 8THS) later - 100 % = a triplet feel (shuffle)");
    swing.onDragStart = [this] { player.beginDrumsChange(); }; // one undo step for the whole drag
    swing.onValueChange = [this] {
        const float v = (float) swing.getValue() / 100.0f;
        if (juce::exactlyEqual(v, song.patterns[(size_t) shown].swing)) return;
        edit([this, v](dr::Song& s) { s.patterns[(size_t) shown].swing = v; }, !swing.isMouseButtonDown());
    };
    addAndMakeVisible(swing);
    swing8Button.setClickingTogglesState(false);
    swing8Button.setTooltip("8THS: swing the off-beat 8ths (shuffle) instead of the 16ths");
    swing8Button.onClick = [this] { edit([this](dr::Song& s) { s.patterns[(size_t) shown].swing8 = !s.patterns[(size_t) shown].swing8; }, true); };
    vol.setSliderStyle(juce::Slider::LinearHorizontal);
    vol.setTextBoxStyle(juce::Slider::TextBoxRight, false, 56, 20);
    vol.setRange(-40.0, 6.0, 0.5);
    vol.setTextValueSuffix(" dB");
    vol.setDoubleClickReturnValue(true, -8.0);
    vol.setTooltip("VOL of the drums (all patterns)");
    vol.onValueChange = [this] {
        const float v = (float) vol.getValue();
        if (juce::exactlyEqual(v, song.gainDb)) return;
        edit([v](dr::Song& s) { s.gainDb = v; }, !vol.isMouseButtonDown());
    };
    vol.onDragStart = [this] { player.beginDrumsChange(); };
    addAndMakeVisible(vol);
    for (int i = 0; i < dr::kNumInstruments; ++i)
    {
        auto& k = levels[(size_t) i];
        k.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        k.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
        k.setRange(dr::kLevelMinDb, dr::kLevelMaxDb, 0.5);
        k.setDoubleClickReturnValue(true, 0.0);
        k.setPopupDisplayEnabled(true, true, this);
        k.setTextValueSuffix(" dB");
        k.setTooltip(dr::instrumentName(i) + " level: " + juce::String((int) dr::kLevelMinDb) + " ... +" + juce::String((int) dr::kLevelMaxDb)
                     + " dB (double-click = 0 dB). In every pattern; VOL is all drums together");
        k.onDragStart = [this] { player.beginDrumsChange(); }; // one undo step for the whole drag
        k.onValueChange = [this, i] {
            const float v = (float) levels[(size_t) i].getValue();
            if (juce::exactlyEqual(v, song.levelDb[(size_t) i])) return;
            edit([i, v](dr::Song& s) { s.levelDb[(size_t) i] = v; }, !levels[(size_t) i].isMouseButtonDown());
        };
        addAndMakeVisible(k);
    }
    filesButton.setClickingTogglesState(false);
    filesButton.setTooltip("IN SAVED FILES: SAVE AS (audio) and saved videos contain the drums. NOT IN FILES: you hear them, they are never "
                           "saved. BOUNCE never takes them (they stay their own track)");
    filesButton.onClick = [this] {
        player.setDrumsInFiles(!player.isDrumsInFiles());
        juce::PropertiesFile::Options o; // remembered on this computer
        o.applicationName = "AMPSURD"; o.filenameSuffix = ".settings"; o.osxLibrarySubFolder = "Application Support";
        juce::PropertiesFile f(o);
        f.setValue("drumsInFiles", player.isDrumsInFiles());
        f.saveIfNeeded();
        refreshControls();
    };
    playButton.setTooltip("PLAY / STOP the song (Space)");
    playButton.onClick = [this] { if (onPlayStop) onPlayStop(); };
    addBarsButton.setTooltip("Add 4 bars of this pattern at the end of the song");
    addBarsButton.onClick = [this] {
        edit([this](dr::Song& s) { for (int i = 0; i < 4 && (int) s.bars.size() < dr::kMaxSongBars; ++i) s.bars.push_back(shown); }, true);
    };
    fillButton.setTooltip("This pattern in every bar up to the end of the backing track / the recordings (bars already set stay)");
    fillButton.onClick = [this] {
        const int to = juce::jlimit(1, dr::kMaxSongBars, (int) std::ceil(songLengthBars() - 1e-6));
        edit([this, to](dr::Song& s) { while ((int) s.bars.size() < to) s.bars.push_back(shown); }, true);
    };
    clearSongButton.setTooltip("No drums in the song (the patterns stay; Ctrl+Z brings the song back)");
    clearSongButton.onClick = [this] { edit([](dr::Song& s) { s.bars.clear(); }, true); };
    for (auto* b : { &groovesButton, &clearButton, &copyButton, &swing8Button, &filesButton, &playButton, &addBarsButton, &fillButton, &clearSongButton })
    {
        b->setWantsKeyboardFocus(false);
        addAndMakeVisible(*b);
    }
    // the first pattern that has hits (or A)
    for (int i = 0; i < dr::kMaxPatterns; ++i)
        if (!song.patterns[(size_t) i].isEmpty()) { shown = i; break; }
    refreshControls();
    startTimerHz(30);
}

DrumEditor::~DrumEditor() = default;

void DrumEditor::edit(const std::function<void(dr::Song&)>& change, bool undoStep)
{
    auto s = player.getDrums();
    change(s);
    player.setDrums(s, undoStep);
    song = player.getDrums();
    refreshControls();
    repaint();
}

void DrumEditor::showPattern(int p)
{
    song = player.getDrums();
    shown = juce::jlimit(0, dr::kMaxPatterns - 1, p);
    refreshControls();
    repaint();
}

void DrumEditor::showBar(int b)
{
    if (juce::isPositiveAndBelow(b, (int) song.bars.size()) && song.bars[(size_t) b] >= 0) showPattern(song.bars[(size_t) b]);
}

void DrumEditor::refreshControls()
{
    const auto& pat = song.patterns[(size_t) shown];
    for (int i = 0; i < dr::kMaxPatterns; ++i)
    {
        auto& b = patternButtons[(size_t) i];
        b.setToggleState(i == shown, juce::dontSendNotification);
        b.setButtonText(letter(i) + (song.patterns[(size_t) i].isEmpty() ? "" : "*"));
    }
    for (int i = 0; i < dr::kMaxBars; ++i) barsButtons[(size_t) i].setToggleState(pat.bars == i + 1, juce::dontSendNotification);
    if (!swing.isMouseButtonDown()) swing.setValue(pat.swing * 100.0, juce::dontSendNotification);
    swing8Button.setToggleState(pat.swing8, juce::dontSendNotification);
    if (!vol.isMouseButtonDown()) vol.setValue(song.gainDb, juce::dontSendNotification);
    for (int i = 0; i < dr::kNumInstruments; ++i)
        if (!levels[(size_t) i].isMouseButtonDown()) levels[(size_t) i].setValue(song.levelDb[(size_t) i], juce::dontSendNotification);
    filesButton.setToggleState(player.isDrumsInFiles(), juce::dontSendNotification);
    filesButton.setButtonText(player.isDrumsInFiles() ? "IN SAVED FILES" : "NOT IN FILES");
}

void DrumEditor::timerCallback()
{
    if (player.getDrums() != song) // undo / redo / a project opened
    {
        song = player.getDrums();
        refreshControls();
        repaint();
    }
    if (filesButton.getToggleState() != player.isDrumsInFiles()) refreshControls();
    using S = PlayerRecorder::State;
    const auto st = player.getState();
    const bool running = st == S::playing || st == S::recording;
    playButton.setButtonText(running ? "STOP" : "PLAY");
    int step = -1, bar = -1;
    if (running)
    {
        const auto map = player.tempoMap();
        const double s = player.getPositionSeconds() * map.segment(0).grid.sampleRate;
        bar = (int) std::floor(map.barAt(s));
        const auto& g = map.gridAtBar(bar);
        const int inBar = (int) std::floor((s - map.barStart(bar)) / g.samplesPerStep());
        const int spb = shownGrid().stepsPerBar();
        if (juce::isPositiveAndBelow(bar, (int) song.bars.size()) && song.bars[(size_t) bar] == shown && juce::isPositiveAndBelow(inBar, spb))
            step = song.patternBarAt(bar) % juce::jmax(1, song.patterns[(size_t) shown].bars) * spb + inBar;
    }
    if (step != playStep || bar != playBar)
    {
        playStep = step;
        playBar = bar;
        repaint();
    }
}

bool DrumEditor::keyPressed(const juce::KeyPress& k)
{
    return onKey && onKey(k);
}

// ---------------------------------------------------------------------------------------------
// layout
// ---------------------------------------------------------------------------------------------
void DrumEditor::resized()
{
    auto row = juce::Rectangle<int>(kMargin, 10, getWidth() - 2 * kMargin, 26);
    row.removeFromLeft(86); // DRUMS
    row.removeFromLeft(66); // PATTERN
    for (auto& b : patternButtons) { b.setBounds(row.removeFromLeft(34)); row.removeFromLeft(3); }
    row.removeFromLeft(14);
    row.removeFromLeft(44); // BARS
    for (auto& b : barsButtons) { b.setBounds(row.removeFromLeft(28)); row.removeFromLeft(3); }
    row.removeFromLeft(12);
    copyButton.setBounds(row.removeFromRight(96));
    row.removeFromRight(6);
    clearButton.setBounds(row.removeFromRight(70));
    row.removeFromRight(6);
    groovesButton.setBounds(row.removeFromRight(110));

    auto r2 = juce::Rectangle<int>(kMargin, 44, getWidth() - 2 * kMargin, 24);
    r2.removeFromLeft(52); // SWING
    swing.setBounds(r2.removeFromLeft(190));
    r2.removeFromLeft(4);
    swing8Button.setBounds(r2.removeFromLeft(52));
    r2.removeFromLeft(18);
    r2.removeFromLeft(36); // VOL
    vol.setBounds(r2.removeFromLeft(200));
    playButton.setBounds(r2.removeFromRight(80));
    r2.removeFromRight(8);
    filesButton.setBounds(r2.removeFromRight(130));

    // each drum's level knob, at the right of its name
    for (int i = 0; i < dr::kNumInstruments; ++i)
        levels[(size_t) i].setBounds(kMargin + kNameW - 36, kGridTop + i * kRowH + 2, 28, kRowH - 4);

    // the SONG panel's own buttons, on its title row
    const auto sp = songPanel();
    auto head = juce::Rectangle<int>(sp.getX() + 12, sp.getY() + 10, sp.getWidth() - 24, 26);
    clearSongButton.setBounds(head.removeFromRight(110));
    head.removeFromRight(6);
    fillButton.setBounds(head.removeFromRight(150));
    head.removeFromRight(6);
    addBarsButton.setBounds(head.removeFromRight(100));
}

juce::Rectangle<int> DrumEditor::songPanel() const
{
    const int top = gridArea().getBottom() + 16;
    return { kMargin, top, getWidth() - 2 * kMargin, getHeight() - 10 - top };
}

juce::Rectangle<int> DrumEditor::gridArea() const
{
    return { kMargin + kNameW, kGridTop, getWidth() - 2 * kMargin - kNameW, kRowH * dr::kNumInstruments };
}

juce::Rectangle<int> DrumEditor::songArea() const
{
    const auto sp = songPanel();
    return { sp.getX() + 12, sp.getY() + kSongHead, sp.getWidth() - 24, sp.getHeight() - kSongHead - 10 };
}

dr::Grid DrumEditor::shownGrid() const
{
    // the meter of the first song bar that plays the shown pattern (bar 1's if none does)
    const auto map = player.tempoMap();
    for (int b = 0; b < (int) song.bars.size(); ++b)
        if (song.bars[(size_t) b] == shown) return map.gridAtBar(b);
    return map.gridAtBar(0);
}

int DrumEditor::columns() const
{
    return juce::jlimit(1, dr::kMaxBars, song.patterns[(size_t) shown].bars) * shownGrid().stepsPerBar();
}

juce::Rectangle<int> DrumEditor::cellBounds(int inst, int step) const
{
    const auto g = gridArea();
    const int n = columns();
    const int x0 = g.getX() + (int) std::lround((double) g.getWidth() * step / n);
    const int x1 = g.getX() + (int) std::lround((double) g.getWidth() * (step + 1) / n);
    return { x0, g.getY() + inst * kRowH, x1 - x0, kRowH };
}

bool DrumEditor::cellAt(juce::Point<int> p, int& inst, int& step) const
{
    const auto g = gridArea();
    if (!g.contains(p)) return false;
    inst = juce::jlimit(0, dr::kNumInstruments - 1, (p.y - g.getY()) / kRowH);
    step = juce::jlimit(0, columns() - 1, (int) ((double) (p.x - g.getX()) * columns() / g.getWidth()));
    return true;
}

int DrumEditor::songPerRow() const { return juce::jmax(1, songArea().getWidth() / songBoxW()); }

juce::Rectangle<int> DrumEditor::songBoxBounds(int bar) const
{
    const auto a = songArea();
    const int per = songPerRow();
    const int rows = juce::jmax(1, ((int) song.bars.size() + 1 + per - 1) / per);
    const int h = juce::jlimit(10, 40, a.getHeight() / rows);
    return { a.getX() + (bar % per) * songBoxW(), a.getY() + (bar / per) * h, songBoxW() - 4, h - 6 };
}

int DrumEditor::songBarAt(juce::Point<int> p) const
{
    if (!songArea().contains(p)) return -1;
    for (int b = 0; b <= (int) song.bars.size(); ++b)
        if (songBoxBounds(b).expanded(1).contains(p)) return b;
    return -1;
}

double DrumEditor::songLengthBars() const
{
    const auto map = player.tempoMap();
    const double other = std::max(player.getBackingLengthSeconds(), [this] {
        double t = 0.0;
        for (int k = 0; k < PlayerRecorder::kTracks; ++k) t = std::max(t, player.getTakeLengthSeconds(k));
        return t;
    }());
    const double bars = map.barAt(other * map.segment(0).grid.sampleRate);
    return bars > 0.0 ? bars : 8.0; // nothing recorded yet: 8 bars
}

// ---------------------------------------------------------------------------------------------
// drawing
// ---------------------------------------------------------------------------------------------
void DrumEditor::paint(juce::Graphics& g)
{
    g.fillAll(background);
    g.setColour(accent);
    g.setFont(Fonts::get().semibold(15.0f));
    g.drawText("DRUMS", kMargin, 10, 80, 26, juce::Justification::centredLeft, false);
    g.setFont(Fonts::get().label(10.5f));
    g.setColour(textDim);
    g.drawText("PATTERN", patternButtons[0].getX() - 64, 10, 60, 26, juce::Justification::centredRight, false);
    g.drawText("BARS", barsButtons[0].getX() - 42, 10, 38, 26, juce::Justification::centredRight, false);
    g.drawText("SWING", kMargin, 44, 50, 24, juce::Justification::centredLeft, false);
    g.drawText("VOL", vol.getX() - 36, 44, 32, 24, juce::Justification::centredLeft, false);

    const auto grd = shownGrid();
    const int spb = grd.stepsPerBar(), perClick = grd.stepsPerClick();
    g.setFont(Fonts::get().regular(12.5f));
    g.setColour(textDim);
    const juce::String meter = grd.beats <= 1 ? "4/4" : juce::String(grd.beats) + (grd.eighths() ? "/8" : "/4");
    g.drawText("PATTERN " + letter(shown) + ":  click a step = NORMAL > ACCENT > off,  right-click = SOFT,  drag = paint,  click a drum's name = hear it.   "
                   + juce::String(juce::roundToInt(grd.bpm)) + " BPM, " + meter
                   + (player.getTempoChanges().empty() ? " (the player's metronome row)" : " where it plays first (tempo changes: TEMPO on the CLICK lane)"),
               kMargin, 72, getWidth() - 2 * kMargin, 20, juce::Justification::centredLeft, true);

    // the grid
    const auto ga = gridArea();
    const auto& pat = song.patterns[(size_t) shown];
    const int n = columns();
    for (int i = 0; i < dr::kNumInstruments; ++i)
    {
        g.setColour(text);
        g.setFont(Fonts::get().semibold(10.5f));
        g.drawText(dr::instrumentName(i), kMargin, ga.getY() + i * kRowH, kNameW - 44, kRowH, juce::Justification::centredLeft, false);
        if (const float lv = song.levelDb[(size_t) i]; !juce::exactlyEqual(lv, 0.0f)) // a changed level: its dB under the name
        {
            g.setColour(text.withAlpha(0.55f));
            g.setFont(Fonts::get().regular(9.0f));
            g.drawText((lv > 0.0f ? "+" : "") + juce::String(lv, 1) + " dB", kMargin, ga.getY() + i * kRowH + kRowH - 11, kNameW - 44, 10,
                       juce::Justification::centredLeft, false);
            g.setColour(text);
            g.setFont(Fonts::get().semibold(10.5f));
        }
        for (int s = 0; s < n; ++s)
        {
            const auto c = cellBounds(i, s).reduced(1);
            const bool beat = (s % spb) % perClick == 0;
            g.setColour(beat ? raised.brighter(0.08f) : raised);
            g.fillRect(c);
            const int v = s / spb < dr::kMaxBars ? pat.hits[(size_t) i][(size_t) (s / spb * dr::kMaxStepsPerBar + s % spb)] : 0;
            if (v != dr::off)
            {
                const auto fill = v == dr::accent ? accent : v == dr::normal ? textDim : textFaint.withAlpha(0.55f);
                g.setColour(fill);
                g.fillRect(c.reduced(2, v == dr::soft ? 8 : 4));
            }
            if (s == playStep)
            {
                g.setColour(text);
                g.drawRect(c, 1);
            }
        }
    }
    // bar lines + bar numbers
    for (int b = 0; b <= n / spb; ++b)
    {
        const int x = b * spb < n ? cellBounds(0, b * spb).getX() : ga.getRight();
        g.setColour(lineStrong);
        g.drawVerticalLine(x, (float) ga.getY() - 12.0f, (float) ga.getBottom());
        if (b * spb < n)
        {
            g.setColour(textFaint);
            g.setFont(Fonts::get().semibold(9.5f));
            g.drawText("BAR " + juce::String(b + 1), x + 3, ga.getY() - 14, 60, 12, juce::Justification::centredLeft, false);
        }
    }

    // the song: a panel of its own
    const auto sp = songPanel();
    g.setColour(raised.withAlpha(0.6f));
    g.fillRect(sp);
    g.setColour(lineStrong);
    g.drawRect(sp.toFloat(), sectionBorder);
    g.setColour(accent);
    g.setFont(Fonts::get().semibold(15.0f));
    g.drawText("SONG", sp.getX() + 12, sp.getY() + 10, 80, 26, juce::Justification::centredLeft, false);
    g.setColour(textDim);
    g.setFont(Fonts::get().regular(12.5f));
    g.drawText(juce::String((int) song.bars.size()) + (song.bars.size() == 1 ? " bar" : " bars") + " - only the bars here are played",
               sp.getX() + 80, sp.getY() + 10, addBarsButton.getX() - sp.getX() - 90, 26, juce::Justification::centredLeft, true);
    g.setColour(text);
    g.drawText("One box = one bar, its letter = the pattern it plays.  Click / drag over boxes = pattern " + letter(shown)
                   + " there.  + = one more bar.  Drag a box's right edge = more / fewer beats.  Right-click = more.",
               sp.getX() + 12, sp.getY() + 44, sp.getWidth() - 24, 20, juce::Justification::centredLeft, true);
    const auto sa = songArea();
    const auto map = player.tempoMap();
    const auto beatsOf = [&map](int bar) { return map.gridAtBar(bar).clicksPerBar(); };
    for (int b = 0; b <= (int) song.bars.size(); ++b)
    {
        const auto r = songBoxBounds(b);
        if (r.getBottom() > sa.getBottom() + 2) break;
        if (b == (int) song.bars.size())
        {
            g.setColour(accent);
            g.drawRect(r, 2);
            g.setFont(Fonts::get().semibold(juce::jlimit(10.0f, 22.0f, r.getHeight() * 0.7f)));
            g.drawText("+", r, juce::Justification::centred, false);
            break;
        }
        const int p = song.bars[(size_t) b];
        g.setColour(p < 0 ? background : (p == shown ? textDim : raised.brighter(0.3f)));
        g.fillRect(r);
        g.setColour(b == playBar ? accent : line);
        g.drawRect(r, b == playBar ? 2 : 1);
        if (r.getHeight() >= 18)
        {
            g.setColour(p == shown ? onText.withAlpha(0.7f) : textFaint);
            g.setFont(Fonts::get().regular(9.0f));
            g.drawText(juce::String(b + 1), r.reduced(3, 1), juce::Justification::topLeft, false);
        }
        if (p >= 0 && r.getHeight() >= 12)
        {
            g.setColour(p == shown ? onText : text);
            g.setFont(Fonts::get().semibold(juce::jlimit(10.0f, 15.0f, r.getHeight() * 0.45f)));
            g.drawText(letter(p), r, juce::Justification::centred, false);
        }
        // a bar with other beats than bar 1 (or being dragged): its beat count
        const bool dragged = b == edgeBar;
        if ((dragged || beatsOf(b) != map.segment(0).grid.clicksPerBar()) && r.getHeight() >= 18)
        {
            g.setColour(dragged ? accent : (p == shown ? onText.withAlpha(0.8f) : accent.brighter(0.3f)));
            g.setFont(Fonts::get().semibold(9.5f));
            g.drawText(juce::String(beatsOf(b)), r.reduced(5, 1), juce::Justification::bottomRight, false);
        }
        if (dragged)
        {
            g.setColour(accent);
            g.fillRect(r.getRight() - 3, r.getY(), 3, r.getHeight());
            g.setFont(Fonts::get().semibold(12.0f));
            const auto tip = juce::Rectangle<int>(r.getX() - 20, r.getY() - 18, 90, 16);
            g.drawText(juce::String(edgeBeats) + " beats", tip, juce::Justification::centredLeft, false);
        }
    }
}

// ---------------------------------------------------------------------------------------------
// mouse
// ---------------------------------------------------------------------------------------------
void DrumEditor::mouseDown(const juce::MouseEvent& e)
{
    const auto p = e.getPosition();
    // a drum's name: hear it
    if (p.x >= kMargin && p.x < kMargin + kNameW && gridArea().getY() <= p.y && p.y < gridArea().getBottom())
    {
        player.auditionDrum((p.y - gridArea().getY()) / kRowH, dr::normal);
        return;
    }
    int inst = 0, step = 0;
    if (cellAt(p, inst, step))
    {
        const int spb = shownGrid().stepsPerBar();
        const int idx = step / spb * dr::kMaxStepsPerBar + step % spb;
        const int cur = song.patterns[(size_t) shown].hits[(size_t) inst][(size_t) idx];
        paintValue = e.mods.isPopupMenu() ? (cur == dr::soft ? dr::off : dr::soft)
                                          : (cur == dr::off ? dr::normal : cur == dr::normal ? dr::accent : dr::off);
        lastPaintInst = inst;
        lastPaintStep = step;
        edit([this, inst, idx](dr::Song& s) { s.patterns[(size_t) shown].hits[(size_t) inst][(size_t) idx] = (juce::uint8) paintValue; }, true);
        if (paintValue != dr::off && player.getState() != PlayerRecorder::State::playing && player.getState() != PlayerRecorder::State::recording)
            player.auditionDrum(inst, paintValue);
        return;
    }
    if (const int eb = songEdgeAt(p); eb >= 0 && !e.mods.isPopupMenu())
    {
        edgeBar = eb;
        edgeStartX = p.x;
        edgeOrigTempo = song.tempo;
        edgeOrigBeats = edgeBeats = player.tempoMap().gridAtBar(eb).clicksPerBar();
        edgeUndoDone = false;
        repaint();
        return;
    }
    const int b = songBarAt(p);
    if (b < 0) return;
    if (e.mods.isPopupMenu() && b < (int) song.bars.size()) { songMenu(b); return; }
    songPainting = true;
    edit([this, b](dr::Song& s) {
        if (b >= (int) s.bars.size()) s.bars.push_back(shown);
        else s.bars[(size_t) b] = shown;
    }, true);
}

void DrumEditor::mouseDrag(const juce::MouseEvent& e)
{
    const auto p = e.getPosition();
    if (paintValue >= 0)
    {
        int inst = 0, step = 0;
        if (!cellAt(p, inst, step) || (inst == lastPaintInst && step == lastPaintStep)) return;
        lastPaintInst = inst;
        lastPaintStep = step;
        const int spb = shownGrid().stepsPerBar();
        const int idx = step / spb * dr::kMaxStepsPerBar + step % spb;
        edit([this, inst, idx](dr::Song& s) { s.patterns[(size_t) shown].hits[(size_t) inst][(size_t) idx] = (juce::uint8) paintValue; }, false);
        return;
    }
    if (edgeBar >= 0)
    {
        const auto map = player.tempoMap();
        int lo = 2;
        const int hi = dr::barBeatsRange(map.gridAtBar(edgeBar), lo);
        const int want = juce::jlimit(lo, hi, edgeOrigBeats + (int) std::lround((p.x - edgeStartX) / 10.0));
        if (want == edgeBeats) return;
        edgeBeats = want;
        auto v = want == edgeOrigBeats ? edgeOrigTempo
                                       : dr::withBarBeats(player.drumGrid(), edgeOrigTempo, edgeBar, want);
        player.setTempoChanges(std::move(v), !edgeUndoDone);
        edgeUndoDone = true;
        song = player.getDrums();
        repaint();
        return;
    }
    if (songPainting)
    {
        const int b = songBarAt(p);
        if (b < 0 || (b < (int) song.bars.size() && song.bars[(size_t) b] == shown)) return;
        edit([this, b](dr::Song& s) {
            while ((int) s.bars.size() < b && (int) s.bars.size() < dr::kMaxSongBars) s.bars.push_back(shown);
            if (b >= (int) s.bars.size()) s.bars.push_back(shown);
            else s.bars[(size_t) b] = shown;
        }, false);
    }
}

void DrumEditor::mouseMove(const juce::MouseEvent& e)
{
    setMouseCursor(songEdgeAt(e.getPosition()) >= 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
}

int DrumEditor::songEdgeAt(juce::Point<int> p) const
{
    if (!songArea().expanded(4, 0).contains(p)) return -1;
    for (int b = 0; b < (int) song.bars.size(); ++b)
    {
        const auto r = songBoxBounds(b);
        if (p.y >= r.getY() && p.y < r.getBottom() && p.x >= r.getRight() - 5 && p.x < r.getRight() + 4) return b;
        if (r.getY() > p.y) break;
    }
    return -1;
}

void DrumEditor::mouseUp(const juce::MouseEvent&)
{
    if (edgeBar >= 0) { edgeBar = -1; repaint(); }
    paintValue = -1;
    lastPaintInst = lastPaintStep = -1;
    songPainting = false;
}

void DrumEditor::songMenu(int bar)
{
    juce::PopupMenu m;
    for (int i = 0; i < dr::kMaxPatterns; ++i)
        m.addItem(1 + i, "Pattern " + letter(i) + (song.patterns[(size_t) i].isEmpty() ? " (empty)" : ""), true, song.bars[(size_t) bar] == i);
    m.addItem(20, "Silent (no drums in this bar)", true, song.bars[(size_t) bar] < 0);
    m.addSeparator();
    m.addItem(21, "Insert a bar here (a copy of this one)");
    m.addItem(22, "Remove this bar (the later bars move forward)");
    m.addItem(23, "From here to the end: this bar's pattern");
    m.addItem(24, "Show its pattern");
    m.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea(localAreaToGlobal(songBoxBounds(bar))),
                    [sp = juce::Component::SafePointer<DrumEditor>(this), bar](int r) {
                        if (sp == nullptr || r <= 0) return;
                        if (r == 24) { sp->showBar(bar); return; }
                        sp->edit([r, bar](dr::Song& s) {
                            if (bar >= (int) s.bars.size()) return;
                            if (r <= dr::kMaxPatterns) s.bars[(size_t) bar] = r - 1;
                            else if (r == 20) s.bars[(size_t) bar] = -1;
                            else if (r == 21 && (int) s.bars.size() < dr::kMaxSongBars) s.bars.insert(s.bars.begin() + bar, s.bars[(size_t) bar]);
                            else if (r == 22) s.bars.erase(s.bars.begin() + bar);
                            else if (r == 23) for (size_t k = (size_t) bar; k < s.bars.size(); ++k) s.bars[k] = s.bars[(size_t) bar];
                        }, true);
                    });
}

// ---------------------------------------------------------------------------------------------
DrumWindow::DrumWindow(PlayerRecorder& p, std::function<void()> onClosed)
    : juce::DocumentWindow("AMPSURD - Drums", background, juce::DocumentWindow::allButtons), closed(std::move(onClosed))
{
    setLookAndFeel(&lnf);
    auto v = std::make_unique<DrumEditor>(p);
    content = v.get();
    v->setSize(960, 620);
    setContentOwned(v.release(), true);
    setUsingNativeTitleBar(true);
    setResizable(true, false);
    setResizeLimits(860, 560, 16384, 16384);
    centreWithSize(getWidth(), getHeight());
    setAlwaysOnTop(true); // stays in front of AMPSURD's window while you play
    setVisible(true);
}

DrumWindow::~DrumWindow()
{
    clearContentComponent();
    setLookAndFeel(nullptr);
}
} // namespace ampsurd::ui
