#pragma once

// The VIDEO EDITOR (owner 2026-12-05): the camera window's EDIT tab. Everything with buttons (keys are optional):
//   - the picture at the playhead, as the saved video will show it (cuts black / marked, other pictures shown);
//     while it plays, the camera window's video player covers the picture area. Stopped, the SCREEN BOX (or SWAP) is
//     drawn into it where the saved video will have it (owner 2026-12-13)
//   - a timeline of the whole take (pictures, cuts, other pictures, the marked part, the playhead): click = go there,
//     drag = mark a part, click a cut / a blue picture block = select it
//   - |<  -5 s  < FRAME  PLAY  FRAME >  +5 s  >|
//   - MARK START / MARK END / CLEAR MARK, ZOOM - / + / FIT
//   - for the marked part: CUT, BLACK, RE-FILM, RE-FILM + SOUND, SHOW (another picture), ADD VIDEO
//   - for the selected cut / picture: its edges one picture earlier / later, its kind or its sync, PREVIEW, REMOVE
//   - UNDO / REDO, SAVE MP4, and a guide line that says what to do next.
// All times are camera video time (0 = the take's first camera picture), as in PlayerRecorder's cuts / uses.

#include <functional>

#include <juce_gui_basics/juce_gui_basics.h>

#include "../player/PlayerRecorder.h"
#include "../player/VideoEdit.h"
#include "VideoThumbs.h"

namespace ampsurd::ui
{
class VideoEditor final : public juce::Component
{
public:
    explicit VideoEditor(PlayerRecorder&);
    ~VideoEditor() override;

    // the camera window does the playing (its video player shows the take with the cuts and other pictures)
    std::function<void(double fromVideo)> onPlay;
    std::function<void()> onStop;
    std::function<bool()> isPlaying;
    std::function<double()> playPosition;          // video time while playing
    std::function<void(double)> onSeekWhilePlaying;
    // the player panel does these
    std::function<void(double from, double to, bool withSound)> onRefilm;
    std::function<void(double from, double to)> onAddVideo;
    std::function<void()> onSave, onUndo, onRedo;
    std::function<bool()> canUndo, canRedo, canSave;

    void refresh();                                  // ~30 Hz while shown
    void setPosition(double videoSeconds);           // the playhead (stopped: the picture there)
    double getPlayhead() const { return pos; }
    juce::Rectangle<int> pictureArea() const { return picture; } // where the video player goes while it plays
    void setStatus(const juce::String& s);           // the player's messages
    void showNotice(const juce::String& text, double seconds, bool ok);
    juce::String guideText() const;                  // what to do next (also for the tests)
    double duration() const;                         // of the take's video (camera time)

    // the marked part / the selected cut or picture (the tests use these too)
    void markStart();
    void markEnd();
    void clearMark();
    bool hasMark() const { return markTo > markFrom + ampsurd::video::kMinCutSeconds; }
    void cutMarked(bool withSound);
    void showMarked(int angle);                      // -1 = the take's own camera
    void selectAt(double videoSeconds);              // a cut / a picture there, else nothing
    void moveSelectedEdge(bool start, int frames);
    void setSelectedRange(double from, double to);   // the selected cut / picture's new edges
    void removeSelected();
    void changeSelected();                           // a cut: picture + sound <-> picture only
    void syncSelected(int frames);                   // a picture: its timing, + = later
    void previewSelected();
    int selectedKind() const { return selKind; }     // 0 none, 1 cut, 2 picture
    static constexpr double kFrame = 1.0 / 30.0;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    class Strip;
    friend class Strip;
    void requestStill();
    bool sourceAt(double v, juce::File& file, double& start, juce::String& name) const;
    void updateButtons();
    void applyCuts(std::vector<ampsurd::video::Cut> cuts, const juce::String& what);
    void applyPictures(std::vector<ampsurd::video::Angle> a, std::vector<ampsurd::video::Use> u, const juce::String& what);
    void reselect();                                 // after an edit / UNDO: the selected item again (by its place)
    void fillShowBox();
    juce::String clockText(double v) const;

    PlayerRecorder& player;
    std::unique_ptr<Strip> strip;
    StillFrames stills;
    juce::Image still;
    juce::File stillFile;
    double stillT = -1.0;
    juce::String stillName;
    // the take's screen recording at the playhead (SCREEN BOX / SWAP), drawn over / under the camera picture
    StillFrames screenStills;
    juce::Image screenStill;
    juce::File screenStillFile;
    juce::Rectangle<int> lastBoxDrawn; // tests: where the box was drawn last (empty = none)
public:
    juce::Rectangle<int> boxDrawnForTest() const { return lastBoxDrawn; }
    juce::Rectangle<int> pictureDrawnForTest() const { return lastPictureDrawn; }
private:
    juce::Rectangle<int> lastPictureDrawn;
    juce::Rectangle<int> picture, infoArea, guideArea, statusArea;
    double pos = 0.0;
    double markFrom = -1.0, markTo = -1.0;
    int selKind = 0;
    double selFrom = 0.0, selTo = 0.0;              // the selected item's place (found again after edits)
    double previewStopAt = -1.0;
    juce::String status, notice;
    double noticeUntil = 0.0;
    bool noticeOk = true;
    juce::String editKey;                            // changes when cuts / pictures change (the still is asked again)
    juce::String lastGuide;

    juce::TextButton startBtn { "|<" }, back5 { "-5 s" }, frameBack { "< FRAME" }, playBtn { "PLAY" }, frameFwd { "FRAME >" },
        fwd5 { "+5 s" }, endBtn { ">|" };
    juce::TextButton markStartBtn { "MARK START" }, markEndBtn { "MARK END" }, clearMarkBtn { "CLEAR MARK" },
        zoomOutBtn { "ZOOM -" }, zoomInBtn { "ZOOM +" }, fitBtn { "FIT" };
    juce::TextButton cutBtn { "CUT" }, blackBtn { "BLACK" }, refilmBtn { "RE-FILM" }, refilmSoundBtn { "RE-FILM + SOUND" },
        addVideoBtn { "ADD VIDEO" };
    juce::ComboBox showBox;
    juce::TextButton selStartBack { "START <" }, selStartFwd { "START >" }, selEndBack { "END <" }, selEndFwd { "END >" },
        selChange { "CHANGE" }, selEarlier { "SYNC <" }, selLater { "SYNC >" }, selPreview { "PREVIEW" }, selRemove { "REMOVE" };
    juce::TextButton undoBtn { "UNDO" }, redoBtn { "REDO" }, saveBtn { "SAVE MP4" };
    juce::Rectangle<int> selLabelArea;
};
} // namespace ampsurd::ui
