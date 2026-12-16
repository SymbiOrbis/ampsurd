#pragma once

// DRUMS editor (owner 2026-12-14: "a midi drum roll where the user can build a basic drum rhythm"): a window of its
// own (like the camera window), opened from the DRUMS track of the player. Tempo / meter: the song's tempo map (TEMPO).
//   PATTERN A-H, BARS 1-4, GROOVES (factory patterns), CLEAR, COPY TO, SWING (+ 8THS = shuffle), VOL, IN SAVED FILES,
//   PLAY / STOP;
//   the grid: a row per drum (click its name = hear it; its knob = its level), a column per 16th. Click a step: NORMAL -> ACCENT -> off;
//   right-click: SOFT. Drag across steps to paint (or erase) more of them;
//   SONG: a box per bar with the pattern it plays. Click = the shown pattern, right-click = a menu (silent, remove,
//   fill...), + 4 BARS, FILL TO SONG END, CLEAR SONG.
// Every change is an undo step of the player (Ctrl+Z in AMPSURD's window as well as here).

#include <functional>
#include <memory>

#include <juce_gui_basics/juce_gui_basics.h>

#include "../player/PlayerRecorder.h"
#include "Theme.h"

namespace ampsurd::ui
{
class DrumEditor final : public juce::Component, private juce::Timer
{
public:
    explicit DrumEditor(PlayerRecorder&);
    ~DrumEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void showPattern(int p);               // which pattern the grid shows
    int getShownPattern() const { return shown; }
    void showBar(int songBar);             // the pattern of that song bar (the DRUMS lane was clicked there)
    std::function<void()> onPlayStop;      // PLAY / STOP: the player's transport (the panel does it)
    std::function<bool(const juce::KeyPress&)> onKey; // AMPSURD's keys (Space, R...)
    bool keyPressed(const juce::KeyPress&) override;
    // tests: the grid cell under a step / the song box of a bar (editor coordinates)
    juce::Rectangle<int> cellBounds(int instrument, int step) const;
    juce::Rectangle<int> songBoxBounds(int bar) const;
    juce::Slider& levelKnob(int instrument) { return levels[(size_t) instrument]; }
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    int songEdgeAt(juce::Point<int>) const;     // the song bar whose right edge is under the mouse (-1 none)

private:
    void timerCallback() override;
    void edit(const std::function<void(ampsurd::drums::Song&)>& change, bool undoStep);
    void refreshControls();
    void songMenu(int bar);
    int songBarAt(juce::Point<int>) const;      // -1 none; == number of bars: the "+" box
    bool cellAt(juce::Point<int>, int& instrument, int& step) const;
    juce::Rectangle<int> gridArea() const;
    juce::Rectangle<int> songArea() const;
    juce::Rectangle<int> songPanel() const;     // the framed SONG section (title, its buttons, explanation, boxes)
    int columns() const;
    ampsurd::drums::Grid shownGrid() const;     // the grid the shown pattern is edited in (where it plays first)                        // bars of the shown pattern x steps per bar
    int songBoxW() const { return 40; }
    int songPerRow() const;
    double songLengthBars() const;              // the song's length (backing / takes) in drum bars

    PlayerRecorder& player;
    ampsurd::drums::Song song;                  // the player's drums as last seen
    int shown = 0;
    std::array<juce::TextButton, ampsurd::drums::kMaxPatterns> patternButtons;
    std::array<juce::TextButton, ampsurd::drums::kMaxBars> barsButtons;
    juce::TextButton groovesButton { "GROOVES" }, clearButton { "CLEAR" }, copyButton { "COPY TO" }, swing8Button { "8THS" },
                     filesButton { "IN SAVED FILES" }, playButton { "PLAY" }, addBarsButton { "+ 4 BARS" }, fillButton { "FILL TO SONG END" },
                     clearSongButton { "CLEAR SONG" };
    juce::Slider swing, vol;
    std::array<juce::Slider, ampsurd::drums::kNumInstruments> levels; // each drum's level knob (owner 2026-12-16)
    // painting with the mouse
    int paintValue = -1;   // the value the drag sets (-1: not painting)
    int lastPaintInst = -1, lastPaintStep = -1;
    bool songPainting = false;
    // dragging a song box's right edge: that bar gets more / fewer beats
    int edgeBar = -1, edgeStartX = 0, edgeOrigBeats = 4, edgeBeats = 4;
    bool edgeUndoDone = false;
    std::vector<ampsurd::drums::TempoChange> edgeOrigTempo;
    int playStep = -1, playBar = -1;            // where the song is (shown while playing)
};

class DrumWindow final : public juce::DocumentWindow
{
public:
    DrumWindow(PlayerRecorder&, std::function<void()> onClosed);
    ~DrumWindow() override;
    void closeButtonPressed() override { if (closed) closed(); }
    DrumEditor& editor() { return *content; }

private:
    LookAndFeel lnf;
    DrumEditor* content = nullptr;
    std::function<void()> closed;
};
} // namespace ampsurd::ui
