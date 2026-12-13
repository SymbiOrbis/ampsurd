#include "VideoEditor.h"

#include "Theme.h"
#include "../player/ScreenOverlay.h"

#include <algorithm>
#include <cmath>

namespace ampsurd::ui
{
using namespace colours;

namespace
{
// a row of controls with preferred widths; narrower rows shrink them all alike
void layoutRow(juce::Rectangle<int> row, std::initializer_list<std::pair<juce::Component*, int>> items, int gap = 6)
{
    int want = 0, n = 0;
    for (const auto& it : items)
        if (it.first != nullptr && it.first->isVisible()) { want += it.second; ++n; }
    if (n == 0) return;
    const int avail = row.getWidth() - gap * (n - 1);
    const double scale = want > avail ? (double) avail / (double) want : 1.0;
    for (const auto& it : items)
    {
        if (it.first == nullptr || !it.first->isVisible()) continue;
        const int w = juce::jmax(24, (int) std::floor(it.second * scale));
        it.first->setBounds(row.removeFromLeft(w).withSizeKeepingCentre(w, juce::jmin(row.getHeight(), 28)));
        row.removeFromLeft(gap);
    }
}

const juce::Colour pictureBlue { 0xff4a90d9 };
} // namespace

// ---------------------------------------------------------------------------------------------
// the timeline of the whole take
class VideoEditor::Strip final : public juce::Component
{
public:
    Strip(VideoEditor& e, PlayerRecorder& p) : ed(e), player(p)
    {
        thumbs.onNew = [this] { repaint(); };
        setRepaintsOnMouseActivity(false);
    }

    void fit()
    {
        viewStart = 0.0;
        viewLen = juce::jmax(1.0, ed.duration());
        fitted = true;
        repaint();
    }
    void zoom(double factor)
    {
        const double centre = juce::jlimit(viewStart, viewStart + viewLen, ed.pos);
        const double d = juce::jmax(1.0, ed.duration());
        viewLen = juce::jlimit(1.0, d, viewLen * factor);
        viewStart = centre - viewLen * 0.5;
        clampView();
        fitted = juce::exactlyEqual(viewLen, d);
        repaint();
    }
    void follow()
    {
        // keeps the playhead in view (while playing / stepping)
        const double d = ed.duration();
        if (fitted && d > 0.0 && !juce::exactlyEqual(viewLen, juce::jmax(1.0, d))) { fit(); return; }
        if (ed.pos < viewStart || ed.pos > viewStart + viewLen) { viewStart = ed.pos - viewLen * 0.1; clampView(); }
    }

