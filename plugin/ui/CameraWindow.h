#pragma once

// The camera's own window (standalone player, VIDEO on): choose the camera, see yourself, record, watch and
// the video takes right here (REC / STOP; every take is saved automatically as an MP4 with GUITAR + BACKING or GUITAR
// ONLY into Recordings, a notice says so; WATCH + PLAY: the last take or any saved video; SHOW FILE), fine-tune SOUND
// OFFSET. For spontaneous ideas: no SAVE button (owner, 2026-10-24). A separate, movable window, so the player keeps its room (and the preview can sit on a second
// screen). Closing it switches VIDEO off.

#include <functional>
#include <memory>

#include <juce_gui_basics/juce_gui_basics.h>

#include "../player/PlayerRecorder.h"
#include "../player/ScreenCapture.h"
#include "../player/ScreenOverlay.h"
#include "../player/VideoCapture.h"
#include "Theme.h"
#include "ClipEditor.h"
#include "VideoEditor.h"
#include "VideoView.h"

namespace ampsurd::ui
{
// SCREEN BOX (owner 2026-11-12): the chosen screen's live picture in a box over the camera picture - drag it to
// move it, drag its lower right corner to resize it. A child of the camera window; on macOS a small window of its
// own (the camera preview is a native view that would cover a child).
class ScreenBoxView final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    // frameOnly (SWAP): only the frame and the resize corner are drawn - the camera picture shows through it
    ScreenBoxView(ScreenCapture&, bool frameOnly = false);
    ~ScreenBoxView() override { stopTimer(); }
    std::function<void(bool finished)> onMoved;   // while dragging (false) and at the end (true)
    std::function<juce::Rectangle<int>()> limits; // where it may be: the camera picture, in its own parent's / the screen's coordinates
    std::function<double()> aspect;               // the box's shape while resizing (the screen's, or the camera's with SWAP)
    bool isFrameOnly() const { return frameOnly; }
    void paint(juce::Graphics&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    bool inCorner(juce::Point<int> p) const { return p.x > getWidth() - 16 && p.y > getHeight() - 16; }
    ScreenCapture& screen;
    const bool frameOnly;
    int shownFrame = -1;
    juce::Point<int> downPos;
    juce::Rectangle<int> downBounds;
    bool resizing = false;
};

// SWAP: the screen's live picture large, behind the camera picture (which is then in the box)
class ScreenPictureView final : public juce::Component, private juce::Timer
{
public:
    explicit ScreenPictureView(ScreenCapture& s) : screen(s) { setOpaque(true); setInterceptsMouseClicks(false, false); startTimerHz(15); }
    ~ScreenPictureView() override { stopTimer(); }
    void paint(juce::Graphics&) override;

private:
    void timerCallback() override { if (screen.getFrameCount() != shownFrame) { shownFrame = screen.getFrameCount(); repaint(); } }
    ScreenCapture& screen;
    int shownFrame = -1;
};

class CameraView final : public juce::Component
{
public:
    CameraView(VideoCapture&, ScreenCapture&, PlayerRecorder&);
    ~CameraView() override;
    // SCREEN BOX during a video take: the box's states (shown / where) with their wall clock (epoch ms)
    void beginTakeKeys();
    struct TimedKey { juce::int64 epochMs; ampsurd::screen::BoxKey key; };
    std::vector<TimedKey> takeKeys() const { return liveKeys; }
    // the shape (width / height) of the area the box's rectangles refer to: the camera picture as shown in the window
    // (owner 2026-12-13; before: the whole preview area, black bars included)
    double previewAspect() const;
    // tests / Linux (no camera): the camera picture's shape to assume (0 = ask the camera)
    void setPictureAspectForTest(double a) { testPictureAspect = a; resized(); }
    juce::Rectangle<int> cameraPictureArea() const;   // the camera picture inside the preview (fitted, centred)
    juce::Rectangle<int> screenBoxBounds() const { return boxBoundsLocal(); }
    void setBoxSize(int which);                       // SIZE S / M / L of the box: 0, 1, 2 (25 / 35 / 50 % of the picture's width)
    std::function<void(juce::Rectangle<float>)> onBoxMovedAfterTake; // the box moved while not recording
    void paint(juce::Graphics&) override;
    void resized() override;
    void refresh(); // ~30 Hz from the player panel
    juce::String openCamera(int index);
    void setStatus(const juce::String& s);      // the player's status line, shown here too
    void setSoundChoice(int id);                // 1 = GUITAR + BACKING, 2 = GUITAR ONLY (as in the player)
    std::function<void()> onRec, onShowFile;
    // the tracks from here too (owner 2026-11-29): ARM per track (also while recording = punch in / out), INPUT 2 heard or not
    std::function<void(int)> onArm;
    std::function<void()> onListen;    // REC / STOP, SHOW FILE (the player panel does the work)
    std::function<bool(const juce::KeyPress&)> onKey; // R / Ctrl+R / Space here too: the main window's keys
    bool keyPressed(const juce::KeyPress& k) override { return onKey && onKey(k); }
    std::function<void(int)> onSoundChoice;
    std::function<bool()> replaceArmed;         // REC pressed once with a take there: shows REPLACE?
    std::function<bool()> hasSavedFile;         // SHOW FILE is enabled
    void stopPlayback();                        // also when recording starts or the window closes
    void refreshVideoList();                    // the saved videos in Recordings (also after a save)
    juce::File selectedSavedVideo() const;      // the saved video chosen in WATCH (none = the last take)
    bool isPlayingBack() const { return playingBack; }
    bool isPlayingTake() const { return playingBack && !playingFile; } // the take (with AMPSURD's sound), not a saved video
    // a notice over the picture ("SAVING VIDEO...", "VIDEO SAVED ..."), for `seconds`; ok = false: an error
    void showNotice(const juce::String& text, double seconds, bool ok = true);
    // CAMERA 2 (phase 3, owner 2026-12-04): a second camera that films with the first one during a video take; its
    // picture is shown next to the first one. The player panel owns it (and records with it).
    void setSecondCamera(VideoCapture* c);
    // RECORD / EDIT (owner 2026-12-05): EDIT = the video editor (VideoEditor) for the take, everything with buttons
    void setTab(int t);                         // 0 RECORD, 1 EDIT
    int getTab() const { return tab; }
    void openEditor(double videoSeconds);       // EDIT at that place (the player's EDIT VIDEO button)
    void refilmDone();                          // a RE-FILM started from EDIT ended: back to EDIT
    VideoEditor& getEditor() { return *editor; }
    // the player panel does these for the editor
    std::function<bool(double from, double to, bool withSound)> onEditRefilm; // true = it started
    std::function<void(double from, double to)> onEditAddVideo;
    std::function<void()> onEditSave, onUndo, onRedo;
    std::function<bool()> canUndo, canRedo, canSave;

private:
    int tab = 0;
    bool returnToEdit = false;
    juce::TextButton recordTab { "RECORD" }, editTab { "EDIT" }, clipsTab { "CLIPS" };
    std::unique_ptr<VideoEditor> editor;
    std::unique_ptr<ClipEditor> clipEditor; // CLIPS (owner 2026-12-10)
    juce::Rectangle<int> playArea() const;      // where the take's video plays (RECORD: the preview, EDIT: the editor's picture)
    juce::String windowTitle() const { return tab == 1 ? "AMPSURD - Video editor" : "AMPSURD - Camera"; }
    VideoCapture* camera2 = nullptr;
    juce::ComboBox camera2Box;           // 1 = off, 2 + i = camera i
    std::unique_ptr<juce::Component> preview2;
    juce::Rectangle<int> preview2Area;
    void openCamera2(int index);         // -1 = off
    void listCameras();
    void listScreens();
    void chooseScreen(int index);      // -1 = none
    void setBoxShown(bool on);
    void setSwapped(bool on);          // SWAP: the screen large, the camera in the box
    void rebuildBox();                 // the box again (its kind follows SWAP)
    void layoutPictures();             // camera / screen / box / playback: where and whether shown
    void placeBox();                   // the box where boxRect says (on the camera picture)
    juce::Rectangle<int> boxBoundsLocal() const; // the box in this view's coordinates (keeps the picture's shape)
    juce::Rectangle<float> normalisedBox() const; // that, as parts of the camera picture (for the saved video)
    void boxMoved(bool finished);
    void boxSettled();                 // the box was moved / resized: remembered, and a finished take gets it too
    double cameraAspect() const;       // the camera picture's shape (the preview area's when not known)
    double boxAspect() const;          // the box's shape: the screen's, or (SWAP) the camera's
    void showBoxSize();                // the SIZE box shows S / M / L, or CUSTOM after a drag
    double shownCameraAspect = 0.0;    // what the layout used (a new value from the camera moves the box)
    double testPictureAspect = 0.0;
    juce::ComboBox boxSizeBox;         // 1 S, 2 M, 3 L
    void pushKey();                    // while recording: the box's state now
    ScreenCapture& screen;
    juce::ComboBox screenBox;
    juce::TextButton boxButton { "SCREEN BOX" }, swapButton { "SWAP" };
    std::unique_ptr<ScreenBoxView> boxView;
    ScreenPictureView bigScreen { screen };
    bool swapped = false;
    // x, y, width in parts of the camera picture (0..1); the height follows from the box's shape
    juce::Rectangle<float> boxRect { 0.63f, 0.61f, 0.35f, 0.35f };
    bool boxShown = false;
    juce::Rectangle<int> previewArea;
    std::vector<TimedKey> liveKeys;
    double lastKeyMs = 0.0;
    void* excludedPeer = nullptr;      // the window whose screen-recording state was set last (again when it changes)
    // IN SCREEN REC (owner 2026-12-04, off by default): on = the camera window (and the box) appear in screen
    // recordings - AMPSURD's own SCREEN and, on Windows, other recorders too. Off = left out while a SCREEN is chosen.
    juce::TextButton inRecButton { "IN SCREEN REC" };
    bool inScreenRec = false;
    int appliedHidden = -1;            // what was applied to excludedPeer: 1 hidden, 0 shown, -1 nothing yet
    void applyScreenRecVisibility();
    void startPlayback();
    VideoCapture& camera;
    PlayerRecorder& player;
    juce::ComboBox cameraBox, soundBox, watchBox; // WATCH: the last take, or one of the saved videos
    // SIZE (owner 2026-12-07): 1 = AUTO, 2 + i = sizeChoices[i]; remembered per camera (also the sizes it offered, so
    // a size can be chosen when the camera did not start)
    juce::ComboBox sizeBox;
    juce::StringArray sizeChoices;
    int lastCameraIndex = -1;                     // the camera tried last (SIZE opens it again)
    // CAMERA LOST during a take (owner 2026-12-10: a camera switched itself off after ~10 minutes, nobody noticed):
    // said over the picture until it is back; AMPSURD looks for it every 3 s and records with it again when it is there
    void watchCamera();
    bool cameraLost = false;
    juce::String lostCameraName, lostClock;
    double nextReconnectMs = 0.0;
    void refreshSizeBox(const juce::String& cameraName);
    static juce::String preferredSizeFor(const juce::String& cameraName);
    juce::Array<juce::File> savedVideos;          // watchBox item i + 2 = savedVideos[i] (newest first)
    juce::String videoListKey;                    // changes when the Recordings folder's videos change
    int listCheck = 0;
    bool playingFile = false;                     // playing a saved video (its own sound), not the take
    juce::TextButton recButton { "REC" }, playButton { "PLAY" }, showButton { "SHOW FILE" };
    juce::TextButton armButtons[2], listenButton;
    bool lastBlink = false;
    int lastRecSecond = -1;
    juce::String notice;
    double noticeUntil = 0.0;
    bool noticeOk = true;
    // the video plays in AMPSURD's own player (owner 2026-12-09: the system's player blanked a screen on a dock)
    std::unique_ptr<VideoView> playback;
    void makePlayback();                            // the player picture, in the window (made at the first PLAY)
    std::vector<VideoView::Segment> takeSegments() const; // which file is shown when (camera switch, other pictures, cuts)
    double videoNow() const;                        // the video time playing now
    double takeDuration() const;                    // the take's length in video time (all its cameras)
    double fileDuration = 0.0;                      // the saved video playing: its length
    double fileClockMs = 0.0, fileClockFrom = 0.0;  // a saved video without sound: time runs from here
    bool fileWithSound = false;
    double probedDuration = 0.0;                    // the chosen saved video's length (read without a video player)
    juce::File preloadTried;                        // its length was read once (for the bar under the video)
    bool playingBack = false;
    // the bar under the video (owner 2026-11-12): where the video is, drag / click to go anywhere in it
    juce::Slider seekBar;
    juce::Rectangle<int> seekTimeArea;
    double seekStart = -1.0;           // stopped: PLAY starts here (video seconds); -1 = from the beginning
    double lastScrubMs = 0.0;
    void seekTo(double videoSeconds, bool withSound);
    double videoDuration() const;
    juce::String status;
    juce::Slider offsetSlider;
    std::unique_ptr<juce::Component> preview;
    juce::String message;
};

class CameraWindow final : public juce::DocumentWindow
{
public:
    CameraWindow(VideoCapture&, ScreenCapture&, PlayerRecorder&, std::function<void()> onClosed);
    ~CameraWindow() override;
    void closeButtonPressed() override { if (closed) closed(); }
    CameraView& view() { return *contentView; }
    bool keyPressed(const juce::KeyPress& k) override { return contentView != nullptr && contentView->keyPressed(k); }

private:
    LookAndFeel lnf; // a window of its own: AMPSURD's look set here
    CameraView* contentView = nullptr;
    std::function<void()> closed;
};
} // namespace ampsurd::ui
