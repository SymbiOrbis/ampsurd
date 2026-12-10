#pragma once

// The CLIPS tab of the camera window (owner 2026-12-10: "editing options like in Clipchamp"): videos on a timeline as
// clips - a PICTURE lane and a SOUND lane (Arrange.h).
//   ADD VIDEO: a saved video (or any video file) at the end of the timeline - a picture clip and a sound clip, linked
//   S / SPLIT: the selected clip (with its partner) is cut at the playhead; nothing selected: every clip there
//   drag a clip: it moves (with its partner; Alt while dragging, or UNLINK: on its own); its edges: shorter / longer
//   Delete: the selected clip (with its partner) goes; FADE IN / FADE OUT: 0.5 s steps
//   PLAY / Space, UNDO / REDO (Ctrl+Z / Ctrl+Y), SAVE MP4 (a new file in Documents / AMPSURD / Recordings)
// The timeline is part of the project (PROJECTS) and of UNDO (PlayerRecorder's clips timeline).

#include <atomic>
#include <functional>
#include <memory>

#include <juce_gui_basics/juce_gui_basics.h>

#include "../player/Arrange.h"
#include "../player/PlayerRecorder.h"
#include "VideoThumbs.h"
#include "VideoView.h"

namespace ampsurd::ui
{
class ClipEditor final : public juce::Component, private juce::Timer
{
public:
    explicit ClipEditor(PlayerRecorder&);
    ~ClipEditor() override;

    std::function<void()> onUndo, onRedo;
    std::function<bool()> canUndo, canRedo;
    std::function<void(const juce::String&)> onLog;   // the event log
    std::function<bool()> mayPlay;                     // false while the player records / saves

    void stopPlaying();
    bool isPlaying() const { return playing; }
    juce::String addVideoFile(const juce::File&);      // at the end of the timeline; empty = ok
    void splitAtPlayhead();
    void deleteSelected();
    void toggleLink();
    void fade(bool in, int steps);                     // steps of 0.5 s
    void setPlayhead(double t);
    double getPlayhead() const { return playhead; }
    void select(int clip);
    int getSelected() const { return selected; }
    const ampsurd::arrange::Arrangement& timeline() const { return arr; }
    bool isSaving() const { return saveJob != nullptr; }

    bool keyPressed(const juce::KeyPress&) override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;

private:
    class Lanes;
    friend class Lanes;
    class SaveJob;
    void timerCallback() override;
    void commit(const ampsurd::arrange::Arrangement& a, const juce::String& what); // an undo step
    void play();
    void requestStill();
    void updateButtons();
    void showAddMenu();
    void save();
    void saveFinished(const juce::String& error, const juce::File& file);
    juce::String clockText(double t) const;
    void setStatus(const juce::String& s);

    PlayerRecorder& player;
    ampsurd::arrange::Arrangement arr;     // what is shown (the player's, or the one being dragged)
    bool dragging = false;
    int selected = -1;
    double playhead = 0.0;
    bool playing = false;
    std::unique_ptr<Lanes> lanes;
    std::unique_ptr<VideoView> view;
    StillFrames stills;
    juce::Image still;
    int stillRotation = 0;
    juce::String stillKey;
    std::unique_ptr<SaveJob> saveJob;
    std::atomic<float> saveProgress { 0.0f };
    juce::File lastSaved;
    juce::String status;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<int> picture, timeArea, statusArea;

    juce::TextButton startBtn { "|<" }, back5 { "-5 s" }, playBtn { "PLAY" }, fwd5 { "+5 s" }, endBtn { ">|" };
    juce::TextButton addBtn { "ADD VIDEO" }, splitBtn { "SPLIT (S)" }, deleteBtn { "DELETE" }, linkBtn { "UNLINK" },
        zoomOutBtn { "ZOOM -" }, zoomInBtn { "ZOOM +" }, fitBtn { "FIT" };
    juce::TextButton fadeInLess { "-" }, fadeInMore { "+" }, fadeOutLess { "-" }, fadeOutMore { "+" };
    juce::Label fadeInLabel, fadeOutLabel;
    juce::TextButton undoBtn { "UNDO" }, redoBtn { "REDO" }, saveBtn { "SAVE MP4" }, showBtn { "SHOW" };
};
} // namespace ampsurd::ui
