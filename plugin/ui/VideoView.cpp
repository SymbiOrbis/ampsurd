#include "VideoView.h"

#include <cmath>

namespace ampsurd::ui
{
VideoView::VideoView() : juce::Thread("AMPSURD video player")
{
    setOpaque(true);
    setInterceptsMouseClicks(false, false);
    if (ampsurd::video::toolsSupported()) startThread(juce::Thread::Priority::high);
    startTimerHz(60);
}

VideoView::~VideoView()
{
    stopTimer();
    stopThread(4000);
}

const VideoView::Segment* VideoView::segmentAt(const std::vector<Segment>& list, double v)
{
    for (const auto& s : list)
        if (v >= s.from && v < s.to) return &s;
    return nullptr;
}

void VideoView::setSegments(std::vector<Segment> segments)
{
    const juce::ScopedLock sl(lock);
    segs = std::move(segments);
    ++segsVersion;
}

void VideoView::setPlaying(bool on)
{
    if (on && clock)
    {
        target.store(clock());
        targetStampMs.store(juce::Time::getMillisecondCounterHiRes());
    }
    playing.store(on);
    notify();
}

double VideoView::targetNow() const
{
    const double t = target.load();
    if (!playing.load()) return t;
    // between two readings of the clock the time runs on (at most a quarter of a second)
    const double ran = (juce::Time::getMillisecondCounterHiRes() - targetStampMs.load()) / 1000.0;
    return t + juce::jlimit(0.0, 0.25, ran);
}

void VideoView::timerCallback()
{
    if (clock && playing.load())
    {
        const double t = clock();
        if (!juce::exactlyEqual(t, target.load()))
        {
            target.store(t);
            targetStampMs.store(juce::Time::getMillisecondCounterHiRes());
        }
    }
    if (fresh.exchange(false)) repaint();
}

void VideoView::run()
{
    std::vector<Segment> list;
    int version = -1;
    juce::File current;          // the file being read
    double last = -1.0e9;        // its time of the last picture read
    juce::Image pending;         // read, not shown yet (its time has not come)
    double pendingT = 0.0;
    bool havePending = false, black = false;
    bool catchingUp = false;     // a seek landed far before the playhead: read on to it, no new seek
    auto show = [this](const juce::Image& img, int rotation) {
        {
            const juce::ScopedLock sl(lock);
            shown = img;
            shownRotation = rotation;
        }
        fresh.store(true);
    };
    while (!threadShouldExit())
    {
        {
            const juce::ScopedLock sl(lock);
            if (segsVersion != version)
            {
                list = segs;
                version = segsVersion;
                current = juce::File();
                havePending = false;
                catchingUp = false;
            }
        }
        if (!playing.load()) { wait(30); continue; }
        const double v = targetNow();
        const auto* sg = segmentAt(list, v);
        if (sg == nullptr || sg->file == juce::File())
        {
            // black here (a picture-only cut, or nothing to show)
            if (!black) { show({}, 0); black = true; }
            current = juce::File();
            havePending = false;
            wait(10);
            continue;
        }
        const auto key = sg->file.getFullPathName();
        auto& rd = readers[key];
        if (rd == nullptr)
        {
            // a few files stay open (a camera switch back and forth); the oldest others are closed
            if (readers.size() > 4)
                for (auto it = readers.begin(); it != readers.end(); ++it)
                    if (it->first != key && (current == juce::File() || it->first != current.getFullPathName())) { readers.erase(it); break; }
            rd = std::make_unique<ampsurd::video::FrameReader>(sg->file);
        }
        auto& reader = *readers[key];
        if (!reader.isOk())
        {
            if (!black) { show({}, 0); black = true; }
            wait(20);
            continue;
        }
        const double local = (v - sg->start) / (sg->rate > 0.0 ? sg->rate : 1.0); // (the file's own time)
        // another file, a jump back, or too far behind: read from there (not while still catching up after a seek)
        bool seeked = false;
        if (sg->file != current || local < last - 0.15
            || (!catchingUp && ((!havePending && local > last + 1.0) || (havePending && local > pendingT + 1.0))))
        {
            reader.seek(juce::jmax(0.0, local));
            current = sg->file;
            last = local;
            havePending = false;
            seeked = true;
        }
        if (!havePending)
        {
            double t = 0.0;
            // after a seek the reader starts at the keyframe before the playhead (up to 2 s earlier, or the file's start
            // for videos before 0.9.41): those pictures are skipped, not shown one after another (owner 2026-12-24:
            // "the image first accelerates and then gets frozen" - a new seek fired again and again while catching up)
            auto img = seeked || catchingUp ? reader.nextFrom(juce::jmax(0.0, local), t) : reader.next(t);
            catchingUp = img.isValid() && t < local - 0.05;
            if (!img.isValid()) { wait(10); continue; } // its end: the last picture stays
            pending = img;
            pendingT = t;
            last = t;
            havePending = true;
        }
        if (pendingT <= local + 0.008)
        {
            show(pending, reader.getRotation());
            black = false;
            havePending = false;
            pending = {};
            continue;
        }
        wait(juce::jlimit(1, 15, (int) ((pendingT - local) * 1000.0)));
    }
    readers.clear(); // (closed on the thread that read them)
}

void VideoView::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colours::black);
    juce::Image img;
    int rot = 0;
    {
        const juce::ScopedLock sl(lock);
        img = shown;
        rot = ((shownRotation % 360) + 360) % 360;
    }
    if (!img.isValid()) return;
    const float w = (float) img.getWidth(), h = (float) img.getHeight();
    const bool turn = rot == 90 || rot == 270;
    const float uw = turn ? h : w, uh = turn ? w : h;
    const auto area = getLocalBounds().toFloat();
    const float scale = juce::jmin(area.getWidth() / uw, area.getHeight() / uh);
    const float ox = area.getX() + (area.getWidth() - uw * scale) * 0.5f, oy = area.getY() + (area.getHeight() - uh * scale) * 0.5f;
    auto tr = juce::AffineTransform();
    if (rot == 90) tr = juce::AffineTransform::rotation(juce::MathConstants<float>::halfPi).translated(h, 0.0f);
    else if (rot == 180) tr = juce::AffineTransform::rotation(juce::MathConstants<float>::pi).translated(w, h);
    else if (rot == 270) tr = juce::AffineTransform::rotation(-juce::MathConstants<float>::halfPi).translated(0.0f, w);
    g.setImageResamplingQuality(juce::Graphics::mediumResamplingQuality);
    g.drawImageTransformed(img, tr.scaled(scale).translated(ox, oy), false);
    // a fade (CLIPS): darker towards black
    float level = 1.0f;
    {
        const juce::ScopedLock sl(lock);
        if (const auto* sg = segmentAt(segs, targetNow())) level = sg->levelAt(targetNow());
    }
    if (level < 0.999f)
    {
        g.setColour(juce::Colours::black.withAlpha(1.0f - level));
        g.fillAll();
    }
}
} // namespace ampsurd::ui