    void paint(juce::Graphics& g) override
    {
        const auto r = getLocalBounds();
        g.setColour(raised);
        g.fillRect(r);
        g.setColour(line);
        g.drawRect(r);
        const double d = ed.duration();
        if (d <= 0.0 || !player.takeHasVideo())
        {
            g.setColour(textFaint);
            g.setFont(Fonts::get().regular(12.0f));
            g.drawText("No video take yet", r, juce::Justification::centred, false);
            return;
        }
        auto ruler = r.withHeight(16);
        const auto band = bandArea();
        // the ruler: times
        {
            g.setFont(Fonts::get().regular(10.0f));
            const double minStep = 70.0 * viewLen / juce::jmax(1, r.getWidth());
            double step = 1.0;
            for (double s : { 0.1, 0.25, 0.5, 1.0, 2.0, 5.0, 10.0, 15.0, 30.0, 60.0, 120.0, 300.0, 600.0 })
                if (s >= minStep) { step = s; break; }
                else step = s;
            for (double t = std::ceil(viewStart / step) * step; t <= viewStart + viewLen; t += step)
            {
                const float x = timeToX(t);
                g.setColour(grid);
                g.drawVerticalLine((int) x, (float) ruler.getBottom() - 4.0f, (float) ruler.getBottom());
                g.setColour(textFaint);
                g.drawText(ed.clockText(t), juce::Rectangle<float>(x + 3.0f, (float) ruler.getY(), 70.0f, 14.0f), juce::Justification::centredLeft, false);
            }
        }
        // the pictures
        const double a = juce::jmax(0.0, viewStart), b = juce::jmin(d, viewStart + viewLen);
        {
            const float x0 = timeToX(a), x1 = timeToX(b);
            g.setColour(background);
            g.fillRect(juce::Rectangle<float>(x0, (float) band.getY(), x1 - x0, (float) band.getHeight()));
            if (ampsurd::video::toolsSupported())
            {
                const float th = (float) band.getHeight() - 2.0f, tw = th * 16.0f / 9.0f;
                const double minStep = (double) tw * viewLen / juce::jmax(1, getWidth());
                double step = 0.25;
                for (double s : { 0.1, 0.25, 0.5, 1.0, 2.0, 5.0, 10.0, 15.0, 30.0, 60.0, 120.0, 300.0, 600.0 })
                    if (s >= minStep) { step = s; break; }
                    else step = s;
                g.saveState();
                g.reduceClipRegion(band);
                int drawn = 0;
                for (double ts = std::floor(a / step) * step; ts < b && drawn < 200; ts += step, ++drawn)
                {
                    juce::File f;
                    double start = 0.0;
                    juce::String nm;
                    const double v = ts + step * 0.5;
                    ed.sourceAt(v, f, start, nm);
                    const double local = v - start;
                    if (local < 0.0) continue;
                    const auto img = thumbs.get(f, std::round(local * 4.0) / 4.0);
                    if (!img.isValid()) continue;
                    const float sx = timeToX(ts);
                    const auto cell = juce::Rectangle<float>(sx + 1.0f, (float) band.getY() + 1.0f,
                                                             juce::jmax(4.0f, juce::jmin(tw, (float) (step / viewLen * getWidth())) - 2.0f), th);
                    g.saveState();
                    g.reduceClipRegion(cell.toNearestInt());
                    g.drawImageWithin(img, (int) cell.getX(), (int) cell.getY(), (int) cell.getWidth(), (int) cell.getHeight(),
                                      juce::RectanglePlacement::fillDestination);
                    g.restoreState();
                }
                g.restoreState();
            }
        }
        // the other pictures (blue blocks with their names)
        const auto& uses = player.getVideoUses();
        const auto& angles = player.getVideoAngles();
        for (const auto& u : uses)
        {
            if (u.to < viewStart || u.from > viewStart + viewLen) continue;
            const auto rr = rangeRect(u.from, u.to, band);
            g.setColour(pictureBlue);
            g.drawRect(rr, 2.0f);
            const auto nb = rr.withHeight(14.0f);
            g.setColour(pictureBlue.withAlpha(0.9f));
            g.fillRect(nb);
            if (rr.getWidth() > 30.0f && juce::isPositiveAndBelow(u.angle, (int) angles.size()))
            {
                g.setColour(juce::Colours::white);
                g.setFont(Fonts::get().semibold(10.0f));
                g.drawText(angles[(size_t) u.angle].name, nb.reduced(3.0f, 0.0f), juce::Justification::centredLeft, true);
            }
        }
        // the cuts: picture + sound = hatched red (not in the video), picture only = black
        for (const auto& c : player.getVideoCuts())
        {
            if (c.to < viewStart || c.from > viewStart + viewLen) continue;
            const auto rr = rangeRect(c.from, c.to, band);
            if (c.withSound)
            {
                g.setColour(accent.withAlpha(0.35f));
                g.fillRect(rr);
                g.saveState();
                g.reduceClipRegion(rr.toNearestInt());
                g.setColour(accent.withAlpha(0.8f));
                for (float x = rr.getX() - rr.getHeight(); x < rr.getRight(); x += 8.0f)
                    g.drawLine(x, rr.getBottom(), x + rr.getHeight(), rr.getY(), 1.2f);
                g.restoreState();
            }
            else
            {
                g.setColour(juce::Colours::black.withAlpha(0.88f));
                g.fillRect(rr);
            }
            g.setColour(accent);
            g.drawRect(rr, 1.5f);
            if (rr.getWidth() > 34.0f)
            {
                g.setColour(juce::Colours::white);
                g.setFont(Fonts::get().semibold(10.0f));
                g.drawText(c.withSound ? "CUT" : "BLACK", rr.reduced(3.0f, 2.0f), juce::Justification::bottomLeft, true);
            }
        }
        // the marked part
        if (ed.markFrom >= 0.0)
        {
            const double mt = ed.markTo >= 0.0 ? ed.markTo : ed.markFrom;
            const auto rr = rangeRect(juce::jmin(ed.markFrom, mt), juce::jmax(ed.markFrom, mt), r.toFloat()).withTrimmedTop(16.0f);
            g.setColour(juce::Colours::white.withAlpha(0.16f));
            g.fillRect(rr);
            g.setColour(juce::Colours::white);
            g.drawLine(rr.getX(), rr.getY(), rr.getX(), rr.getBottom(), 2.0f);
            if (ed.markTo >= 0.0) g.drawLine(rr.getRight(), rr.getY(), rr.getRight(), rr.getBottom(), 2.0f);
            g.setFont(Fonts::get().semibold(10.0f));
            g.drawText("START", juce::Rectangle<float>(rr.getX() + 3.0f, rr.getY() + 1.0f, 50.0f, 12.0f), juce::Justification::centredLeft, false);
            if (ed.markTo >= 0.0)
                g.drawText("END", juce::Rectangle<float>(rr.getRight() - 33.0f, rr.getY() + 1.0f, 30.0f, 12.0f), juce::Justification::centredRight, false);
        }
        // the selected cut / picture
        if (ed.selKind != 0)
        {
            const auto rr = rangeRect(ed.selFrom, ed.selTo, band).expanded(1.0f, 2.0f);
            g.setColour(juce::Colours::white);
            g.drawRect(rr, 3.0f);
        }
        // the playhead
        {
            const float x = timeToX(ed.pos);
            if (x >= 0.0f && x <= (float) getWidth())
            {
                g.setColour(juce::Colours::white);
                g.drawLine(x, 0.0f, x, (float) getHeight(), 2.0f);
                juce::Path tri;
                tri.addTriangle(x - 6.0f, 0.0f, x + 6.0f, 0.0f, x, 8.0f);
                g.fillPath(tri);
            }
        }
        // the part beyond the video's end
        if (viewStart + viewLen > d)
        {
            const float xe = timeToX(d);
            g.setColour(background.withAlpha(0.8f));
            g.fillRect(juce::Rectangle<float>(xe, (float) band.getY(), (float) getWidth() - xe, (float) band.getHeight()));
        }
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (!player.takeHasVideo() || ed.duration() <= 0.0) return;
        downX = e.x;
        marking = false;
        edgeDrag = 0;
        const double t = xToTime((float) e.x);
        if (ed.selKind != 0)
        {
            if (std::abs(timeToX(ed.selFrom) - (float) e.x) <= 6.0f) { edgeDrag = 1; return; }
            if (std::abs(timeToX(ed.selTo) - (float) e.x) <= 6.0f) { edgeDrag = 2; return; }
        }
        downTime = juce::jlimit(0.0, ed.duration(), t);
    }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (!player.takeHasVideo() || ed.duration() <= 0.0) return;
        const double t = juce::jlimit(0.0, ed.duration(), xToTime((float) e.x));
        if (edgeDrag != 0)
        {
            dragEdgeTime = t;
            ed.pos = t;
            ed.requestStill();
            repaint();
            return;
        }
        if (!marking && std::abs(e.x - downX) > 4)
        {
            marking = true;
            ed.selKind = 0;
        }
        if (marking)
        {
            ed.markFrom = juce::jmin(downTime, t);
            ed.markTo = juce::jmax(downTime, t);
            ed.pos = t;
            ed.requestStill();
            ed.updateButtons();
            ed.repaint();
        }
    }
    void mouseUp(const juce::MouseEvent& e) override
    {
        if (!player.takeHasVideo() || ed.duration() <= 0.0) return;
        if (edgeDrag != 0)
        {
            const bool start = edgeDrag == 1;
            edgeDrag = 0;
            if (std::abs(e.x - downX) > 1) ed.setSelectedRange(start ? dragEdgeTime : ed.selFrom, start ? ed.selTo : dragEdgeTime);
            return;
        }
        if (marking)
        {
            marking = false;
            if (!ed.hasMark()) ed.clearMark();
            ed.setStatus(ed.hasMark() ? juce::String("Part marked.") : juce::String());
            ed.repaint();
            return;
        }
        // a click: a cut / a picture there is selected (a second click on it: nothing selected), the playhead goes there
        const double t = juce::jlimit(0.0, ed.duration(), xToTime((float) e.x));
        const bool onBand = bandArea().contains(e.getPosition());
        if (onBand) ed.selectAt(t);
        ed.setPosition(t);
    }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        if (std::abs(w.deltaX) > std::abs(w.deltaY) || e.mods.isShiftDown())
        {
            const float dd = std::abs(w.deltaX) > std::abs(w.deltaY) ? w.deltaX : w.deltaY;
            viewStart -= (double) dd * 0.3 * viewLen;
            clampView();
            repaint();
            return;
        }
        zoom(w.deltaY > 0 ? 0.8 : 1.25);
    }

    VideoThumbs thumbs;

