#include "ClipEditor.h"

#include "../player/ArrangeRender.h"
#include "../player/VideoTools.h"
#include "Theme.h"

#include <algorithm>
#include <cmath>

namespace ampsurd::ui
{
using namespace colours;
namespace ar = ampsurd::arrange;

namespace
{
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
        const int w = juce::jmax(20, (int) std::floor(it.second * scale));
        it.first->setBounds(row.removeFromLeft(w).withSizeKeepingCentre(w, juce::jmin(row.getHeight(), 28)));
        row.removeFromLeft(gap);
    }
}

const juce::Colour pictureFill { 0xff2c5a86 }, soundFill { 0xff2b6b4c };

juce::String fadeText(double s) { return juce::String(s, 1) + " s"; }
} // namespace

// ---------------------------------------------------------------------------------------------
// saving the MP4 (a background thread)
class ClipEditor::SaveJob final : public juce::Thread
{
public:
    SaveJob(ClipEditor& e, ar::Arrangement a, juce::File f)
        : juce::Thread("AMPSURD clips save"), ed(&e), prog(e.saveProgress), arr(std::move(a)), file(std::move(f))
    {
        startThread();
    }
    ~SaveJob() override
    {
        cancel.store(true);
        stopThread(60000);
    }
    void run() override
    {
        auto io = ar::platformIO(file);
        const auto err = ar::render(arr, io, [this](float p) { prog.store(p); }, &cancel);
        if (err.isNotEmpty()) file.deleteFile();
        const auto safe = ed;
        const auto f = file;
        juce::MessageManager::callAsync([safe, err, f] { if (safe != nullptr) safe->saveFinished(err, f); });
    }
    std::atomic<bool> cancel { false };

private:
    juce::Component::SafePointer<ClipEditor> ed;
    std::atomic<float>& prog;
    ar::Arrangement arr;
    juce::File file;
};

// ---------------------------------------------------------------------------------------------
// the lanes: ruler, PICTURE, SOUND
class ClipEditor::Lanes final : public juce::Component
{
public:
    explicit Lanes(ClipEditor& e) : ed(e)
    {
        thumbs.onNew = [this] { repaint(); };
    }
    static constexpr int labelW = 70, rulerH = 18, picH = 60, soundH = 42, gap = 6;

    juce::Rectangle<int> laneRect(int lane) const
    {
        const int y = rulerH + 4 + (lane == ar::picture ? 0 : picH + gap);
        return { labelW, y, juce::jmax(10, getWidth() - labelW), lane == ar::picture ? picH : soundH };
    }
    double pps() const { return (double) juce::jmax(10, getWidth() - labelW) / viewLen; }
    float timeToX(double t) const { return (float) labelW + (float) ((t - viewStart) * pps()); }
    double xToTime(float x) const { return viewStart + (double) (x - (float) labelW) / pps(); }
    juce::Rectangle<float> clipRect(const ar::Clip& c) const
    {
        const auto lr = laneRect(c.lane);
        const float x0 = timeToX(c.at), x1 = timeToX(c.end());
        return { x0, (float) lr.getY(), juce::jmax(2.0f, x1 - x0), (float) lr.getHeight() };
    }

    void fit()
    {
        viewStart = 0.0;
        viewLen = juce::jmax(10.0, ed.arr.length() * 1.05 + 1.0);
        fitted = true;
        repaint();
    }
    void zoom(double factor)
    {
        const double centre = juce::jlimit(viewStart, viewStart + viewLen, ed.playhead);
        const double frac = (centre - viewStart) / viewLen;
        viewLen = juce::jlimit(2.0, juce::jmax(10.0, ed.arr.length() * 1.05 + 1.0) * 4.0, viewLen * factor);
        viewStart = juce::jmax(0.0, centre - frac * viewLen);
        fitted = false;
        repaint();
    }
    void follow()
    {
        if (fitted && ed.arr.length() * 1.05 + 1.0 > viewLen) { fit(); return; }
        if (ed.playhead < viewStart || ed.playhead > viewStart + viewLen * 0.97)
        {
            viewStart = juce::jmax(0.0, ed.playhead - viewLen * 0.1);
            repaint();
        }
    }

