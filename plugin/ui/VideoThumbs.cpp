#include "VideoThumbs.h"

namespace ampsurd::ui
{
VideoThumbs::VideoThumbs() : juce::Thread("AMPSURD video pictures")
{
    if (ampsurd::video::toolsSupported()) startThread(juce::Thread::Priority::low);
}

VideoThumbs::~VideoThumbs()
{
    cancelPendingUpdate();
    signalThreadShouldExit();
    notify();
    stopThread(4000);
}

juce::Image VideoThumbs::get(const juce::File& file, double t)
{
    if (!ampsurd::video::toolsSupported() || file == juce::File()) return {};
    const auto k = key(file, t);
    const juce::ScopedLock sl(lock);
    if (auto it = done.find(k); it != done.end()) return it->second;
    if (!asked[k])
    {
        asked[k] = true;
        wanted.emplace_back(file, t);
        // the newest wishes first (what is on the screen now); old ones that were not made yet are dropped
        while (wanted.size() > 200) { asked.erase(key(wanted.front().first, wanted.front().second)); wanted.pop_front(); }
        notify();
    }
    return {};
}

void VideoThumbs::run()
{
    while (!threadShouldExit())
    {
        std::pair<juce::File, double> job;
        {
            const juce::ScopedLock sl(lock);
            if (!wanted.empty()) { job = wanted.back(); wanted.pop_back(); }
        }
        if (job.first == juce::File()) { wait(500); continue; }
        auto& g = grabbers[job.first.getFullPathName()];
        if (g == nullptr)
        {
            if (grabbers.size() > 6) grabbers.clear(); // (only the take's few files are in use)
            auto& g2 = grabbers[job.first.getFullPathName()];
            g2 = std::make_unique<ampsurd::video::FrameGrabber>(job.first);
        }
        auto img = grabbers[job.first.getFullPathName()]->grab(job.second, kW, kH);
        {
            const juce::ScopedLock sl(lock);
            if (done.size() > 1500) { done.clear(); asked.clear(); }
            // an invalid picture (none there) is kept too, so it is not asked for again
            done[key(job.first, job.second)] = img;
        }
        triggerAsyncUpdate();
    }
}

// ---------------------------------------------------------------------------------------------
StillFrames::StillFrames() : juce::Thread("AMPSURD video still")
{
    if (ampsurd::video::toolsSupported()) startThread(juce::Thread::Priority::normal);
}

StillFrames::~StillFrames()
{
    cancelPendingUpdate();
    signalThreadShouldExit();
    notify();
    stopThread(4000);
}

void StillFrames::request(const juce::File& file, double t, int maxW, int maxH)
{
    if (!ampsurd::video::toolsSupported() || file == juce::File()) return;
    const juce::ScopedLock sl(lock);
    wantFile = file;
    wantT = t;
    wantW = maxW;
    wantH = maxH;
    pending = true;
    notify();
}

void StillFrames::run()
{
    while (!threadShouldExit())
    {
        juce::File f;
        double t = 0.0;
        int w = 0, h = 0;
        {
            const juce::ScopedLock sl(lock);
            if (pending) { f = wantFile; t = wantT; w = wantW; h = wantH; pending = false; }
        }
        if (f == juce::File()) { wait(500); continue; }
        auto& g = grabbers[f.getFullPathName()];
        if (g == nullptr)
        {
            if (grabbers.size() > 6) grabbers.clear();
            auto& g2 = grabbers[f.getFullPathName()];
            g2 = std::make_unique<ampsurd::video::FrameGrabber>(f);
        }
        auto img = grabbers[f.getFullPathName()]->grab(t, w, h);
        {
            const juce::ScopedLock sl(lock);
            doneImage = img;
            doneFile = f;
            doneT = t;
        }
        triggerAsyncUpdate();
    }
}

void StillFrames::handleAsyncUpdate()
{
    juce::Image img;
    juce::File f;
    double t = 0.0;
    {
        const juce::ScopedLock sl(lock);
        img = doneImage;
        f = doneFile;
        t = doneT;
    }
    if (onReady) onReady(img, f, t);
}
} // namespace ampsurd::ui