private:
    juce::Rectangle<int> bandArea() const { return getLocalBounds().withTrimmedTop(18).reduced(0, 2); }
    float timeToX(double t) const { return (float) ((t - viewStart) / viewLen * getWidth()); }
    double xToTime(float x) const { return viewStart + (double) x / juce::jmax(1, getWidth()) * viewLen; }
    juce::Rectangle<float> rangeRect(double from, double to, juce::Rectangle<float> band) const
    {
        const float x0 = juce::jmax(0.0f, timeToX(from)), x1 = juce::jmin((float) getWidth(), timeToX(to));
        return { x0, band.getY(), juce::jmax(2.0f, x1 - x0), band.getHeight() };
    }
    juce::Rectangle<float> rangeRect(double from, double to, juce::Rectangle<int> band) const { return rangeRect(from, to, band.toFloat()); }
    void clampView()
    {
        const double d = juce::jmax(1.0, ed.duration());
        viewLen = juce::jlimit(1.0, d, viewLen);
        viewStart = juce::jlimit(0.0, juce::jmax(0.0, d - viewLen), viewStart);
    }

    VideoEditor& ed;
    PlayerRecorder& player;
    double viewStart = 0.0, viewLen = 10.0;
    bool fitted = true;
    int downX = 0;
    double downTime = 0.0, dragEdgeTime = 0.0;
    bool marking = false;
    int edgeDrag = 0; // 1 the selected item's start, 2 its end
};

// ---------------------------------------------------------------------------------------------
VideoEditor::VideoEditor(PlayerRecorder& p) : player(p)
{
    setOpaque(true);
    strip = std::make_unique<Strip>(*this, player);
    addAndMakeVisible(*strip);
    stills.onReady = [this](const juce::Image& img, const juce::File& f, double t) {
        still = img;
        stillFile = f;
        stillT = t;
        repaint(picture);
    };
    screenStills.onReady = [this](const juce::Image& img, const juce::File& f, double) {
        screenStill = img;
        screenStillFile = f;
        repaint(picture);
    };
    auto tip = [](juce::Button& b, const char* t) { b.setTooltip(t); b.setWantsKeyboardFocus(false); };
    auto add = [this](juce::Component& c) { addAndMakeVisible(c); };

    tip(startBtn, "To the start of the video");
    startBtn.onClick = [this] { setPosition(0.0); };
    tip(back5, "5 seconds back");
    back5.onClick = [this] { setPosition(pos - 5.0); };
    tip(frameBack, "One picture back (stops playing). Finds the exact place for MARK START / MARK END");
    frameBack.onClick = [this] { if (isPlaying && isPlaying() && onStop) onStop(); setPosition(std::round(pos / kFrame) * kFrame - kFrame); };
    tip(playBtn, "Plays the video from the playhead as it will be saved (cuts skipped or black, other pictures shown), with AMPSURD's sound. Again: stop");
    playBtn.onClick = [this] {
        previewStopAt = -1.0;
        if (isPlaying && isPlaying()) { if (onStop) onStop(); }
        else if (onPlay) onPlay(pos >= duration() - 0.2 ? 0.0 : pos);
    };
    tip(frameFwd, "One picture forward (stops playing)");
    frameFwd.onClick = [this] { if (isPlaying && isPlaying() && onStop) onStop(); setPosition(std::round(pos / kFrame) * kFrame + kFrame); };
    tip(fwd5, "5 seconds forward");
    fwd5.onClick = [this] { setPosition(pos + 5.0); };
    tip(endBtn, "To the end of the video");
    endBtn.onClick = [this] { setPosition(duration() - kFrame); };
    for (auto* b : { &startBtn, &back5, &frameBack, &playBtn, &frameFwd, &fwd5, &endBtn }) add(*b);

    tip(markStartBtn, "The marked part starts here (at the playhead). You can also drag across the timeline");
    markStartBtn.onClick = [this] { markStart(); };
    tip(markEndBtn, "The marked part ends here (at the playhead)");
    markEndBtn.onClick = [this] { markEnd(); };
    tip(clearMarkBtn, "Nothing marked");
    clearMarkBtn.onClick = [this] { clearMark(); setStatus({}); };
    tip(zoomOutBtn, "See more of the video on the timeline");
    zoomOutBtn.onClick = [this] { strip->zoom(2.0); };
    tip(zoomInBtn, "See the timeline closer (around the playhead)");
    zoomInBtn.onClick = [this] { strip->zoom(0.5); };
    tip(fitBtn, "The whole video on the timeline");
    fitBtn.onClick = [this] { strip->fit(); };
    for (auto* b : { &markStartBtn, &markEndBtn, &clearMarkBtn, &zoomOutBtn, &zoomInBtn, &fitBtn }) add(*b);

    tip(cutBtn, "CUT: the marked part goes out of the video - picture AND sound (the video gets shorter)");
    cutBtn.onClick = [this] { cutMarked(true); };
    tip(blackBtn, "BLACK: the picture of the marked part goes (black there), the sound goes on");
    blackBtn.onClick = [this] { cutMarked(false); };
    tip(refilmBtn, "RE-FILM: the marked part is filmed again - it plays from 3 s before, you play along, the camera films only that part");
    refilmBtn.onClick = [this] { if (hasMark() && onRefilm) onRefilm(markFrom, markTo, false); };
    tip(refilmSoundBtn, "RE-FILM + SOUND: as RE-FILM, and the armed tracks are punched in over the marked part too");
    refilmSoundBtn.onClick = [this] { if (hasMark() && onRefilm) onRefilm(markFrom, markTo, true); };
    showBox.setTooltip("SHOW: another picture in the marked part - CAMERA 2, a RE-FILM or an added video (or your own camera again)");
    showBox.setTextWhenNothingSelected("SHOW...");
    showBox.setTextWhenNoChoicesAvailable("SHOW: no other picture yet");
    showBox.onChange = [this] {
        const int id = showBox.getSelectedId();
        showBox.setSelectedId(0, juce::dontSendNotification);
        if (id == 1) showMarked(-1);
        else if (id >= 100) showMarked(id - 100);
    };
    tip(addVideoBtn, "ADD VIDEO: a video from your phone or another camera, lined up by its sound. With a marked part it is shown there");
    addVideoBtn.onClick = [this] { if (onAddVideo) onAddVideo(hasMark() ? markFrom : 0.0, hasMark() ? markTo : 0.0); };
    for (juce::Component* c : { (juce::Component*) &cutBtn, (juce::Component*) &blackBtn, (juce::Component*) &refilmBtn,
                                (juce::Component*) &refilmSoundBtn, (juce::Component*) &showBox, (juce::Component*) &addVideoBtn })
        add(*c);
    cutBtn.getProperties().set("redAlways", true);

    tip(selStartBack, "The selected part starts one picture earlier");
    selStartBack.onClick = [this] { moveSelectedEdge(true, -1); };
    tip(selStartFwd, "The selected part starts one picture later");
    selStartFwd.onClick = [this] { moveSelectedEdge(true, 1); };
    tip(selEndBack, "The selected part ends one picture earlier");
    selEndBack.onClick = [this] { moveSelectedEdge(false, -1); };
    tip(selEndFwd, "The selected part ends one picture later");
    selEndFwd.onClick = [this] { moveSelectedEdge(false, 1); };
    tip(selChange, "The selected cut: picture + sound <-> picture only (black)");
    selChange.onClick = [this] { changeSelected(); };
    tip(selEarlier, "The selected picture is late: show it 1/30 s earlier (everywhere it is shown)");
    selEarlier.onClick = [this] { syncSelected(-1); };
    tip(selLater, "The selected picture is early: show it 1/30 s later (everywhere it is shown)");
    selLater.onClick = [this] { syncSelected(1); };
    tip(selPreview, "Plays from 3 s before to 3 s after the selected part - to check the joins");
    selPreview.onClick = [this] { previewSelected(); };
    tip(selRemove, "Removes the selected cut / shows your own camera there again");
    selRemove.onClick = [this] { removeSelected(); };
    for (auto* b : { &selStartBack, &selStartFwd, &selEndBack, &selEndFwd, &selChange, &selEarlier, &selLater, &selPreview, &selRemove }) add(*b);

    tip(undoBtn, "Takes the last change back (also Ctrl+Z)");
    undoBtn.onClick = [this] { if (onUndo) onUndo(); };
    tip(redoBtn, "Does the change again (also Ctrl+Y)");
    redoBtn.onClick = [this] { if (onRedo) onRedo(); };
    tip(saveBtn, "Saves the video with all its changes as a new MP4 in Documents / AMPSURD / Recordings (earlier ones stay)");
    saveBtn.onClick = [this] { if (onSave) onSave(); };
    for (auto* b : { &undoBtn, &redoBtn, &saveBtn }) add(*b);
    updateButtons();
}