    void paint(juce::Graphics& g) override
    {
        const auto r = getLocalBounds();
        g.setColour(raised);
        g.fillRect(r);
        g.setColour(line);
        g.drawRect(r);
        // lane names
        g.setFont(Fonts::get().label(10.0f));
        for (int lane : { (int) ar::picture, (int) ar::sound })
        {
            const auto lr = laneRect(lane);
            g.setColour(background);
            g.fillRect(lr);
            g.setColour(textDim);
            g.drawText(lane == ar::picture ? "PICTURE" : "SOUND", juce::Rectangle<int>(6, lr.getY(), labelW - 10, lr.getHeight()),
                       juce::Justification::centredLeft, false);
        }
        // the ruler
        {
            g.setFont(Fonts::get().regular(10.0f));
            const double minStep = 70.0 / pps();
            double step = 1.0;
            for (double s : { 0.5, 1.0, 2.0, 5.0, 10.0, 15.0, 30.0, 60.0, 120.0, 300.0, 600.0, 1200.0 })
                if (s >= minStep) { step = s; break; }
                else step = s;
            for (double t = std::ceil(viewStart / step) * step; t <= viewStart + viewLen; t += step)
            {
                const float x = timeToX(t);
                if (x < (float) labelW) continue;
                g.setColour(grid);
                g.drawVerticalLine((int) x, (float) rulerH - 5.0f, (float) laneRect(ar::sound).getBottom());
                g.setColour(textFaint);
                g.drawText(ed.clockText(t), juce::Rectangle<float>(x + 3.0f, 2.0f, 70.0f, 14.0f), juce::Justification::centredLeft, false);
            }
        }
        g.saveState();
        g.reduceClipRegion(juce::Rectangle<int>(labelW, 0, getWidth() - labelW, getHeight()));
        const auto& a = ed.arr;
        if (a.empty())
        {
            g.setColour(textFaint);
            g.setFont(Fonts::get().regular(12.0f));
            g.drawText("ADD VIDEO puts a saved video here", laneRect(ar::picture), juce::Justification::centred, false);
        }
        for (int k = 0; k < (int) a.clips.size(); ++k)
        {
            const auto& c = a.clips[(size_t) k];
            const auto cr = clipRect(c);
            if (cr.getRight() < (float) labelW || cr.getX() > (float) getWidth()) continue;
            g.setColour(c.lane == ar::picture ? pictureFill : soundFill);
            g.fillRoundedRectangle(cr.reduced(0.5f, 1.0f), 3.0f);
            const auto& src = a.sources[(size_t) c.source];
            // small pictures along a picture clip
            if (c.lane == ar::picture && ampsurd::video::toolsSupported())
            {
                const float th = cr.getHeight() - 18.0f, tw = th * 16.0f / 9.0f;
                g.saveState();
                g.reduceClipRegion(cr.reduced(1.0f, 2.0f).toNearestInt());
                int drawn = 0;
                for (float x = juce::jmax(cr.getX(), (float) labelW - tw); x < juce::jmin(cr.getRight(), (float) getWidth()) && drawn < 60; x += tw, ++drawn)
                {
                    const double t = c.sourceTime(xToTime(x + tw * 0.5f));
                    const auto img = thumbs.get(src.file, juce::jmax(0.0, std::round(t * 2.0) / 2.0));
                    if (img.isValid())
                        g.drawImageWithin(img, (int) x + 1, (int) cr.getY() + 16, (int) tw - 2, (int) th, juce::RectanglePlacement::fillDestination);
                }
                g.restoreState();
            }
            // fades: dark wedges
            g.setColour(juce::Colours::black.withAlpha(0.45f));
            if (c.fadeIn > 0.0)
            {
                juce::Path p;
                p.addTriangle(cr.getX(), cr.getY(), cr.getX(), cr.getBottom(), cr.getX() + (float) (c.fadeIn * pps()), cr.getY());
                g.fillPath(p);
            }
            if (c.fadeOut > 0.0)
            {
                juce::Path p;
                p.addTriangle(cr.getRight(), cr.getY(), cr.getRight(), cr.getBottom(), cr.getRight() - (float) (c.fadeOut * pps()), cr.getY());
                g.fillPath(p);
            }
            // name (and a link mark)
            g.setColour(text);
            g.setFont(Fonts::get().regular(11.0f));
            const juce::String name = (ar::isLinked(a, k) ? juce::String::fromUTF8("\xe2\x9b\x93 ") : juce::String()) + src.file.getFileNameWithoutExtension();
            g.drawText(name, cr.reduced(5.0f, 1.0f).withHeight(15.0f), juce::Justification::centredLeft, true);
            const bool sel = k == ed.selected || (ed.selected >= 0 && ed.selected < (int) a.clips.size() && c.link >= 0
                                                  && c.link == a.clips[(size_t) ed.selected].link);
            if (sel)
            {
                g.setColour(k == ed.selected ? text : textDim);
                g.drawRoundedRectangle(cr.reduced(1.0f, 1.5f), 3.0f, k == ed.selected ? 2.5f : 1.2f);
            }
        }
        // the playhead
        {
            const float x = timeToX(ed.playhead);
            g.setColour(accent);
            g.fillRect(juce::Rectangle<float>(x - 1.0f, 0.0f, 2.0f, (float) laneRect(ar::sound).getBottom() + 2.0f));
            juce::Path tri;
            tri.addTriangle(x - 6.0f, 0.0f, x + 6.0f, 0.0f, x, 8.0f);
            g.fillPath(tri);
        }
        g.restoreState();
    }

