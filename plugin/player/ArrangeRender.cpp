#include "ArrangeRender.h"

#include <cmath>

#include "VideoTools.h"

namespace ampsurd::arrange
{
// the platform's MP4 writer (ArrangeWriter_win.cpp / _mac.mm / _none.cpp)
std::unique_ptr<VideoOut> openMp4Writer(const juce::File& out, int w, int h);

namespace
{
struct FramePictures final : Pictures
{
    explicit FramePictures(const juce::File& f) : r(f) {}
    bool seek(double t) override { return r.seek(t); }
    juce::Image next(double& t) override { return r.next(t); }
    int rotation() const override { return r.getRotation(); }
    ampsurd::video::FrameReader r;
};
} // namespace

RenderIO platformIO(const juce::File& out)
{
    RenderIO io;
    io.openPictures = [](const juce::File& f) -> std::unique_ptr<Pictures> {
        auto p = std::make_unique<FramePictures>(f);
        if (!p->r.isOk()) return nullptr;
        return p;
    };
    io.openSound = [](const juce::File& f) {
        juce::String err;
        return ampsurd::video::openSoundReader(f, err);
    };
    io.openOut = [out](int w, int h) { return openMp4Writer(out, w, h); };
    io.pictureSize = [](const juce::File& f) {
        const auto i = ampsurd::video::probe(f);
        if (!i.ok) return juce::Point<int>();
        const bool turn = i.rotation == 90 || i.rotation == 270;
        return turn ? juce::Point<int>(i.height, i.width) : juce::Point<int>(i.width, i.height);
    };
    return io;
}

juce::Point<int> outputSize(const Arrangement& a, const RenderIO& io)
{
    int first = -1;
    for (int k = 0; k < (int) a.clips.size(); ++k)
        if (a.clips[(size_t) k].lane == picture && (first < 0 || a.clips[(size_t) k].at < a.clips[(size_t) first].at)) first = k;
    juce::Point<int> s;
    if (first >= 0 && io.pictureSize) s = io.pictureSize(a.sources[(size_t) a.clips[(size_t) first].source].file);
    if (s.x < 16 || s.y < 16) s = { 1280, 720 };
    if (s.x > 1920) s = { 1920, (int) std::lround((double) s.y * 1920.0 / (double) s.x) };
    if (s.y > 1920) s = { (int) std::lround((double) s.x * 1920.0 / (double) s.y), 1920 };
    return { std::max(16, s.x & ~1), std::max(16, s.y & ~1) };
}

void drawPicture(juce::Graphics& g, const juce::Image& img, int rotation, juce::Rectangle<float> area, float opacity)
{
    if (!img.isValid() || opacity <= 0.0f) return;
    const int rot = ((rotation % 360) + 360) % 360;
    const float w = (float) img.getWidth(), h = (float) img.getHeight();
    const bool turn = rot == 90 || rot == 270;
    const float uw = turn ? h : w, uh = turn ? w : h;
    const float scale = juce::jmin(area.getWidth() / uw, area.getHeight() / uh);
    const float ox = area.getX() + (area.getWidth() - uw * scale) * 0.5f, oy = area.getY() + (area.getHeight() - uh * scale) * 0.5f;
    auto tr = juce::AffineTransform();
    if (rot == 90) tr = juce::AffineTransform::rotation(juce::MathConstants<float>::halfPi).translated(h, 0.0f);
    else if (rot == 180) tr = juce::AffineTransform::rotation(juce::MathConstants<float>::pi).translated(w, h);
    else if (rot == 270) tr = juce::AffineTransform::rotation(-juce::MathConstants<float>::halfPi).translated(0.0f, w);
    g.saveState();
    g.setOpacity(juce::jlimit(0.0f, 1.0f, opacity));
    g.setImageResamplingQuality(juce::Graphics::mediumResamplingQuality);
    g.drawImageTransformed(img, tr.scaled(scale).translated(ox, oy), false);
    g.restoreState();
}

juce::String render(const Arrangement& a, RenderIO& io, const std::function<void(float)>& progress, const std::atomic<bool>* cancel)
{
    if (a.empty()) return "There is nothing on the timeline.";
    const double len = a.length();
    const auto size = outputSize(a, io);
    auto out = io.openOut ? io.openOut(size.x, size.y) : nullptr;
    if (out == nullptr) return "Saving videos is not available on this system.";
    if (out->error().isNotEmpty()) return out->error();
    SoundReader sound(a, io.openSound);

    struct State
    {
        std::unique_ptr<Pictures> p;
        juce::Image cur, nxt;
        double curT = -1.0, nxtT = 0.0;
        bool opened = false, ended = false;
    };
    std::vector<State> st(a.clips.size());
    juce::Image canvas(juce::Image::ARGB, size.x, size.y, true, juce::SoftwareImageType());
    const auto area = canvas.getBounds().toFloat();
    const int frames = std::max(1, (int) std::ceil(len * kFps - 1.0e-6));
    const auto soundTotal = (juce::int64) std::ceil(len * kRate);
    juce::int64 soundDone = 0;
    juce::AudioBuffer<float> chunk(2, 4800);
    auto writeSound = [&](juce::int64 until) {
        until = std::min(until, soundTotal);
        while (soundDone < until)
        {
            const int n = (int) std::min<juce::int64>(chunk.getNumSamples(), until - soundDone);
            chunk.clear();
            sound.read(&chunk, 0, n, soundDone, true, true);
            if (!out->sound(chunk, n)) return false;
            soundDone += n;
        }
        return true;
    };
    for (int f = 0; f < frames; ++f)
    {
        if (cancel != nullptr && cancel->load())
        {
            out->finish({});
            return "Stopped.";
        }
        const double t = (double) f / kFps;
        {
            juce::Graphics g(canvas);
            g.fillAll(juce::Colours::black);
            for (int k : picturesAt(a, t))
            {
                auto& s = st[(size_t) k];
                const auto& c = a.clips[(size_t) k];
                const double want = c.sourceTime(t);
                if (!s.opened)
                {
                    s.opened = true;
                    if (io.openPictures) s.p = io.openPictures(a.sources[(size_t) c.source].file);
                    if (s.p != nullptr)
                    {
                        s.p->seek(std::max(0.0, want));
                        s.nxt = s.p->next(s.nxtT);
                        s.ended = !s.nxt.isValid();
                    }
                }
                if (s.p == nullptr) continue;
                // the newest picture whose time has come (half a picture's time early counts)
                while (!s.ended && s.nxt.isValid() && s.nxtT <= want + 0.5 / kFps)
                {
                    s.cur = s.nxt;
                    s.curT = s.nxtT;
                    s.nxt = s.p->next(s.nxtT);
                    s.ended = !s.nxt.isValid();
                }
                const auto& pic = s.cur.isValid() ? s.cur : s.nxt;
                drawPicture(g, pic, s.p->rotation(), area, (float) level(c, t));
            }
        }
        // clips that are over: their files are closed
        for (size_t k = 0; k < st.size(); ++k)
            if (st[k].p != nullptr && a.clips[k].end() <= t) st[k] = State { nullptr, {}, {}, -1.0, 0.0, true, true };
        if (!writeSound((juce::int64) std::llround((double) (f + 1) / kFps * kRate)))
            return out->error().isNotEmpty() ? out->error() : juce::String("Writing the sound failed.");
        if (!out->picture(canvas, t)) return out->error().isNotEmpty() ? out->error() : juce::String("Writing a picture failed.");
        if (progress) progress(0.95f * (float) (f + 1) / (float) frames);
    }
    if (!writeSound(soundTotal)) return out->error().isNotEmpty() ? out->error() : juce::String("Writing the sound failed.");
    return out->finish([&](float p) { if (progress) progress(0.95f + 0.05f * p); });
}
} // namespace ampsurd::arrange