VideoEditor::~VideoEditor() = default;

double VideoEditor::duration() const
{
    if (!player.takeHasVideo()) return 0.0;
    return juce::jmax(0.0, player.videoTimeOfSong(player.getLengthSeconds()));
}

juce::String VideoEditor::clockText(double v) const
{
    v = juce::jmax(0.0, v);
    const int cs = (int) std::floor(v * 100.0 + 0.5);
    return juce::String(cs / 6000) + ":" + juce::String((cs / 100) % 60).paddedLeft('0', 2) + "." + juce::String(cs % 100).paddedLeft('0', 2);
}

bool VideoEditor::sourceAt(double v, juce::File& file, double& start, juce::String& name) const
{
    const auto& uses = player.getVideoUses();
    const auto& angles = player.getVideoAngles();
    const auto& parts = player.getTakeScreen().cameraParts;
    file = player.getTakeVideo();
    start = 0.0;
    name = parts.empty() ? juce::String() : juce::String("CAM 1");
    const int ai = ampsurd::video::angleAt(uses, v);
    if (ai >= 0 && ai < (int) angles.size() && v - angles[(size_t) ai].start >= 0.0)
    {
        file = angles[(size_t) ai].file;
        start = angles[(size_t) ai].start;
        name = angles[(size_t) ai].name;
        return true;
    }
    if (const auto pi = ampsurd::screen::partAt(parts, v); pi > 0)
    {
        file = parts[pi - 1].file;
        start = parts[pi - 1].start;
        name = "CAM " + juce::String((int) pi + 1);
        return true;
    }
    return false;
}

void VideoEditor::setPosition(double v)
{
    const double d = duration();
    v = juce::jlimit(0.0, juce::jmax(0.0, d - 0.001), v);
    pos = v;
    if (isPlaying && isPlaying())
    {
        if (onSeekWhilePlaying) onSeekWhilePlaying(v);
    }
    else
        requestStill();
    strip->follow();
    strip->repaint();
    repaint(infoArea);
    repaint(guideArea);
}

void VideoEditor::requestStill()
{
    if (!player.takeHasVideo() || picture.isEmpty()) return;
    juce::File f;
    double start = 0.0;
    juce::String nm;
    sourceAt(pos, f, start, nm);
    stillName = nm;
    const double local = juce::jmax(0.0, pos - start);
    const float scale = juce::jmax(1.0f, (float) juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->scale);
    stills.request(f, local, juce::jmin(1920, (int) (picture.getWidth() * scale)), juce::jmin(1080, (int) (picture.getHeight() * scale)));
    // the screen recording at that moment (for the box / SWAP)
    const auto& ov = player.getTakeScreen();
    const auto key = ampsurd::screen::boxAt(ov.keys, pos);
    if (ov.file.existsAsFile() && (key.visible || key.swapped) && pos >= ov.offsetSeconds)
        screenStills.request(ov.file, pos - ov.offsetSeconds, juce::jmin(1920, (int) (picture.getWidth() * scale)),
                             juce::jmin(1080, (int) (picture.getHeight() * scale)));
    repaint(picture);
}