    int clipAt(juce::Point<float> p) const
    {
        const auto& a = ed.arr;
        for (int k = (int) a.clips.size() - 1; k >= 0; --k)
            if (clipRect(a.clips[(size_t) k]).contains(p)) return k;
        return -1;
    }
    int edgeAt(juce::Point<float> p, int k) const // -1 start, 1 end, 0 body
    {
        const auto cr = clipRect(ed.arr.clips[(size_t) k]);
        if (cr.getWidth() < 20.0f) return 0;
        if (p.x - cr.getX() < 7.0f) return -1;
        if (cr.getRight() - p.x < 7.0f) return 1;
        return 0;
    }

    void mouseMove(const juce::MouseEvent& e) override
    {
        const int k = clipAt(e.position);
        setMouseCursor(k < 0 ? juce::MouseCursor::NormalCursor
                       : edgeAt(e.position, k) != 0 ? juce::MouseCursor::LeftRightResizeCursor
                                                    : juce::MouseCursor::DraggingHandCursor);
    }
    void mouseDown(const juce::MouseEvent& e) override
    {
        ed.grabKeyboardFocus();
        hit = e.y > rulerH ? clipAt(e.position) : -1;
        if (hit < 0)
        {
            mode = scrub;
            if (e.y > rulerH) ed.select(-1);
            ed.setPlayhead(juce::jmax(0.0, xToTime(e.position.x)));
            return;
        }
        if (ed.playing) ed.stopPlaying();
        ed.select(hit);
        const int edge = edgeAt(e.position, hit);
        mode = edge < 0 ? trimIn : edge > 0 ? trimOut : moving;
        start = ed.arr;
        startX = e.position.x;
        alone = e.mods.isAltDown();
    }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (mode == scrub) { ed.setPlayhead(juce::jmax(0.0, xToTime(e.position.x))); return; }
        if (hit < 0 || hit >= (int) start.clips.size()) return;
        const double delta = (double) (e.position.x - startX) / pps(), tol = 8.0 / pps();
        if (!ed.dragging && std::abs(e.position.x - startX) < 3.0f) return;
        auto a = start;
        const auto& c = start.clips[(size_t) hit];
        if (mode == moving) ar::move(a, hit, ar::snapMove(start, hit, delta, tol, ed.playhead, !alone), !alone);
        else if (mode == trimIn) ar::trimStart(a, hit, ar::snap(start, c.at + delta, tol, hit, ed.playhead), !alone);
        else ar::trimEnd(a, hit, ar::snap(start, c.end() + delta, tol, hit, ed.playhead), !alone);
        ed.dragging = true;
        ed.arr = a;
        ed.requestStill();
        repaint();
    }
    void mouseUp(const juce::MouseEvent&) override
    {
        if (!ed.dragging) { mode = none; return; }
        ed.dragging = false;
        auto a = ed.arr;
        int idx = hit;
        if (mode == moving) idx = ar::bringToTop(a, hit, !alone);
        const juce::String what = mode == moving ? "Moved" : "Shortened / lengthened";
        mode = none;
        if (a != start)
        {
            ed.commit(a, what + (alone ? " (on its own)" : juce::String()));
            ed.select(idx);
        }
        else ed.arr = start;
        repaint();
    }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        if (e.mods.isCommandDown() || e.mods.isCtrlDown()) { zoom(w.deltaY > 0 ? 0.8 : 1.25); return; }
        const float d = std::abs(w.deltaX) > std::abs(w.deltaY) ? w.deltaX : w.deltaY;
        viewStart = juce::jmax(0.0, viewStart - (double) d * viewLen * 0.25);
        fitted = false;
        repaint();
    }

    ClipEditor& ed;
    VideoThumbs thumbs;
    double viewStart = 0.0, viewLen = 30.0;
    bool fitted = true;