void VideoEditor::markStart()
{
    markFrom = pos;
    if (markTo >= 0.0 && markTo <= markFrom + ampsurd::video::kMinCutSeconds) markTo = -1.0;
    selKind = 0;
    setStatus("START marked at " + clockText(pos) + ".");
    updateButtons();
    strip->repaint();
    repaint();
}

void VideoEditor::markEnd()
{
    if (markFrom < 0.0) { setStatus("Press MARK START first (where the part begins)."); return; }
    if (pos <= markFrom + ampsurd::video::kMinCutSeconds)
    {
        setStatus("The end must be after the start (" + clockText(markFrom) + "): go further with PLAY, FRAME > or a click on the timeline.");
        return;
    }
    markTo = pos;
    selKind = 0;
    setStatus("Marked " + clockText(markFrom) + " - " + clockText(markTo) + ".");
    updateButtons();
    strip->repaint();
    repaint();
}

void VideoEditor::clearMark()
{
    markFrom = markTo = -1.0;
    updateButtons();
    strip->repaint();
    repaint();
}

void VideoEditor::applyCuts(std::vector<ampsurd::video::Cut> cuts, const juce::String& what)
{
    player.setVideoCuts(std::move(cuts));
    setStatus(what + " (UNDO takes it back; SAVE MP4 saves the video with it).");
    reselect();
    requestStill();
    strip->repaint();
    repaint();
}

void VideoEditor::applyPictures(std::vector<ampsurd::video::Angle> a, std::vector<ampsurd::video::Use> u, const juce::String& what)
{
    player.setVideoPictures(std::move(a), std::move(u));
    setStatus(what + " (UNDO takes it back; SAVE MP4 saves the video with it).");
    reselect();
    requestStill();
    strip->repaint();
    repaint();
}

void VideoEditor::cutMarked(bool withSound)
{
    if (!hasMark()) { setStatus("Mark a part first: MARK START and MARK END (or drag across the timeline)."); return; }
    auto cuts = player.getVideoCuts();
    cuts.push_back({ markFrom, markTo, withSound });
    const double a = markFrom, b = markTo;
    clearMark();
    selKind = 1;
    selFrom = a;
    selTo = b;
    pos = a;
    applyCuts(cuts, withSound ? "CUT " + juce::String(b - a, 2) + " s (picture + sound)" : "BLACK " + juce::String(b - a, 2) + " s (the sound goes on)");
}

void VideoEditor::showMarked(int angle)
{
    if (!hasMark()) { setStatus("Mark a part first: MARK START and MARK END (or drag across the timeline)."); return; }
    auto angles = player.getVideoAngles();
    if (angle >= (int) angles.size()) return;
    auto uses = ampsurd::video::addUse(player.getVideoUses(), { markFrom, markTo, angle });
    const double a = markFrom, b = markTo;
    clearMark();
    selKind = angle >= 0 ? 2 : 0;
    selFrom = a;
    selTo = b;
    pos = a;
    applyPictures(angles, uses, angle < 0 ? juce::String("Your own camera shown there again") : angles[(size_t) angle].name + " shown " + clockText(a) + " - " + clockText(b));
}

void VideoEditor::selectAt(double v)
{
    const auto& cuts = player.getVideoCuts();
    const int ci = ampsurd::video::cutAt(cuts, v);
    if (ci >= 0)
    {
        const auto& c = cuts[(size_t) ci];
        const bool same = selKind == 1 && juce::exactlyEqual(selFrom, c.from) && juce::exactlyEqual(selTo, c.to);
        selKind = same ? 0 : 1;
        selFrom = c.from;
        selTo = c.to;
    }
    else
    {
        const auto& uses = player.getVideoUses();
        int ui = -1;
        for (int i = 0; i < (int) uses.size(); ++i)
            if (v >= uses[(size_t) i].from && v < uses[(size_t) i].to) ui = i;
        if (ui >= 0)
        {
            const auto& u = uses[(size_t) ui];
            const bool same = selKind == 2 && juce::exactlyEqual(selFrom, u.from) && juce::exactlyEqual(selTo, u.to);
            selKind = same ? 0 : 2;
            selFrom = u.from;
            selTo = u.to;
        }
        else
            selKind = 0;
    }
    if (selKind != 0) clearMark();
    updateButtons();
    strip->repaint();
    repaint();
}

void VideoEditor::reselect()
{
    if (selKind == 0) return;
    const double mid = 0.5 * (selFrom + selTo);
    if (selKind == 1)
    {
        const auto& cuts = player.getVideoCuts();
        const int ci = ampsurd::video::cutAt(cuts, mid);
        if (ci < 0) { selKind = 0; return; }
        selFrom = cuts[(size_t) ci].from;
        selTo = cuts[(size_t) ci].to;
        return;
    }
    const auto& uses = player.getVideoUses();
    for (const auto& u : uses)
        if (mid >= u.from && mid < u.to) { selFrom = u.from; selTo = u.to; return; }
    selKind = 0;
}

void VideoEditor::setSelectedRange(double from, double to)
{
    if (selKind == 0) return;
    const double d = duration();
    from = juce::jlimit(0.0, d, from);
    to = juce::jlimit(0.0, d, to);
    if (to - from < ampsurd::video::kMinCutSeconds) { setStatus("That would make it too short - REMOVE takes it away."); strip->repaint(); return; }
    const double mid = 0.5 * (selFrom + selTo);
    if (selKind == 1)
    {
        auto cuts = player.getVideoCuts();
        const int ci = ampsurd::video::cutAt(cuts, mid);
        if (ci < 0) return;
        cuts[(size_t) ci].from = from;
        cuts[(size_t) ci].to = to;
        selFrom = from;
        selTo = to;
        applyCuts(cuts, "The cut is now " + clockText(from) + " - " + clockText(to));
        return;
    }
    auto uses = player.getVideoUses();
    int ui = -1;
    for (int i = 0; i < (int) uses.size(); ++i)
        if (mid >= uses[(size_t) i].from && mid < uses[(size_t) i].to) ui = i;
    if (ui < 0) return;
    const int angle = uses[(size_t) ui].angle;
    uses.erase(uses.begin() + ui);
    uses = ampsurd::video::addUse(uses, { from, to, angle });
    selFrom = from;
    selTo = to;
    const auto& angles = player.getVideoAngles();
    applyPictures(angles, uses, (juce::isPositiveAndBelow(angle, (int) angles.size()) ? angles[(size_t) angle].name : juce::String("The picture"))
                                    + " is now shown " + clockText(from) + " - " + clockText(to));
}