private:
    enum Mode { none, scrub, moving, trimIn, trimOut };
    Mode mode = none;
    int hit = -1;
    ar::Arrangement start;
    float startX = 0.0f;
    bool alone = false;
};

// ---------------------------------------------------------------------------------------------
ClipEditor::ClipEditor(PlayerRecorder& p) : player(p)
{
    setWantsKeyboardFocus(true);
    arr = player.getClipsTimeline();
    lanes = std::make_unique<Lanes>(*this);
    addAndMakeVisible(*lanes);
    view = std::make_unique<VideoView>();
    view->clock = [this] { return player.getFileSoundSeconds(); };
    addChildComponent(*view);
    stills.onReady = [this](const juce::Image& img, const juce::File& f, double) {
        still = img;
        juce::ignoreUnused(f);
        repaint(picture);
    };

    for (auto* b : { &startBtn, &back5, &playBtn, &fwd5, &endBtn, &addBtn, &splitBtn, &deleteBtn, &linkBtn, &zoomOutBtn, &zoomInBtn, &fitBtn,
                     &fadeInLess, &fadeInMore, &fadeOutLess, &fadeOutMore, &undoBtn, &redoBtn, &saveBtn, &showBtn })
    {
        b->setWantsKeyboardFocus(false);
        addAndMakeVisible(*b);
    }
    for (auto* l : { &fadeInLabel, &fadeOutLabel })
    {
        l->setJustificationType(juce::Justification::centred);
        l->setFont(Fonts::get().regular(12.0f));
        l->setColour(juce::Label::textColourId, textDim);
        addAndMakeVisible(*l);
    }
    startBtn.onClick = [this] { setPlayhead(0.0); };
    back5.onClick = [this] { setPlayhead(juce::jmax(0.0, playhead - 5.0)); };
    fwd5.onClick = [this] { setPlayhead(juce::jmin(arr.length(), playhead + 5.0)); };
    endBtn.onClick = [this] { setPlayhead(arr.length()); };
    playBtn.onClick = [this] { if (playing) stopPlaying(); else play(); };
    addBtn.onClick = [this] { showAddMenu(); };
    splitBtn.onClick = [this] { splitAtPlayhead(); };
    deleteBtn.onClick = [this] { deleteSelected(); };
    linkBtn.onClick = [this] { toggleLink(); };
    zoomOutBtn.onClick = [this] { lanes->zoom(1.5); };
    zoomInBtn.onClick = [this] { lanes->zoom(1.0 / 1.5); };
    fitBtn.onClick = [this] { lanes->fit(); };
    fadeInLess.onClick = [this] { fade(true, -1); };
    fadeInMore.onClick = [this] { fade(true, 1); };
    fadeOutLess.onClick = [this] { fade(false, -1); };
    fadeOutMore.onClick = [this] { fade(false, 1); };
    undoBtn.onClick = [this] { stopPlaying(); if (onUndo) onUndo(); };
    redoBtn.onClick = [this] { stopPlaying(); if (onRedo) onRedo(); };
    saveBtn.onClick = [this] { save(); };
    showBtn.onClick = [this] { if (lastSaved.existsAsFile()) lastSaved.revealToUser(); };

    addBtn.setTooltip("Puts a saved video (or another video file) at the end of the timeline: its picture and its sound, linked");
    splitBtn.setTooltip("S: cuts the selected clip (with its linked partner) in two at the playhead - nothing selected: every clip there");
    deleteBtn.setTooltip("Delete: the selected clip (with its linked partner) goes. The gap stays black and silent - drag the clips after it to close it");
    linkBtn.setTooltip("UNLINK: the picture and the sound move on their own. LINK: the selected clip moves with the clip in the other lane again");
    fadeInLess.setTooltip("FADE IN: 0.5 s shorter");
    fadeInMore.setTooltip("FADE IN: 0.5 s longer - the picture comes from black (or blends over the clip below), the sound from silence");
    fadeOutLess.setTooltip("FADE OUT: 0.5 s shorter");
    fadeOutMore.setTooltip("FADE OUT: 0.5 s longer - the picture goes to black, the sound to silence");
    saveBtn.setTooltip("Saves the timeline as a new MP4 in Documents / AMPSURD / Recordings (the videos it uses stay as they are)");
    showBtn.setTooltip("Shows the saved MP4 in Explorer / Finder");
    playBtn.setTooltip("Space: plays the timeline from the playhead");
    setStatus("ADD VIDEO puts a video on the timeline. S splits at the playhead, drag clips to move them.");
    updateButtons();
    startTimerHz(30);
}

ClipEditor::~ClipEditor()
{
    stopTimer();
    saveJob.reset();
    if (playing) player.stopFileSound();
}

void ClipEditor::visibilityChanged()
{
    if (!isVisible()) stopPlaying();
    else
    {
        arr = player.getClipsTimeline();
        lanes->fit();
        requestStill();
    }
}

juce::String ClipEditor::clockText(double t) const
{
    t = juce::jmax(0.0, t);
    const int m = (int) (t / 60.0);
    const double s = t - m * 60.0;
    return juce::String(m) + ":" + juce::String(s, 1).paddedLeft('0', 4);
}

void ClipEditor::setStatus(const juce::String& s)
{
    status = s;
    repaint(statusArea);
}

void ClipEditor::commit(const ar::Arrangement& a, const juce::String& what)
{
    arr = a;
    player.setClipsTimeline(a, true);
    if (selected >= (int) arr.clips.size()) selected = -1;
    if (what.isNotEmpty()) setStatus(what + ". UNDO (Ctrl+Z) takes it back.");
    if (lanes->fitted) lanes->fit();
    requestStill();
    updateButtons();
    repaint();
}

void ClipEditor::select(int clip)
{
    selected = clip >= 0 && clip < (int) arr.clips.size() ? clip : -1;
    updateButtons();
    lanes->repaint();
}

void ClipEditor::setPlayhead(double t)
{
    playhead = juce::jlimit(0.0, juce::jmax(0.0, arr.length()), t);
    if (playing)
    {
        player.seekFileSound(playhead);
        view->setPlaying(true);
    }
    else requestStill();
    lanes->follow();
    lanes->repaint();
    repaint(timeArea);
}

juce::String ClipEditor::addVideoFile(const juce::File& f)
{
    if (!f.existsAsFile()) return "This video is not there.";
    if (!ampsurd::video::toolsSupported()) return "Videos cannot be read on this system.";
    const auto info = ampsurd::video::probe(f);
    if (!info.ok) return "This video cannot be read: " + info.error;
    stopPlaying();
    ar::Source s;
    s.file = f;
    s.duration = info.duration;
    s.hasPicture = info.width > 0 && info.height > 0;
    s.hasSound = info.hasSound;
    if (!s.hasPicture && !s.hasSound) return "This file has no picture and no sound.";
    auto a = arr;
    const int first = ar::addVideo(a, s, a.length());
    commit(a, "Added " + f.getFileName());
    lanes->fit();
    select(first);
    if (onLog) onLog("CLIPS: added " + f.getFileName() + " (" + clockText(s.duration) + (s.hasSound ? "" : ", no sound") + ")");
    return {};
}

void ClipEditor::splitAtPlayhead()
{
    stopPlaying();
    auto a = arr;
    const int n = ar::split(a, playhead, selected);
    if (n == 0) { setStatus(selected >= 0 ? "The playhead is not inside the selected clip (or too near its edge)." : "No clip under the playhead."); return; }
    // the right part is selected (the one after the playhead): S again splits it further
    int pick = -1;
    if (selected >= 0)
        for (int k = 0; k < (int) a.clips.size(); ++k)
            if (a.clips[(size_t) k].lane == arr.clips[(size_t) selected].lane && std::abs(a.clips[(size_t) k].at - playhead) < 1.0e-9) pick = k;
    commit(a, "Split at " + clockText(playhead));
    select(pick);
}

void ClipEditor::deleteSelected()
{
    if (selected < 0) { setStatus("Select a clip first (click it)."); return; }
    stopPlaying();
    auto a = arr;
    ar::remove(a, selected, true);
    selected = -1;
    commit(a, "Removed");
}

void ClipEditor::toggleLink()
{
    if (selected < 0) return;
    auto a = arr;
    if (ar::isLinked(a, selected))
    {
        ar::unlink(a, selected);
        commit(a, "Unlinked: the picture and the sound move on their own");
    }
    else if (ar::linkWithOther(a, selected)) commit(a, "Linked with the clip in the other lane");
    else setStatus("No clip in the other lane overlaps this one.");
}

void ClipEditor::fade(bool in, int steps)
{
    if (selected < 0) { setStatus("Select a clip first (click it)."); return; }
    auto a = arr;
    const auto& c = a.clips[(size_t) selected];
    ar::setFade(a, selected, in, (in ? c.fadeIn : c.fadeOut) + steps * ar::kFadeStep, true);
    if (a == arr) return;
    commit(a, juce::String(in ? "FADE IN " : "FADE OUT ") + fadeText(in ? a.clips[(size_t) selected].fadeIn : a.clips[(size_t) selected].fadeOut));
}