void VideoEditor::moveSelectedEdge(bool start, int frames)
{
    if (selKind == 0) return;
    const double step = kFrame * frames;
    const double from = start ? selFrom + step : selFrom, to = start ? selTo : selTo + step;
    setSelectedRange(from, to);
    // the picture at the moved edge
    pos = juce::jlimit(0.0, duration(), start ? selFrom : selTo - kFrame);
    requestStill();
    strip->repaint();
}

void VideoEditor::removeSelected()
{
    if (selKind == 1)
    {
        auto cuts = player.getVideoCuts();
        const int ci = ampsurd::video::cutAt(cuts, 0.5 * (selFrom + selTo));
        if (ci < 0) return;
        cuts.erase(cuts.begin() + ci);
        selKind = 0;
        applyCuts(cuts, "Cut removed");
    }
    else if (selKind == 2)
    {
        auto uses = ampsurd::video::addUse(player.getVideoUses(), { selFrom, selTo, -1 });
        selKind = 0;
        applyPictures(player.getVideoAngles(), uses, "Your own camera shown there again");
    }
    updateButtons();
}

void VideoEditor::changeSelected()
{
    if (selKind != 1) return;
    auto cuts = player.getVideoCuts();
    const int ci = ampsurd::video::cutAt(cuts, 0.5 * (selFrom + selTo));
    if (ci < 0) return;
    auto& c = cuts[(size_t) ci];
    c.withSound = !c.withSound;
    const bool ws = c.withSound;
    applyCuts(cuts, ws ? "Now CUT: picture + sound" : "Now BLACK: picture only, the sound goes on");
}

void VideoEditor::syncSelected(int frames)
{
    if (selKind != 2) return;
    const double mid = 0.5 * (selFrom + selTo);
    const int ai = ampsurd::video::angleAt(player.getVideoUses(), mid);
    auto angles = player.getVideoAngles();
    if (!juce::isPositiveAndBelow(ai, (int) angles.size())) return;
    angles[(size_t) ai].start += kFrame * frames;
    const auto name = angles[(size_t) ai].name;
    applyPictures(angles, player.getVideoUses(), name + " shown 1/30 s " + (frames < 0 ? "earlier" : "later"));
}

void VideoEditor::previewSelected()
{
    if (selKind == 0 || !onPlay) return;
    if (isPlaying && isPlaying() && onStop) onStop();
    const double from = juce::jmax(0.0, selFrom - 3.0);
    pos = from;
    onPlay(from);
    previewStopAt = selTo + 3.0;
}

void VideoEditor::fillShowBox()
{
    const auto& angles = player.getVideoAngles();
    juce::String key;
    for (const auto& a : angles) key << a.name << '|';
    if (showBox.getProperties()["key"].toString() == key && showBox.getNumItems() > 0) return;
    showBox.getProperties().set("key", key);
    showBox.clear(juce::dontSendNotification);
    if (angles.empty()) return;
    for (int i = 0; i < (int) angles.size(); ++i) showBox.addItem("SHOW " + angles[(size_t) i].name, 100 + i);
    showBox.addItem("SHOW my camera again", 1);
}

void VideoEditor::updateButtons()
{
    const bool has = player.takeHasVideo() && duration() > 0.0;
    const bool playing = isPlaying && isPlaying();
    for (auto* b : { &startBtn, &back5, &frameBack, &playBtn, &frameFwd, &fwd5, &endBtn, &markStartBtn, &zoomOutBtn, &zoomInBtn, &fitBtn, &addVideoBtn })
        b->setEnabled(has);
    markEndBtn.setEnabled(has && markFrom >= 0.0);
    clearMarkBtn.setEnabled(has && markFrom >= 0.0);
    const bool mark = has && hasMark();
    for (auto* b : { &cutBtn, &blackBtn }) b->setEnabled(mark);
    for (auto* b : { &refilmBtn, &refilmSoundBtn }) b->setEnabled(mark && !playing);
    fillShowBox();
    showBox.setEnabled(mark && showBox.getNumItems() > 0);
    const juce::String playText = playing ? juce::String::charToString((juce::juce_wchar) 0x25A0) + " STOP"
                                          : juce::String::charToString((juce::juce_wchar) 0x25B6) + " PLAY";
    if (playBtn.getButtonText() != playText) playBtn.setButtonText(playText);
    playBtn.setToggleState(playing, juce::dontSendNotification);
    const bool cut = selKind == 1, pic = selKind == 2;
    bool layout = false;
    auto vis = [&layout](juce::Component& c, bool v) { if (c.isVisible() != v) { c.setVisible(v); layout = true; } };
    for (auto* b : { &selStartBack, &selStartFwd, &selEndBack, &selEndFwd, &selPreview, &selRemove }) vis(*b, cut || pic);
    vis(selChange, cut);
    vis(selEarlier, pic);
    vis(selLater, pic);
    if (cut)
    {
        const auto& cuts = player.getVideoCuts();
        const int ci = ampsurd::video::cutAt(cuts, 0.5 * (selFrom + selTo));
        const juce::String t = ci >= 0 && cuts[(size_t) ci].withSound ? "MAKE IT BLACK" : "MAKE IT A CUT";
        if (selChange.getButtonText() != t) selChange.setButtonText(t);
    }
    if (selRemove.getButtonText() != (pic ? "MY CAMERA" : "REMOVE")) selRemove.setButtonText(pic ? "MY CAMERA" : "REMOVE");
    undoBtn.setEnabled(canUndo && canUndo());
    redoBtn.setEnabled(canRedo && canRedo());
    saveBtn.setEnabled(has && canSave && canSave());
    if (layout) resized();
}

juce::String VideoEditor::guideText() const
{
    const bool playing = isPlaying && isPlaying();
    if (!player.takeHasVideo() || duration() <= 0.0) return "No video take yet: record one in RECORD, then come back here to edit it.";
    if (playing && previewStopAt > 0.0) return "PREVIEW: watch the joins - it stops by itself.";
    if (playing) return "Playing as it will be saved. STOP: the same button. A click on the timeline jumps there.";
    if (selKind == 1) return "Selected cut: START / END move its edges one picture, " + juce::String("MAKE IT ... changes its kind, PREVIEW plays the join, REMOVE takes it away.");
    if (selKind == 2) return "Selected picture: START / END move its edges, SYNC < / > if it is late / early, PREVIEW plays it, MY CAMERA shows your camera there again.";
    if (markFrom >= 0.0 && markTo < 0.0)
        return "START is marked at " + clockText(markFrom) + ". Now go to where the part ends (PLAY, FRAME >, or click the timeline) and press MARK END.";
    if (hasMark())
        return "Marked " + clockText(markFrom) + " - " + clockText(markTo) + " (" + juce::String(markTo - markFrom, 2)
               + " s): CUT takes it out, BLACK hides its picture, RE-FILM films it again, SHOW puts another picture there.";
    return "Find the place (PLAY, the FRAME buttons or a click on the timeline), then MARK START and MARK END - or drag across the timeline. Click a cut to change it.";
}

void VideoEditor::refresh()
{
    const bool playing = isPlaying && isPlaying();
    if (playing && playPosition)
    {
        const double p = playPosition();
        if (std::abs(p - pos) > 1.0e-4) { pos = p; strip->follow(); strip->repaint(); repaint(infoArea); }
        if (previewStopAt > 0.0 && pos >= previewStopAt) { previewStopAt = -1.0; if (onStop) onStop(); requestStill(); }
    }
    else if (previewStopAt > 0.0) previewStopAt = -1.0;
    // edits (also UNDO / REDO, a RE-FILM or an added video): the selection, the picture and the timeline again
    juce::String key;
    key << (player.takeHasVideo() ? player.getTakeVideo().getFullPathName() : juce::String()) << '#' << duration();
    for (const auto& c : player.getVideoCuts()) key << c.from << ',' << c.to << (c.withSound ? 's' : 'p') << ';';
    for (const auto& u : player.getVideoUses()) key << u.from << ',' << u.to << ',' << u.angle << ';';
    for (const auto& a : player.getVideoAngles()) key << a.start << a.name << ';';
    for (const auto& k : player.getTakeScreen().keys) key << k.t << (k.visible ? 'v' : 'h') << (k.swapped ? 's' : 'n') << k.rect.toString() << ';';
    if (key != editKey)
    {
        const bool takeChanged = editKey.upToFirstOccurrenceOf("#", false, false) != key.upToFirstOccurrenceOf("#", false, false);
        editKey = key;
        if (takeChanged) { clearMark(); selKind = 0; pos = 0.0; strip->fit(); }
        reselect();
        if (!playing) requestStill();
        strip->repaint();
        repaint();
    }
    if (noticeUntil > 0.0 && juce::Time::getMillisecondCounterHiRes() > noticeUntil) { noticeUntil = 0.0; notice.clear(); repaint(picture); }
    updateButtons();
    const auto g = guideText();
    if (g != lastGuide) { lastGuide = g; repaint(guideArea); }
    repaint(infoArea);
}

void VideoEditor::setStatus(const juce::String& s)
{
    if (s == status) return;
    status = s;
    repaint(statusArea);
}

void VideoEditor::showNotice(const juce::String& text, double seconds, bool ok)
{
    notice = text;
    noticeOk = ok;
    noticeUntil = text.isEmpty() ? 0.0 : juce::Time::getMillisecondCounterHiRes() + seconds * 1000.0;
    repaint(picture);
}

void VideoEditor::resized()
{
    auto r = getLocalBounds();
    statusArea = r.removeFromBottom(18);
    guideArea = r.removeFromBottom(22);
    r.removeFromBottom(2);
    auto rowE = r.removeFromBottom(32);
    auto rowD = r.removeFromBottom(32);
    auto rowC = r.removeFromBottom(32);
    auto rowB = r.removeFromBottom(32);
    auto rowA = r.removeFromBottom(32);
    r.removeFromBottom(4);
    strip->setBounds(r.removeFromBottom(juce::jlimit(64, 92, r.getHeight() / 4)));
    r.removeFromBottom(6);
    picture = r;

    infoArea = rowA.removeFromRight(juce::jmin(150, rowA.getWidth() / 5));
    layoutRow(rowA, { { &startBtn, 44 }, { &back5, 56 }, { &frameBack, 84 }, { &playBtn, 92 }, { &frameFwd, 84 }, { &fwd5, 56 }, { &endBtn, 44 } });
    {
        auto right = rowB.removeFromRight(juce::jmin(220, rowB.getWidth() / 3));
        layoutRow(rowB, { { &markStartBtn, 110 }, { &markEndBtn, 100 }, { &clearMarkBtn, 104 } });
        layoutRow(right, { { &zoomOutBtn, 72 }, { &zoomInBtn, 72 }, { &fitBtn, 52 } });
    }
    layoutRow(rowC, { { &cutBtn, 64 }, { &blackBtn, 72 }, { &refilmBtn, 84 }, { &refilmSoundBtn, 140 }, { &showBox, 170 }, { &addVideoBtn, 104 } });
    selLabelArea = rowD.removeFromLeft(selKind == 0 ? rowD.getWidth() : juce::jmin(130, rowD.getWidth() / 5));
    layoutRow(rowD, { { &selStartBack, 76 }, { &selStartFwd, 76 }, { &selEndBack, 66 }, { &selEndFwd, 66 }, { &selChange, 122 },
                      { &selEarlier, 70 }, { &selLater, 70 }, { &selPreview, 84 }, { &selRemove, 96 } });
    {
        layoutRow(rowE.removeFromLeft(juce::jmin(160, rowE.getWidth() / 3)), { { &undoBtn, 76 }, { &redoBtn, 76 } });
        auto right = rowE.removeFromRight(juce::jmin(120, rowE.getWidth() / 2));
        layoutRow(right, { { &saveBtn, 120 } });
    }
    requestStill();
}