void ClipEditor::play()
{
    if (arr.empty()) { setStatus("ADD VIDEO first."); return; }
    if (mayPlay && !mayPlay()) { setStatus("Not while recording or saving."); return; }
    if (!ampsurd::video::toolsSupported()) { setStatus("Video playback is not available on this system."); return; }
    if (playhead >= arr.length() - 0.05) playhead = 0.0;
    player.stop();
    auto reader = std::make_unique<ar::SoundReader>(arr, [](const juce::File& f) {
        juce::String err;
        return ampsurd::video::openSoundReader(f, err);
    });
    const auto err = player.playFileSound(std::move(reader), playhead);
    if (err.isNotEmpty()) { setStatus("Cannot play: " + err); return; }
    std::vector<VideoView::Segment> segs;
    for (const auto& pc : ar::pictureTimeline(arr))
    {
        VideoView::Segment s { pc.from, pc.to, {}, 0.0 };
        if (pc.clip >= 0)
        {
            const auto& c = arr.clips[(size_t) pc.clip];
            s.file = arr.sources[(size_t) c.source].file;
            s.start = c.at - c.in;
            s.clipFrom = c.at;
            s.clipTo = c.end();
            s.fadeIn = c.fadeIn;
            s.fadeOut = c.fadeOut;
        }
        segs.push_back(s);
    }
    view->setSegments(std::move(segs));
    view->setBounds(picture);
    view->setVisible(true);
    playing = true;
    view->setPlaying(true);
    updateButtons();
}

void ClipEditor::stopPlaying()
{
    if (!playing) return;
    playing = false;
    playhead = juce::jlimit(0.0, arr.length(), player.getFileSoundSeconds());
    player.stopFileSound();
    view->setPlaying(false);
    view->setVisible(false);
    requestStill();
    updateButtons();
    repaint();
}

void ClipEditor::requestStill()
{
    const int top = ar::topPictureAt(arr, playhead);
    if (top < 0) { still = {}; stillKey = {}; repaint(picture); return; }
    const auto& c = arr.clips[(size_t) top];
    const auto& f = arr.sources[(size_t) c.source].file;
    const double t = c.sourceTime(playhead);
    const juce::String key = f.getFullPathName() + "|" + juce::String(t, 2);
    if (key == stillKey) { repaint(picture); return; }
    stillKey = key;
    stills.request(f, t, juce::jmax(64, picture.getWidth()), juce::jmax(36, picture.getHeight()));
}

void ClipEditor::timerCallback()
{
    if (!dragging && !(player.getClipsTimeline() == arr))
    {
        // UNDO / REDO / a project opened
        if (playing) stopPlaying();
        arr = player.getClipsTimeline();
        if (selected >= (int) arr.clips.size()) selected = -1;
        playhead = juce::jlimit(0.0, arr.length(), playhead);
        lanes->fit();
        requestStill();
        updateButtons();
        repaint();
    }
    if (playing)
    {
        playhead = player.getFileSoundSeconds();
        if (!player.isFileSoundPlaying() || playhead >= arr.length() - 0.01) stopPlaying();
        lanes->follow();
        lanes->repaint();
        repaint(timeArea);
    }
    if (saveJob != nullptr) repaint(statusArea);
    static int tick = 0;
    if (++tick % 10 == 0) updateButtons();
}

void ClipEditor::updateButtons()
{
    const bool has = !arr.empty(), sel = selected >= 0 && selected < (int) arr.clips.size();
    const bool saving = saveJob != nullptr;
    playBtn.setButtonText(playing ? "STOP" : "PLAY");
    playBtn.setToggleState(playing, juce::dontSendNotification);
    for (auto* b : { &startBtn, &back5, &playBtn, &fwd5, &endBtn, &splitBtn, &fitBtn, &zoomInBtn, &zoomOutBtn }) b->setEnabled(has);
    for (auto* b : { &deleteBtn, &linkBtn, &fadeInLess, &fadeInMore, &fadeOutLess, &fadeOutMore }) b->setEnabled(sel && !saving);
    addBtn.setEnabled(!saving);
    linkBtn.setButtonText(sel && ar::isLinked(arr, selected) ? "UNLINK" : "LINK");
    fadeInLabel.setText("FADE IN " + (sel ? fadeText(arr.clips[(size_t) selected].fadeIn) : juce::String("-")), juce::dontSendNotification);
    fadeOutLabel.setText("FADE OUT " + (sel ? fadeText(arr.clips[(size_t) selected].fadeOut) : juce::String("-")), juce::dontSendNotification);
    undoBtn.setEnabled(canUndo && canUndo() && !saving);
    redoBtn.setEnabled(canRedo && canRedo() && !saving);
    saveBtn.setButtonText(saving ? "STOP SAVING" : "SAVE MP4");
    saveBtn.setEnabled(has || saving);
    showBtn.setVisible(lastSaved.existsAsFile());
}