void VideoEditor::paint(juce::Graphics& g)
{
    g.fillAll(background);
    const bool has = player.takeHasVideo() && duration() > 0.0;
    const bool playing = isPlaying && isPlaying();
    // the picture
    g.setColour(juce::Colours::black);
    g.fillRect(picture);
    if (!playing)
    {
        const auto& cuts = player.getVideoCuts();
        const int ci = has ? ampsurd::video::cutAt(cuts, pos) : -1;
        const bool black = ci >= 0 && !cuts[(size_t) ci].withSound;
        lastBoxDrawn = {};
        lastPictureDrawn = {};
        if (has && still.isValid() && !black)
        {
            g.setImageResamplingQuality(juce::Graphics::mediumResamplingQuality);
            // the camera picture as in the saved video, with the SCREEN BOX / SWAP where the saved video has them
            const auto pic = juce::RectanglePlacement(juce::RectanglePlacement::centred)
                                 .appliedTo(still.getBounds().toDouble(), picture.toDouble()).toNearestInt();
            lastPictureDrawn = pic;
            const auto& ov = player.getTakeScreen();
            const auto key = ampsurd::screen::boxAt(ov.keys, pos);
            const bool screenThere = ov.file.existsAsFile() && pos >= ov.offsetSeconds;
            const auto box = screenThere && key.visible
                                 ? ampsurd::screen::boxInPicture(key.rect, key.aspect > 0.0 ? key.aspect : ov.previewAspect, pic.getWidth(), pic.getHeight())
                                       + pic.getPosition()
                                 : juce::Rectangle<int>();
            auto drawIn = [&g](const juce::Image& img, juce::Rectangle<int> area) {
                if (img.isValid() && !area.isEmpty())
                    g.drawImageWithin(img, area.getX(), area.getY(), area.getWidth(), area.getHeight(), juce::RectanglePlacement::centred);
            };
            auto drawBox = [&](const juce::Image& inside) {
                if (box.isEmpty()) return;
                g.setColour(juce::Colour(0xffd6d6d6));
                g.fillRect(box);
                g.setColour(juce::Colours::black);
                g.fillRect(box.reduced(2));
                drawIn(inside, box.reduced(2));
                lastBoxDrawn = box;
            };
            if (screenThere && key.swapped)
            {
                g.setColour(juce::Colours::black);
                g.fillRect(pic);
                drawIn(screenStill, pic); // the screen large (fitted into the camera's shape), the camera in the box
                drawBox(still);
            }
            else
            {
                g.drawImageWithin(still, picture.getX(), picture.getY(), picture.getWidth(), picture.getHeight(), juce::RectanglePlacement::centred);
                drawBox(screenStill);
            }
        }
        g.setFont(Fonts::get().regular(13.0f));
        g.setColour(textDim);
        if (!has)
            g.drawFittedText("No video take yet.\nRecord one in RECORD (VIDEO), then edit it here.", picture.reduced(20), juce::Justification::centred, 3);
        else if (!ampsurd::video::toolsSupported())
            g.drawFittedText("The picture is shown on Windows and macOS.", picture.reduced(20), juce::Justification::centred, 2);
        if (ci >= 0)
        {
            const bool ws = cuts[(size_t) ci].withSound;
            if (ws)
            {
                g.setColour(juce::Colours::black.withAlpha(0.55f));
                g.fillRect(picture);
            }
            const auto tag = picture.withSizeKeepingCentre(juce::jmin(picture.getWidth() - 20, 420), 40);
            g.setColour(accent.withAlpha(0.92f));
            g.fillRoundedRectangle(tag.toFloat(), 4.0f);
            g.setColour(juce::Colours::white);
            g.setFont(Fonts::get().semibold(14.0f));
            g.drawFittedText(ws ? "CUT: picture + sound - not in the saved video" : "BLACK: the picture is cut, the sound goes on", tag.reduced(10, 0),
                             juce::Justification::centred, 1, 0.8f);
        }
        if (has && stillName.isNotEmpty())
        {
            g.setFont(Fonts::get().semibold(12.0f));
            const int w = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), stillName) + 16;
            const auto tag = juce::Rectangle<int>(picture.getX() + 8, picture.getY() + 8, w, 22);
            g.setColour(pictureBlue.withAlpha(0.9f));
            g.fillRoundedRectangle(tag.toFloat(), 3.0f);
            g.setColour(juce::Colours::white);
            g.drawText(stillName, tag, juce::Justification::centred, false);
        }
    }
    g.setColour(line);
    g.drawRect(picture);
    if (notice.isNotEmpty())
    {
        g.setFont(Fonts::get().semibold(13.0f));
        const int w = juce::jmin(picture.getWidth() - 20, juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), notice) + 40);
        const auto box = juce::Rectangle<int>(picture.getCentreX() - w / 2, picture.getBottom() - 46, w, 34);
        g.setColour(noticeOk ? juce::Colour(0xee1f6f43) : accent.withAlpha(0.93f));
        g.fillRoundedRectangle(box.toFloat(), 4.0f);
        g.setColour(juce::Colours::white);
        g.drawFittedText(notice, box.reduced(12, 0), juce::Justification::centred, 1, 0.8f);
    }
    // the time
    g.setFont(Fonts::get().regular(13.0f));
    g.setColour(has ? text : textFaint);
    g.drawText(has ? clockText(pos) + " / " + clockText(duration()) : juce::String("-:--.-- / -:--.--"), infoArea, juce::Justification::centredRight, false);
    // the selected item
    {
        g.setFont(Fonts::get().label(11.0f));
        g.setColour(textDim);
        juce::String t;
        if (selKind == 1) t = "SELECTED CUT";
        else if (selKind == 2) t = "SELECTED PICTURE";
        else if (has) t = "SELECTED: nothing - click a cut or a blue picture on the timeline to change it";
        g.drawFittedText(t, selLabelArea, juce::Justification::centredLeft, 2, 0.85f);
    }
    // what to do next, and the last message
    g.setFont(Fonts::get().semibold(12.5f));
    g.setColour(text);
    g.drawFittedText(guideText(), guideArea, juce::Justification::centredLeft, 1, 0.75f);
    g.setFont(Fonts::get().regular(11.5f));
    g.setColour(textFaint);
    g.drawFittedText(status, statusArea, juce::Justification::centredLeft, 1, 0.8f);
}
} // namespace ampsurd::ui