void ClipEditor::showAddMenu()
{
    auto files = player.getRecordingsFolder().findChildFiles(juce::File::findFiles, false, "*.mp4");
    std::sort(files.begin(), files.end(), [](const juce::File& a, const juce::File& b) { return a.getLastModificationTime() > b.getLastModificationTime(); });
    juce::PopupMenu m;
    m.addSectionHeader("SAVED VIDEOS (Documents / AMPSURD / Recordings), newest first");
    for (int i = 0; i < files.size() && i < 40; ++i) m.addItem(i + 1, files[i].getFileNameWithoutExtension());
    if (files.isEmpty()) m.addItem(-1, "(none yet)", false);
    m.addSeparator();
    m.addItem(1000, "Another video file...");
    juce::Component::SafePointer<ClipEditor> safe(this);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&addBtn), [safe, files](int r) {
        if (safe == nullptr || r == 0) return;
        if (r == 1000)
        {
            safe->chooser = std::make_unique<juce::FileChooser>("A video for the timeline", safe->player.getRecordingsFolder(), "*.mp4;*.mov;*.m4v;*.wmv;*.avi");
            safe->chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safe](const juce::FileChooser& fc) {
                if (safe == nullptr || fc.getResult() == juce::File()) return;
                const auto err = safe->addVideoFile(fc.getResult());
                if (err.isNotEmpty()) safe->setStatus(err);
            });
            return;
        }
        if (r >= 1 && r <= files.size())
        {
            const auto err = safe->addVideoFile(files[r - 1]);
            if (err.isNotEmpty()) safe->setStatus(err);
        }
    });
}

void ClipEditor::save()
{
    if (saveJob != nullptr)
    {
        saveJob->cancel.store(true);
        setStatus("Stopping...");
        return;
    }
    if (arr.empty()) return;
    stopPlaying();
    const auto f = player.getRecordingsFolder().getNonexistentChildFile("AMPSURD video " + juce::Time::getCurrentTime().formatted("%Y-%m-%d %H-%M-%S")
                                                                            + " edited", ".mp4");
    f.getParentDirectory().createDirectory();
    saveProgress.store(0.0f);
    saveJob = std::make_unique<SaveJob>(*this, arr, f);
    if (onLog) onLog("CLIPS: saving " + f.getFileName() + " (" + clockText(arr.length()) + ", " + juce::String((int) arr.clips.size()) + " clips)");
    setStatus("Saving " + f.getFileName() + "...");
    updateButtons();
}

void ClipEditor::saveFinished(const juce::String& error, const juce::File& file)
{
    saveJob.reset();
    if (error.isEmpty())
    {
        lastSaved = file;
        setStatus("Saved " + file.getFileName() + " (" + juce::String(file.getSize() / (1024 * 1024)) + " MB). SHOW opens its folder.");
        if (onLog) onLog("CLIPS: saved " + file.getFileName() + " (" + juce::String(file.getSize() / (1024 * 1024)) + " MB)");
    }
    else
    {
        setStatus(error == "Stopped." ? juce::String("Saving stopped.") : "Saving failed: " + error);
        if (onLog) onLog("CLIPS: saving " + file.getFileName() + " - " + error);
    }
    updateButtons();
}

bool ClipEditor::keyPressed(const juce::KeyPress& k)
{
    const auto mods = k.getModifiers();
    const int code = k.getKeyCode();
    if (mods.isCommandDown() && (code == 'z' || code == 'Z'))
    {
        stopPlaying();
        if (mods.isShiftDown()) { if (onRedo) onRedo(); }
        else if (onUndo) onUndo();
        return true;
    }
    if (mods.isCommandDown() && (code == 'y' || code == 'Y')) { stopPlaying(); if (onRedo) onRedo(); return true; }
    if (mods.isCommandDown() || mods.isCtrlDown()) return false;
    if (code == 's' || code == 'S') { splitAtPlayhead(); return true; }
    if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey) { deleteSelected(); return true; }
    if (code == juce::KeyPress::spaceKey) { if (playing) stopPlaying(); else play(); return true; }
    if (code == juce::KeyPress::leftKey) { setPlayhead(playhead - (mods.isShiftDown() ? 1.0 : 1.0 / ar::kFps)); return true; }
    if (code == juce::KeyPress::rightKey) { setPlayhead(playhead + (mods.isShiftDown() ? 1.0 : 1.0 / ar::kFps)); return true; }
    if (code == juce::KeyPress::homeKey) { setPlayhead(0.0); return true; }
    if (code == juce::KeyPress::endKey) { setPlayhead(arr.length()); return true; }
    if (code == juce::KeyPress::escapeKey) { select(-1); return true; }
    return false;
}

void ClipEditor::resized()
{
    auto r = getLocalBounds();
    statusArea = r.removeFromBottom(22);
    r.removeFromBottom(4);
    const int lanesH = Lanes::rulerH + 4 + Lanes::picH + Lanes::gap + Lanes::soundH + 8;
    lanes->setBounds(r.removeFromBottom(lanesH));
    r.removeFromBottom(6);
    auto row3 = r.removeFromBottom(30);
    r.removeFromBottom(4);
    auto row2 = r.removeFromBottom(30);
    r.removeFromBottom(4);
    auto row1 = r.removeFromBottom(30);
    r.removeFromBottom(6);
    picture = r;
    timeArea = row1.removeFromRight(170);
    layoutRow(row1, { { &startBtn, 44 }, { &back5, 56 }, { &playBtn, 90 }, { &fwd5, 56 }, { &endBtn, 44 } });
    layoutRow(row2, { { &addBtn, 100 }, { &splitBtn, 90 }, { &deleteBtn, 74 }, { &linkBtn, 74 }, { &zoomOutBtn, 70 }, { &zoomInBtn, 70 }, { &fitBtn, 50 } });
    layoutRow(row3, { { &fadeInLess, 28 }, { &fadeInLabel, 106 }, { &fadeInMore, 28 }, { &fadeOutLess, 28 }, { &fadeOutLabel, 118 }, { &fadeOutMore, 28 },
                      { &undoBtn, 64 }, { &redoBtn, 64 }, { &saveBtn, 110 }, { &showBtn, 60 } });
    if (view != nullptr) view->setBounds(picture);
    requestStill();
}

void ClipEditor::paint(juce::Graphics& g)
{
    g.setColour(juce::Colours::black);
    g.fillRect(picture);
    if (!playing && still.isValid())
    {
        ar::drawPicture(g, still, 0, picture.toFloat()); // (StillFrames give it upright)
        const int top = ar::topPictureAt(arr, playhead);
        if (top >= 0)
        {
            const float lvl = (float) ar::level(arr.clips[(size_t) top], playhead);
            if (lvl < 0.999f) { g.setColour(juce::Colours::black.withAlpha(1.0f - lvl)); g.fillRect(picture); }
        }
    }
    else if (!playing && arr.empty())
    {
        g.setColour(textFaint);
        g.setFont(Fonts::get().regular(13.0f));
        g.drawFittedText("CLIPS: put videos on a timeline, split them (S), move them, fade them in and out, save a new MP4.\n"
                         "ADD VIDEO to start - your saved videos are listed there.",
                         picture.reduced(20), juce::Justification::centred, 3);
    }
    // the time
    g.setColour(text);
    g.setFont(Fonts::get().medium(13.0f));
    g.drawText(clockText(playhead) + " / " + clockText(arr.length()), timeArea, juce::Justification::centredRight, false);
    // the status line (or the saving progress)
    g.setFont(Fonts::get().regular(12.0f));
    if (saveJob != nullptr)
    {
        const float p = juce::jlimit(0.0f, 1.0f, saveProgress.load());
        auto bar = statusArea.reduced(0, 4).toFloat();
        g.setColour(line);
        g.fillRoundedRectangle(bar, 3.0f);
        g.setColour(lineStrong);
        g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * p), 3.0f);
        g.setColour(text);
        g.drawText(status + " " + juce::String(juce::roundToInt(p * 100.0f)) + " %", statusArea, juce::Justification::centred, false);
    }
    else
    {
        g.setColour(textDim);
        g.drawFittedText(status, statusArea, juce::Justification::centredLeft, 1, 0.8f);
    }
}
} // namespace ampsurd::ui
