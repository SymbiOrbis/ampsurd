#include "PlayerRecorder.h"

#include <algorithm>
#include <tuple>

#include <cmath>

#include "ampsurd/Resampler.h"

namespace
{
juce::String timestamp() { return juce::Time::getCurrentTime().formatted("%Y-%m-%d %H-%M-%S"); }

// Reads a file as a stream of stereo samples at the session rate (resampled when needed).
class SessionStream
{
public:
    SessionStream(juce::AudioFormatManager& fm, const juce::File& f, double sessionRate)
    {
        reader.reset(fm.createReaderFor(f));
        if (reader)
            resampler = std::make_unique<ampsurd::StreamResampler>(reader->sampleRate, sessionRate, 2);
        fifo.assign(2, {});
    }
    bool ok() const { return reader != nullptr; }
    juce::int64 sessionLength(double sessionRate) const
    {
        return reader ? (juce::int64) std::ceil((double) reader->lengthInSamples * sessionRate / reader->sampleRate) : 0;
    }
    // fills n samples (zeros after the end)
    void read(float* L, float* R, int n)
    {
        while ((int) (fifo[0].size() - fifoPos) < n && !finished)
        {
            const int chunk = 16384;
            juce::AudioBuffer<float> b(2, chunk);
            const auto remaining = reader->lengthInSamples - filePos;
            const int got = (int) std::min<juce::int64>(chunk, remaining);
            if (got > 0)
            {
                reader->read(&b, 0, got, filePos, true, true);
                if (reader->numChannels == 1) b.copyFrom(1, 0, b, 0, 0, got); // mono file: both sides
                filePos += got;
                const float* p[2] = { b.getReadPointer(0), b.getReadPointer(1) };
                compact();
                resampler->process(p, got, fifo);
            }
            else
            {
                compact();
                resampler->finish(fifo);
                finished = true;
            }
        }
        for (int i = 0; i < n; ++i)
        {
            const bool has = fifoPos + (size_t) i < fifo[0].size();
            L[i] = has ? fifo[0][fifoPos + (size_t) i] : 0.0f;
            R[i] = has ? fifo[1][fifoPos + (size_t) i] : 0.0f;
        }
        fifoPos = std::min(fifo[0].size(), fifoPos + (size_t) n);
    }

    // from session sample `pos` on (the resampler starts fresh there: a few samples settle - used 1 s before what counts)
    void seek(juce::int64 pos, double sessionRate)
    {
        if (!reader || pos <= 0) return;
        filePos = std::min<juce::int64>(reader->lengthInSamples, (juce::int64) std::floor((double) pos * reader->sampleRate / sessionRate));
        resampler = std::make_unique<ampsurd::StreamResampler>(reader->sampleRate, sessionRate, 2);
        for (auto& c : fifo) c.clear();
        fifoPos = 0;
        finished = false;
    }

private:
    void compact()
    {
        if (fifoPos > 0)
            for (auto& c : fifo) c.erase(c.begin(), c.begin() + (long) fifoPos);
        fifoPos = 0;
    }
    std::unique_ptr<juce::AudioFormatReader> reader;
    std::unique_ptr<ampsurd::StreamResampler> resampler;
    std::vector<std::vector<float>> fifo;
    size_t fifoPos = 0;
    juce::int64 filePos = 0;
    bool finished = false;
};
} // namespace

juce::StringArray PlayerRecorder::formatNames()
{
    return { "WAV 16-bit (CD)", "WAV 24-bit", "WAV 32-bit float", "FLAC 16-bit", "FLAC 24-bit" };
}

juce::Array<double> PlayerRecorder::exportRates() { return { 44100.0, 48000.0, 96000.0 }; }

PlayerRecorder::PlayerRecorder()
{
    formats.registerBasicFormats(); // WAV, AIFF, FLAC, Ogg Vorbis, MP3 (decoding) (+ Windows Media on Windows)
    for (auto& l : lanes)
    {
        l.takeThumb = std::make_unique<juce::AudioThumbnail>(256, formats, thumbCache);
        l.passThumb = std::make_unique<juce::AudioThumbnail>(256, formats, thumbCache);
    }
    lanes[0].armed.store(true); // GUITAR is armed from the start, INPUT 2 is armed by hand (owner 2026-11-12)
    readThread.startThread();
    writeThread.startThread();
}

PlayerRecorder::~PlayerRecorder()
{
    alive->store(false);
    loopJumper.cancelPendingUpdate();
    stopDemoSound();
    jobs.removeAllJobs(true, 30000);
    renderJobs.removeAllJobs(true, 30000);
    for (auto& l : lanes)
    {
        std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> old;
        {
            const juce::ScopedLock sl(writerLock);
            old = std::move(l.writer);
        }
        old.reset();
        swapTrack(l.take, nullptr);
    }
    swapTrack(backing, nullptr);
    readThread.stopThread(2000);
    writeThread.stopThread(2000);
    for (auto& l : lanes) { l.takeThumb.reset(); l.passThumb.reset(); } // before the thumbnail cache goes
}

juce::File PlayerRecorder::getRecordingsFolder() const
{
    return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("AMPSURD").getChildFile("Recordings");
}

void PlayerRecorder::prepare(double sr, int block)
{
    fileSoundOn.store(false);
    fileSound.reset(); // (a saved video's sound: made for the old rate)
    const bool rateChanged = std::abs(sr - sampleRate) > 0.5;
    if (rateChanged)
    {
        // clip positions are session samples: keep them at the same times
        const double k = sr / sampleRate;
        auto scale = [k](std::vector<Clip>& list) {
            for (auto& c : list)
            {
                c.fileStart = (juce::int64) std::llround((double) c.fileStart * k);
                c.fileLength = (juce::int64) std::llround((double) c.fileLength * k);
                c.in = (juce::int64) std::llround((double) c.in * k);
                c.out = (juce::int64) std::llround((double) c.out * k);
            }
        };
        for (int t = 0; t < kTracks; ++t)
        {
            auto& l = lanes[(size_t) t];
            scale(l.clips);
            scale(l.renderedClips);
            for (auto& u : undoSnaps) scale(u.clips[(size_t) t]);
            for (auto& u : redoSnaps) scale(u.clips[(size_t) t]);
            l.takeStart.store((juce::int64) std::llround((double) l.takeStart.load() * k));
        }
    }
    sampleRate = sr;
    maxBlock = std::max(1, block);
    bufA.setSize(2, maxBlock);
    bufB.setSize(2, maxBlock);
    recBuf.setSize(2, maxBlock);
    zeroBuf.setSize(2, maxBlock);
    zeroBuf.clear();
    bufC.setSize(2, maxBlock);
    diScratch.assign((size_t) maxBlock, 0.0f);
    bufD.setSize(2, maxBlock);
    for (auto& l : lanes)
    {
        l.diRing.assign((size_t) 1 << 15, 0.0f);
        l.diRingPos = 0;
    }
    limiter.prepare(sr);
    clickBlock.assign((size_t) maxBlock, 0.0);
    clickDelay.assign((size_t) limiter.getLatencySamples() + 1, 0.0);
    clickDelayPos = 0;
    if (drumKit == nullptr || !juce::exactlyEqual(drumKit->getSampleRate(), sr)) drumKit = ampsurd::drums::Kit::make(sr); // audio is stopped here
    drumSeq.reset();
    bool anyTake = false;
    for (auto& l : lanes) anyTake = anyTake || l.take != nullptr;
    if (rateChanged || backing || anyTake)
    {
        closePunches();
        endPasses();
        state.store((int) State::stopped);
        songPos.store(0);
        if (backingReady.load()) loadBacking(backingFile);
        for (int t = 0; t < kTracks; ++t)
        {
            if (lanes[(size_t) t].takeReady.load()) loadTakeForPlayback(t);
            if (lanes[(size_t) t].diReady.load()) loadDiForPlayback(t);
        }
    }
}

// ---------------------------------------------------------------------------------------------
std::unique_ptr<PlayerRecorder::Track> PlayerRecorder::makeTrack(const juce::File& f, juce::String& error, juce::int64& sessionLength)
{
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(f));
    if (!reader) { error = "Could not read this file (WAV, FLAC, MP3, OGG, AIFF)."; return nullptr; }
    return makeTrack(std::move(reader), error, sessionLength);
}

std::unique_ptr<PlayerRecorder::Track> PlayerRecorder::makeTrack(std::unique_ptr<juce::AudioFormatReader> reader, juce::String& error, juce::int64& sessionLength)
{
    if (!reader) { error = "Nothing to read."; return nullptr; }
    if (reader->lengthInSamples <= 0) { error = "The file contains no audio."; return nullptr; }
    auto t = std::make_unique<Track>();
    t->fileRate = reader->sampleRate;
    t->ratio = t->fileRate / sampleRate;
    sessionLength = (juce::int64) std::ceil((double) reader->lengthInSamples / t->ratio);
    auto* src = new juce::AudioFormatReaderSource(reader.release(), true);
    t->buffering = std::make_unique<juce::BufferingAudioSource>(src, readThread, true, 1 << 17, 2, true);
    if (std::abs(t->ratio - 1.0) > 1e-9)
    {
        t->resampler = std::make_unique<juce::ResamplingAudioSource>(t->buffering.get(), false, 2);
        t->resampler->setResamplingRatio(t->ratio);
    }
    t->out().prepareToPlay(maxBlock, sampleRate); // fills the read-ahead buffer (blocking, message thread)
    return t;
}

void PlayerRecorder::swapTrack(std::unique_ptr<Track>& slot, std::unique_ptr<Track> next)
{
    std::unique_ptr<Track> old;
    {
        const juce::ScopedLock sl(trackLock);
        old = std::move(slot);
        slot = std::move(next);
    }
    if (old) old->out().releaseResources(); // deleted outside the lock
}

void PlayerRecorder::seek(Track& t, juce::int64 pos)
{
    {
        const juce::ScopedLock sl(trackLock);
        t.buffering->setNextReadPosition((juce::int64) std::llround((double) pos * t.ratio));
        if (t.resampler) t.resampler->flushBuffers();
    }
    waitReady(t, 1000);
}

void PlayerRecorder::waitReady(Track& t, int timeoutMs)
{
    // block (message thread) until the read-ahead holds the first second, so playback starts complete
    juce::AudioBuffer<float> dummy(2, 1);
    const int need = (int) std::ceil(sampleRate * t.ratio);
    juce::AudioSourceChannelInfo probe(&dummy, 0, 1);
    probe.numSamples = need;
    t.buffering->waitForNextAudioBlockReady(probe, (juce::uint32) timeoutMs);
}

void PlayerRecorder::readTrack(Track& t, juce::AudioBuffer<float>& buf, int n, bool offline) noexcept
{
    if (offline)
    {
        juce::AudioSourceChannelInfo probe(&buf, 0, n);
        probe.numSamples = (int) std::ceil(n * t.ratio) + 16;
        t.buffering->waitForNextAudioBlockReady(probe, 2000);
    }
    juce::AudioSourceChannelInfo info(&buf, 0, n);
    t.out().getNextAudioBlock(info);
}

juce::String PlayerRecorder::playFileSound(std::unique_ptr<juce::AudioFormatReader> reader, double fromSeconds)
{
    stopFileSound();
    juce::String error;
    juce::int64 len = 0;
    auto t = makeTrack(std::move(reader), error, len);
    if (t == nullptr) return error.isNotEmpty() ? error : juce::String("The video's sound cannot be played.");
    const auto pos = juce::jlimit<juce::int64>(0, std::max<juce::int64>(0, len - 1), (juce::int64) std::llround(fromSeconds * sampleRate));
    fileSoundLength.store(len);
    fileSoundPos.store(pos);
    seek(*t, pos);
    swapTrack(fileSound, std::move(t));
    fileSoundOn.store(true, std::memory_order_release);
    return {};
}

void PlayerRecorder::seekFileSound(double seconds)
{
    if (fileSound == nullptr) return;
    const auto pos = juce::jlimit<juce::int64>(0, std::max<juce::int64>(0, fileSoundLength.load() - 1), (juce::int64) std::llround(seconds * sampleRate));
    seek(*fileSound, pos);
    fileSoundPos.store(pos);
    fileSoundOn.store(true, std::memory_order_release);
}

void PlayerRecorder::stopFileSound()
{
    fileSoundOn.store(false, std::memory_order_release);
    swapTrack(fileSound, nullptr);
}

// ---------------------------------------------------------------------------------------------
void PlayerRecorder::process(double* L, double* R, int n, int ampsurdLatency, bool offline, const float* in2, double* p2L, double* p2R,
                             const float* di1, const float* di2) noexcept
{
    processImpl(L, R, n, ampsurdLatency, offline, in2, p2L, p2R, di1, di2);
    // REPEAT: past the part's end nothing of the song is heard until the jump back (a few ms)
    if (repeatOn.load(std::memory_order_relaxed) && getState() == State::playing)
    {
        const auto to = loopTo.load(std::memory_order_relaxed), from = loopFrom.load(std::memory_order_relaxed);
        const auto pos = songPos.load(std::memory_order_relaxed);
        // only when the song crosses the part's end (PLAY started after it plays on, as in REAPER)
        if (to > from && (loopJumpPending.load(std::memory_order_relaxed) || (pos >= to && pos - n < to)))
        {
            const int over = loopJumpPending.load(std::memory_order_relaxed) ? n : (int) std::min<juce::int64>(n, pos - to);
            for (int i = n - over; i < n; ++i) { L[i] = 0.0; R[i] = 0.0; }
            if (!loopJumpPending.exchange(true)) loopJumper.triggerAsyncUpdate();
        }
    }
    // SESSION RECORDING: everything that is heard, every block (playing, stopped, jumping, REAMP on / off) - the
    // sound stays in step with the screen / camera picture from the first block to STOP SESSION
    if (demoOn.load(std::memory_order_relaxed) && n <= maxBlock)
    {
        {
            float* a = demoBuf.getWritePointer(0);
            float* b = demoBuf.getWritePointer(1);
            for (int i = 0; i < n; ++i) { a[i] = (float) L[i]; b[i] = (float) R[i]; }
            const float* ptrs[2] = { a, b };
            const juce::ScopedTryLock tl(writerLock);
            if (tl.isLocked() && demoWriter)
            {
                if (demoSamples.load(std::memory_order_relaxed) == 0)
                    demoWallMs.store(juce::Time::currentTimeMillis(), std::memory_order_relaxed);
                if (demoWriter->write(ptrs, n) || offline)
                    demoSamples.fetch_add(n, std::memory_order_relaxed);
            }
        }
    }
}

void PlayerRecorder::setLoop(double fromSeconds, double toSeconds)
{
    const auto a = std::max<juce::int64>(0, (juce::int64) std::llround(std::min(fromSeconds, toSeconds) * sampleRate));
    const auto b = std::max<juce::int64>(0, (juce::int64) std::llround(std::max(fromSeconds, toSeconds) * sampleRate));
    loopTo.store(0);
    loopFrom.store(a);
    loopTo.store(b - a >= (juce::int64) (0.05 * sampleRate) ? b : 0);
}

void PlayerRecorder::setRepeat(bool on)
{
    if (!loopJumper.fn)
        loopJumper.fn = [this] {
            // message thread: the jump back, as a click on the timeline does (passes end and start again)
            if (repeatOn.load() && hasLoop() && getState() == State::playing) setPositionSeconds(getLoopFromSeconds());
            loopJumpPending.store(false);
        };
    repeatOn.store(on);
    if (!on) loopJumpPending.store(false);
}

juce::String PlayerRecorder::startDemoSound(const juce::File& f)
{
    stopDemoSound();
    f.getParentDirectory().createDirectory();
    std::unique_ptr<juce::OutputStream> os = f.createOutputStream();
    if (!os) return "The demo sound could not be written: " + f.getFullPathName();
    juce::WavAudioFormat wav;
    auto w = wav.createWriterFor(os, juce::AudioFormatWriterOptions {}.withSampleRate(sampleRate).withNumChannels(2).withBitsPerSample(32)
                                         .withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    if (!w) return "The demo sound could not be written: " + f.getFullPathName();
    auto tw = std::make_unique<juce::AudioFormatWriter::ThreadedWriter>(w.release(), writeThread, 1 << 20);
    demoBuf.setSize(2, maxBlock);
    demoSamples.store(0);
    demoWallMs.store(0);
    {
        const juce::ScopedLock sl(writerLock);
        demoWriter = std::move(tw);
    }
    demoFile = f;
    demoOn.store(true);
    return {};
}

PlayerRecorder::DemoSound PlayerRecorder::stopDemoSound()
{
    DemoSound d;
    if (!demoOn.exchange(false)) return d;
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> old;
    {
        const juce::ScopedLock sl(writerLock);
        old = std::move(demoWriter);
    }
    old.reset(); // flushes and closes the file
    d.file = demoFile;
    d.firstSampleWallMs = demoWallMs.load();
    d.samples = demoSamples.load();
    return d;
}

double PlayerRecorder::demoAudioLeadSeconds(juce::int64 firstSampleWallMs, juce::int64 cameraFirstFrameMs) const
{
    // the first sample was made at firstSampleWallMs and heard the output latency later; the camera sees the player
    // at its own clock - the same reasoning as attachVideo, plus SOUND OFFSET
    const int dev = deviceLatency ? deviceLatency() : 0;
    const double outMs = (0.5 * dev + limiter.getLatencySamples()) * 1000.0 / sampleRate;
    return ((double) (firstSampleWallMs - cameraFirstFrameMs) + outMs + (double) videoOffsetMs.load()) / 1000.0;
}

void PlayerRecorder::processImpl(double* L, double* R, int n, int ampsurdLatency, bool offline, const float* in2, double* p2L, double* p2R,
                                 const float* di1, const float* di2) noexcept
{
    // the DI of the last 0.68 s, so that it can be written AMPSURD's latency later - then it lines up with the
    // sound recorded from AMPSURD's output exactly
    {
        const float* dis[kTracks] = { di1, p2L != nullptr ? di2 : nullptr };
        for (int t = 0; t < kTracks; ++t)
        {
            auto& ring = lanes[(size_t) t].diRing;
            if (ring.empty()) continue;
            int& w = lanes[(size_t) t].diRingPos;
            const int mask = (int) ring.size() - 1;
            for (int i = 0; i < n; ++i)
            {
                ring[(size_t) w] = dis[t] != nullptr ? dis[t][i] : 0.0f;
                w = (w + 1) & mask;
            }
        }
    }
    if (p2L == nullptr || p2R == nullptr) p2L = p2R = nullptr;
    if (p2L != nullptr) in2 = nullptr; // TWO PLAYERS: INPUT 2 = player 2's sound, not the raw input
    lastAmpsurdLatency.store(ampsurdLatency, std::memory_order_relaxed);
    const auto st = (State) state.load(std::memory_order_acquire);
    const bool running = st == State::playing || st == State::recording;
    // the audio interface's clock against the computer's, while the song runs (owner 2026-12-24: picture and sound
    // drifting apart in long video takes): the computer time between two blocks belongs to the earlier block's
    // samples; a gap (paused, stopped, a stalled device) starts a new stretch
    {
        const double nowMs = juce::Time::getMillisecondCounterHiRes();
        if (clkResetPending.exchange(false, std::memory_order_acq_rel))
        {
            clkSamples.store(0, std::memory_order_relaxed);
            clkHostMs.store(0.0, std::memory_order_relaxed);
            clkLastMs = 0.0;
        }
        if (running && !offline && clkLastMs > 0.0 && nowMs - clkLastMs < 500.0)
        {
            clkSamples.store(clkSamples.load(std::memory_order_relaxed) + clkLastN, std::memory_order_relaxed);
            clkHostMs.store(clkHostMs.load(std::memory_order_relaxed) + (nowMs - clkLastMs), std::memory_order_relaxed);
        }
        clkLastMs = running ? nowMs : 0.0;
        clkLastN = n;
    }
    auto& gl = lanes[0]; // GUITAR
    auto& il = lanes[1]; // INPUT 2
    const auto pan = ampsurd::Engine::panGains(gl.pan.load(std::memory_order_relaxed));
    const double vol = juce::Decibels::decibelsToGain((double) gl.gainDb.load(std::memory_order_relaxed), -100.0);
    // GUITAR PAN = where your guitar sits in the stereo image, always (also before REC, so you hear where
    // it will be). It is applied BEFORE the guitar is recorded: panned left -> the take is in the left
    // channel (stereo layering: one take left, BOUNCE, the next one right). Centre = untouched.
    {
        const double tl = pan[0], tr = pan[1];
        if (!(juce::exactlyEqual(panLiveL, tl) && juce::exactlyEqual(panLiveR, tr) && juce::exactlyEqual(tl, 1.0) && juce::exactlyEqual(tr, 1.0)))
        {
            for (int i = 0; i < n; ++i)
            {
                panLiveL += (tl - panLiveL) * 0.002;
                panLiveR += (tr - panLiveR) * 0.002;
                L[i] *= panLiveL;
                R[i] *= panLiveR;
            }
            if (std::abs(tl - panLiveL) < 1e-7) panLiveL = tl;
            if (std::abs(tr - panLiveR) < 1e-7) panLiveR = tr;
        }
    }
    // GUITAR VOL: the live guitar on the monitors while recording (incl. count-in and pause), like the take
    // it becomes; otherwise unchanged. Applied AFTER the guitar was recorded (the file keeps its level).
    const bool liveAsTrack = st == State::recording || st == State::pausedRec;
    auto monitorLive = [&](int from) {
        const double tl = liveAsTrack ? vol : 1.0, tr = tl;
        if (juce::exactlyEqual(liveL, tl) && juce::exactlyEqual(liveR, tr) && juce::exactlyEqual(tl, 1.0)) return; // untouched (bit-transparent)
        for (int i = from; i < n; ++i)
        {
            liveL += (tl - liveL) * 0.002;
            liveR += (tr - liveR) * 0.002;
            L[i] *= liveL;
            R[i] *= liveR;
        }
        if (std::abs(tl - liveL) < 1e-7) liveL = tl;
        if (std::abs(tr - liveR) < 1e-7) liveR = tr;
    };
    // INPUT 2 (a mic, a keyboard...): heard while it is armed, at INPUT 2 VOL and PAN. Recorded with its PAN
    // (like the guitar), never with VOL.
    const auto pan2 = ampsurd::Engine::panGains(il.pan.load(std::memory_order_relaxed));
    if (p2L != nullptr)
    {
        // TWO PLAYERS: player 2's PAN on their live sound (recorded with it, like the guitar's)
        float pk = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            pan2LiveL += (pan2[0] - pan2LiveL) * 0.002;
            pan2LiveR += (pan2[1] - pan2LiveR) * 0.002;
            p2L[i] *= pan2LiveL;
            p2R[i] *= pan2LiveR;
            pk = std::max(pk, (float) std::max(std::abs(p2L[i]), std::abs(p2R[i])));
        }
        if (std::abs(pan2[0] - pan2LiveL) < 1e-7) pan2LiveL = pan2[0];
        if (std::abs(pan2[1] - pan2LiveR) < 1e-7) pan2LiveR = pan2[1];
        if (pk > input2Peak.load(std::memory_order_relaxed)) input2Peak.store(pk, std::memory_order_relaxed);
    }
    if (in2 != nullptr)
    {
        float pk = 0.0f;
        for (int i = 0; i < n; ++i) pk = std::max(pk, std::abs(in2[i]));
        if (pk > input2Peak.load(std::memory_order_relaxed)) input2Peak.store(pk, std::memory_order_relaxed);
    }
    auto monitorInput2 = [&] {
        if (p2L != nullptr)
        {
            // TWO PLAYERS: player 2 always heard (LISTEN off: not), at INPUT 2 VOL while recording - like the guitar
            const double v2 = juce::Decibels::decibelsToGain((double) il.gainDb.load(std::memory_order_relaxed), -100.0);
            const double tg = input2Listen.load(std::memory_order_relaxed) ? (liveAsTrack ? v2 : 1.0) : 0.0;
            for (int i = 0; i < n; ++i)
            {
                mon2L += (tg - mon2L) * 0.002;
                L[i] += mon2L * p2L[i];
                R[i] += mon2L * p2R[i];
            }
            if (std::abs(tg - mon2L) < 1e-7) mon2L = tg;
            mon2R = mon2L;
            return;
        }
        const bool on = in2 != nullptr && il.armed.load(std::memory_order_relaxed) && input2Listen.load(std::memory_order_relaxed);
        const double v2 = juce::Decibels::decibelsToGain((double) il.gainDb.load(std::memory_order_relaxed), -100.0);
        const double tl = on ? pan2[0] * v2 : 0.0, tr = on ? pan2[1] * v2 : 0.0;
        if (in2 == nullptr) { mon2L = mon2R = 0.0; return; }
        if (juce::exactlyEqual(tl, 0.0) && juce::exactlyEqual(tr, 0.0) && juce::exactlyEqual(mon2L, 0.0) && juce::exactlyEqual(mon2R, 0.0)) return;
        for (int i = 0; i < n; ++i)
        {
            mon2L += (tl - mon2L) * 0.002;
            mon2R += (tr - mon2R) * 0.002;
            L[i] += mon2L * (double) in2[i];
            R[i] += mon2R * (double) in2[i];
        }
        if (std::abs(tl - mon2L) < 1e-7) mon2L = tl;
        if (std::abs(tr - mon2R) < 1e-7) mon2R = tr;
    };

    {
        const juce::SpinLock::ScopedTryLockType dl(drumsLock); // the newest drums (if the message thread is not just publishing)
        if (dl.isLocked() && drumsAudio != drumsLive) drumsAudio = drumsLive;
    }
    updateTempoAudio();
    // count-in (REC from STOP): only clicks; the song does not move and nothing is recorded yet
    if (running && countInLeft.load(std::memory_order_relaxed) > 0)
    {
        const juce::int64 left = countInLeft.load(std::memory_order_relaxed);
        monitorLive(0);
        monitorInput2();
        addClicks(L, R, n, (double) (countInEnd - left), 2);
        countInLeft.store(std::max<juce::int64>(0, left - n), std::memory_order_relaxed);
        limiter.process(L, R, n);
        mixClicks(L, R, n);
        return;
    }

    if (running)
    {
        const juce::int64 pos = songPos.load(std::memory_order_relaxed);
        if (playWallPending.exchange(false, std::memory_order_acq_rel))
        {
            playWallMs.store(juce::Time::currentTimeMillis(), std::memory_order_relaxed); // RE-FILM sync
            playWallPos.store(pos, std::memory_order_relaxed);
        }

        // 1. record: GUITAR as AMPSURD outputs it, with GUITAR PAN (before the tracks are added); INPUT 2 as it
        //    comes in, with its PAN. Every pass is recorded while a take exists (so a correction can be extended
        //    to before its punch-in).
        for (int t = 0; t < kTracks; ++t)
        {
            auto& ln = lanes[(size_t) t];
            if (!ln.passActive.load(std::memory_order_acquire)) continue;
            if (ln.passStartPending.exchange(false))
            {
                passWallMs.store(juce::Time::currentTimeMillis(), std::memory_order_relaxed); // video sync
                passWallPos.store(pos, std::memory_order_relaxed);
                const juce::int64 start = pos - ln.pendingCompensation.load();
                ln.recSkip = start < 0 ? -start : 0;
                ln.passStart.store(std::max<juce::int64>(0, start));
            }
            const int skip = (int) std::min<juce::int64>(ln.recSkip, n);
            ln.recSkip -= skip;
            const int count = n - skip;
            if (count <= 0) continue;
            auto* a = recBuf.getWritePointer(0);
            auto* b = recBuf.getWritePointer(1);
            if (t == 0)
                for (int i = 0; i < count; ++i)
                {
                    a[i] = (float) L[skip + i];
                    b[i] = (float) R[skip + i];
                }
            else if (p2L != nullptr)
                for (int i = 0; i < count; ++i)
                {
                    a[i] = (float) p2L[skip + i]; // TWO PLAYERS: player 2's sound, with their PAN
                    b[i] = (float) p2R[skip + i];
                }
            else
                for (int i = 0; i < count; ++i)
                {
                    const double x = in2 != nullptr ? (double) in2[skip + i] : 0.0;
                    a[i] = (float) (x * pan2[0]);
                    b[i] = (float) (x * pan2[1]);
                }
            const float* ptrs[2] = { a, b };
            const juce::ScopedLock sl(writerLock);
            if (ln.writer)
            {
                // real time: a 21 s write-ahead buffer (it was 2.7 s: a disk held up by antivirus / cloud sync dropped
                // sound without a word, and the take got shorter than the picture - owner 2026-12-24). If the disk is
                // still behind, the missing stretch is written as silence as soon as it can take data again, so
                // everything after it stays in time. Offline (tests, bounces) waits for the disk instead.
                if (ln.owed > 0)
                {
                    const float* zp[2] = { zeroBuf.getReadPointer(0), zeroBuf.getReadPointer(1) };
                    while (ln.owed > 0)
                    {
                        const int z = (int) std::min<juce::int64>(ln.owed, zeroBuf.getNumSamples());
                        if (!ln.writer->write(zp, z)) break;
                        ln.owed -= z;
                    }
                }
                bool ok = ln.owed == 0 && ln.writer->write(ptrs, count);
                for (int tries = 0; !ok && offline && tries < 2000; ++tries)
                {
                    juce::Thread::sleep(1);
                    ok = ln.writer->write(ptrs, count);
                }
                if (!ok && !offline)
                {
                    ln.owed += count;
                    ln.dropped.fetch_add(count, std::memory_order_relaxed);
                }
            }
            if (ln.diWriter && !ln.diBroken && !ln.diRing.empty())
            {
                // the DI, delayed by AMPSURD's latency: sample k of the DI file is the guitar that made sample k of
                // the take (the same skip at the start)
                const int mask = (int) ln.diRing.size() - 1;
                const int lat = juce::jlimit(0, mask - n, ampsurdLatency);
                float* d = diScratch.data();
                for (int i = 0; i < count; ++i)
                    d[i] = ln.diRing[(size_t) ((ln.diRingPos - n + skip + i - lat + 2 * (mask + 1)) & mask)];
                const float* dp[1] = { d };
                bool ok = ln.diWriter->write(dp, count);
                for (int tries = 0; !ok && offline && tries < 2000; ++tries)
                {
                    juce::Thread::sleep(1);
                    ok = ln.diWriter->write(dp, count);
                }
                if (!ok) ln.diBroken = true; // a DI with a gap would not line up any more: this pass gets none
            }
        }

        monitorLive(0); // after the recording: the file keeps the guitar's level
        monitorInput2();

        const double tB = backingReady.load() ? juce::Decibels::decibelsToGain((double) backingGainDb.load(), -100.0) : 0.0;

        const juce::ScopedLock tl(trackLock); // held only briefly by the message thread (swap / seek)

        // 2. backing track
        if (backingReady.load() && backing)
        {
            readTrack(*backing, bufA, n, offline);
            const float* a = bufA.getReadPointer(0);
            const float* b = bufA.getReadPointer(1);
            float pk = 0.0f;
            const auto [balL, balR] = balanceGains(backingPan.load(std::memory_order_relaxed));
            for (int i = 0; i < n; ++i)
            {
                gB += (tB - gB) * 0.002;
                L[i] += gB * balL * a[i];
                R[i] += gB * balR * b[i];
                pk = std::max(pk, std::max(std::abs(a[i]), std::abs(b[i])) * (float) gB);
            }
            if (pk > backingPeak.load(std::memory_order_relaxed)) backingPeak.store(pk, std::memory_order_relaxed);
        }

        // 3. the takes (the composite of all clips of each track)
        for (auto& ln : lanes)
        {
            if (!(ln.takeReady.load() && ln.take)) continue;
            // while a correction is being recorded on this track, its old take is silent from the punch-in on
            const bool muted = st == State::recording && ln.rec.load(std::memory_order_relaxed)
                               && pos >= ln.muteTakeFrom.load(std::memory_order_relaxed);
            // REAMP: the take is silent - its DI plays through AMPSURD instead (it is already in L / R)
            const bool reamped = ln.reamp.load(std::memory_order_relaxed) && ln.diReady.load(std::memory_order_relaxed);
            const double tT = muted || reamped ? 0.0 : juce::Decibels::decibelsToGain((double) ln.gainDb.load(), -100.0);
            const juce::int64 ts = ln.takeStart.load();
            const int off = (int) juce::jlimit<juce::int64>(0, n, ts - pos);
            if (off >= n) continue;
            readTrack(*ln.take, bufB, n - off, offline);
            const float* a = bufB.getReadPointer(0);
            const float* b = bufB.getReadPointer(1);
            float pk = 0.0f;
            for (int i = 0; i < n - off; ++i)
            {
                ln.g += (tT - ln.g) * 0.002; // the take already has its pan (recorded with it)
                L[off + i] += ln.g * a[i];
                R[off + i] += ln.g * b[i];
                pk = std::max(pk, std::max(std::abs(a[i]), std::abs(b[i])) * (float) ln.g);
            }
            if (pk > ln.peak.load(std::memory_order_relaxed)) ln.peak.store(pk, std::memory_order_relaxed);
        }
        // 3b. DRUMS (before the limiter, like the backing)
        if (drumsAudio != nullptr && drumKit != nullptr) drumSeq.render(*drumsAudio, *drumKit, tempoAudio, L, R, n, pos);
        // 4. metronome (after the guitar was recorded: heard, never in the recording)
        if (clickOn.load(std::memory_order_relaxed)) addClicks(L, R, n, (double) pos, 1);
        juce::int64 expected = pos; // only advance if the message thread did not move the position meanwhile
        songPos.compare_exchange_strong(expected, pos + n, std::memory_order_relaxed);
    }
    else if (liveAsTrack)
    {
        monitorLive(0); // REC paused: the guitar sounds as it will on the track
        monitorInput2();
    }
    else if (st == State::stopped && clickOn.load(std::memory_order_relaxed))
    {
        monitorLive(0);
        monitorInput2();
        addClicks(L, R, n, (double) freeClickPos, 0); // practising without the transport
        freeClickPos += n;
    }
    else
    {
        monitorLive(0); // glides back to unchanged after recording
        monitorInput2();
        currentBeat.store(-1, std::memory_order_relaxed);
        clickSource = -1;
    }

    if (!running && drumKit != nullptr) // stopped / paused: the last hits ring out (and an auditioned drum)
        drumSeq.tailsOnly(*drumKit, drumsAudio != nullptr ? juce::Decibels::decibelsToGain((double) drumsAudio->gainDb, -100.0) : 1.0, L, R, n);
    if (const int a = auditionReq.exchange(-1, std::memory_order_relaxed); a >= 0 && drumKit != nullptr)
        drumSeq.hit(*drumKit, a / 4, a % 4, 0, drumsAudio != nullptr ? drumsAudio->levelGain(a / 4) : 1.0f); // heard from the next block on (at its level)
    // a saved video's own sound while it is watched (the song is stopped then)
    if (fileSoundOn.load(std::memory_order_acquire))
    {
        const juce::ScopedLock tl(trackLock);
        if (fileSound)
        {
            readTrack(*fileSound, bufC, n, offline);
            const float* a = bufC.getReadPointer(0);
            const float* b = bufC.getReadPointer(1);
            for (int i = 0; i < n; ++i)
            {
                L[i] += a[i];
                R[i] += b[i];
            }
            const auto p = fileSoundPos.load(std::memory_order_relaxed) + n;
            fileSoundPos.store(p, std::memory_order_relaxed);
            if (p >= fileSoundLength.load(std::memory_order_relaxed)) fileSoundOn.store(false, std::memory_order_release);
        }
    }

    // 5. the sum never clips (always in the path, so the latency is constant); the click comes on top
    limiter.process(L, R, n);
    mixClicks(L, R, n);
}

void PlayerRecorder::mixClicks(double* L, double* R, int n) noexcept
{
    const int d = (int) clickDelay.size();
    for (int i = 0; i < n; ++i)
    {
        // delayed by the limiter's look-ahead: the click stays exactly in time with the music
        const double raw = clickDelay[(size_t) clickDelayPos];
        clickDelay[(size_t) clickDelayPos] = clickBlock[(size_t) i];
        clickBlock[(size_t) i] = raw;
        if (++clickDelayPos >= d) clickDelayPos = 0;
    }
    mixClickInto(L, R, clickBlock.data(), n);
    std::fill(clickBlock.begin(), clickBlock.begin() + n, 0.0);
}

// ---------------------------------------------------------------------------------------------
// Metronome
// ---------------------------------------------------------------------------------------------
void PlayerRecorder::setMetronome(bool on, double bpm, int beatsPerBar, bool compound, float volumeDb, int bars)
{
    if (on && !clickOn.load()) { freeClickPos = 0; clickSynth.restartGrid(); }
    clickBpm.store(juce::jlimit(20.0, 400.0, bpm));
    clickBeats.store(juce::jlimit(1, 16, beatsPerBar));
    clickCompound.store(compound);
    clickVolDb.store(volumeDb);
    countInBars.store(juce::jlimit(0, 4, bars));
    clickOn.store(on);
}

int PlayerRecorder::getCountInBeatsLeft() const
{
    const auto left = countInLeft.load();
    if (left <= 0) return 0;
    const double spc = countInMap.segment(0).samplesPerClick();
    return (int) std::ceil((double) left / spc - 1e-9);
}

void PlayerRecorder::addClicks(double* L, double* R, int n, double s0, int source) noexcept
{
    juce::ignoreUnused(L, R);
    if (source != clickSource) { clickSource = source; clickSynth.restartGrid(); }
    // the song: its tempo map; the count-in: the tempo where recording starts; stopped: the metronome row
    if (source == 0)
    {
        const auto g = drumGrid();
        const auto& f = freeMap.segment(0).grid;
        if (!juce::exactlyEqual(f.bpm, g.bpm) || f.beats != g.beats || f.compound != g.compound || !juce::exactlyEqual(f.sampleRate, g.sampleRate))
            freeMap = ampsurd::drums::TempoMap::single(g, 0.0);
    }
    const auto& map = source == 1 ? tempoAudio : source == 2 ? countInMap : freeMap;
    clickSynth.render(clickBlock.data(), n, s0, clickParams(), map, &currentBeat); // mixed after the limiter (mixClicks)
}

PlayerRecorder::ClickParams PlayerRecorder::clickParams() const noexcept
{
    ClickParams p;
    p.sampleRate = sampleRate;
    p.bpm = clickBpm.load(std::memory_order_relaxed);
    p.beats = clickBeats.load(std::memory_order_relaxed);
    p.compound = clickCompound.load(std::memory_order_relaxed);
    p.volumeDb = clickVolDb.load(std::memory_order_relaxed);
    p.sound = clickSound.load(std::memory_order_relaxed);
    return p;
}

void PlayerRecorder::ClickSynth::render(double* out, int n, double s0, const ClickParams& p, const ampsurd::drums::TempoMap& map,
                                        std::atomic<int>* beatOut) noexcept
{
    const double sr = p.sampleRate;
    const double vol = 0.5 * juce::Decibels::decibelsToGain((double) p.volumeDb, -100.0);
    const int clickLen = (int) (0.045 * sr);
    const double decay = std::exp(-1.0 / (0.009 * sr)), attack = 1.0 / std::max(1.0, 0.001 * sr);
    int segIndex = map.segmentAtSample(s0);
    const auto* seg = &map.segment(segIndex);
    double nextStart = segIndex + 1 < map.numSegments() ? map.segment(segIndex + 1).start : std::numeric_limits<double>::max();
    double spc = seg->samplesPerClick();
    for (int i = 0; i < n; ++i)
    {
        const double sPos = s0 + i;
        while (sPos >= nextStart - 1e-6)
        {
            seg = &map.segment(++segIndex);
            nextStart = segIndex + 1 < map.numSegments() ? map.segment(segIndex + 1).start : std::numeric_limits<double>::max();
            spc = seg->samplesPerClick();
        }
        const auto inSeg = (juce::int64) std::floor((sPos - seg->start) / spc + 1e-9);
        const auto beat = seg->firstClick + inSeg;
        if (beat != lastBeatIndex)
        {
            const bool onTheBeat = sPos - (seg->start + (double) inSeg * spc) < 1.0 + 1e-6; // not after a jump into the middle of a beat
            lastBeatIndex = beat;
            if (onTheBeat)
            {
                const int beats = std::max(1, seg->grid.beats), perBar = seg->clicksPerBar();
                const int inBar = (int) (((inSeg % perBar) + perBar) % perBar);
                const bool accent = inBar == 0 && beats > 1, second = seg->grid.compound && beats == 6 && inBar == 3; // 1 beat = all clicks alike
                freq = accent ? 1600.0 : second ? 1250.0 : 1000.0;
                amp = vol * (accent ? 1.0 : second ? 0.8 : 0.6);
                pos = 0;
                soundNow = p.sound;
                // HI-HAT: the same noise every time (so EVEN clicks are identical); accent = a little longer
                hatSeed = 0x9E3779B9u;
                hatX1 = hatX2 = 0.0;
                hatDecay = std::exp(-1.0 / ((accent ? 0.035 : second ? 0.028 : 0.022) * sr));
                if (beatOut != nullptr) beatOut->store(inBar, std::memory_order_relaxed);
            }
        }
        if (pos >= 0)
        {
            double v = 0.0;
            if (soundNow == 1)
            {
                // white noise, twice differentiated (+12 dB/octave: bright, like a closed hi-hat), fast decay
                hatSeed ^= hatSeed << 13;
                hatSeed ^= hatSeed >> 17;
                hatSeed ^= hatSeed << 5;
                const double x = (double) (hatSeed & 0xffffff) / (double) 0x800000 - 1.0;
                const double d2 = x - 2.0 * hatX1 + hatX2;
                hatX2 = hatX1;
                hatX1 = x;
                v = 0.5 * d2 * amp * std::min(1.0, pos * attack) * std::pow(hatDecay, (double) pos);
            }
            else
            {
                const double env = amp * std::min(1.0, pos * attack) * std::pow(decay, (double) pos);
                v = env * std::sin(2.0 * juce::MathConstants<double>::pi * freq * pos / sr);
            }
            out[i] += v;
            if (++pos >= clickLen) pos = -1;
        }
    }
}

void PlayerRecorder::mixClickInto(double* L, double* R, const double* click, int n) noexcept
{
    constexpr double ceiling = 0.891; // -1 dBFS, like the limiter
    for (int i = 0; i < n; ++i)
    {
        const double raw = click[i];
        if (juce::exactlyEqual(raw, 0.0)) continue;
        // loud, but never above -1 dBFS by itself (soft), and only into the headroom the music leaves
        double c = 0.7 * std::tanh(raw / 0.7);
        const double lo = -ceiling - juce::jmin(L[i], R[i]), hi = ceiling - juce::jmax(L[i], R[i]);
        c = lo > hi ? 0.0 : std::min(hi, std::max(lo, c));
        L[i] += c;
        R[i] += c;
    }
}

// ---------------------------------------------------------------------------------------------
juce::String PlayerRecorder::loadBacking(const juce::File& f)
{
    juce::String err;
    juce::int64 len = 0;
    auto t = makeTrack(f, err, len);
    if (!t) return err;
    seek(*t, songPos.load());
    backingReady.store(false);
    swapTrack(backing, std::move(t));
    backingFile = f;
    backingLength.store(len);
    backingReady.store(true);
    backingThumb.setSource(new juce::FileInputSource(f));
    return {};
}

void PlayerRecorder::removeBacking()
{
    backingReady.store(false);
    swapTrack(backing, nullptr);
    backingFile = juce::File();
    backingLength.store(0);
    backingThumb.clear();
}

void PlayerRecorder::positionTransports(juce::int64 pos)
{
    if (backing) seek(*backing, pos);
    for (auto& l : lanes)
        if (l.take) seek(*l.take, std::max<juce::int64>(0, pos - l.takeStart.load()));
    for (int t = 0; t < kTracks; ++t) seekDi(t, pos);
}

juce::int64 PlayerRecorder::compensationSamples(int track) const
{
    return (juce::int64) std::lround(getCompensationMs(track) * sampleRate / 1000.0);
}

void PlayerRecorder::startPass(int t)
{
    auto& ln = lanes[(size_t) t];
    if (ln.passActive.load()) return;
    const auto folder = getRecordingsFolder().getChildFile("Takes");
    folder.createDirectory();
    const auto file = folder.getNonexistentChildFile((t == 0 ? "Take " : "Input 2 take ") + timestamp(), ".wav");
    std::unique_ptr<juce::OutputStream> os = file.createOutputStream();
    if (!os) return;
    juce::WavAudioFormat wav;
    auto w = wav.createWriterFor(os, juce::AudioFormatWriterOptions {}.withSampleRate(sampleRate).withNumChannels(2).withBitsPerSample(32)
                                         .withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    if (!w) return;
    ln.passThumb->reset(2, sampleRate);
    auto tw = std::make_unique<juce::AudioFormatWriter::ThreadedWriter>(w.release(), writeThread, 1 << 20); // ~21 s at 48 kHz
    tw->setDataReceiver(ln.passThumb.get()); // live waveform while recording
    // its DI (owner 2026-12-30): mono, 32-bit float, next to it
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> dw;
    const auto diFile = diFileFor(file);
    if (canHaveDi(t))
    {
        diFile.deleteFile();
        std::unique_ptr<juce::OutputStream> dos = diFile.createOutputStream();
        std::unique_ptr<juce::AudioFormatWriter> w2;
        if (dos)
            w2 = wav.createWriterFor(dos, juce::AudioFormatWriterOptions {}.withSampleRate(sampleRate).withNumChannels(1).withBitsPerSample(32)
                                              .withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
        if (w2) dw = std::make_unique<juce::AudioFormatWriter::ThreadedWriter>(w2.release(), writeThread, 1 << 19);
    }
    {
        const juce::ScopedLock sl(writerLock);
        ln.writer = std::move(tw);
        ln.diWriter = std::move(dw);
        ln.diBroken = false;
        ln.owed = 0;
        ln.dropped.store(0);
    }
    ln.diPassFile = diFile;
    ln.passFile = file;
    ln.passPunches.clear();
    ln.punchIn = -1;
    // PRINT: AMPSURD's output already lines up with the timeline (the DI is fed ahead by AMPSURD's latency)
    ln.pendingCompensation.store(printTrack.load() == t || isReamping(t) ? 0 : (int) compensationSamples(t));
    ln.passStart.store(std::max<juce::int64>(0, songPos.load() - ln.pendingCompensation.load()));
    ln.passStartPending.store(true);
    ln.passActive.store(true, std::memory_order_release);
}

void PlayerRecorder::startArmedPasses(bool onlyWithMaterial)
{
    for (int t = 0; t < kTracks; ++t)
        if (lanes[(size_t) t].armed.load() && (!onlyWithMaterial || hasMaterial(t)))
            startPass(t);
}

void PlayerRecorder::closePunches()
{
    if (getState() != State::recording && getState() != State::pausedRec) return;
    for (int t = 0; t < kTracks; ++t)
    {
        auto& ln = lanes[(size_t) t];
        if (!ln.rec.exchange(false)) continue;
        const juce::int64 out = songPos.load() - compensationSamples(t);
        ln.passPunches.push_back({ ln.punchIn, out });
        ln.punchIn = -1;
        ln.muteTakeFrom.store(std::numeric_limits<juce::int64>::max());
    }
}

void PlayerRecorder::endPasses(int onlyTrack)
{
    std::array<std::vector<Clip>, kTracks> added;
    bool any = false;
    for (int t = 0; t < kTracks; ++t)
    {
        if (onlyTrack >= 0 && t != onlyTrack) continue;
        auto& ln = lanes[(size_t) t];
        if (!ln.passActive.exchange(false)) continue;
        std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> old, oldDi;
        bool diBroken = false;
        {
            const juce::ScopedLock sl(writerLock); // short: the audio thread only waits for a pointer swap
            old = std::move(ln.writer);
            oldDi = std::move(ln.diWriter);
            diBroken = ln.diBroken;
        }
        old.reset(); // flushes and closes the file, outside the lock
        oldDi.reset();
        if (diBroken) ln.diPassFile.deleteFile(); // incomplete: this pass has no DI (REAMP not possible for it)
        if (const auto d = ln.dropped.exchange(0); d > 0 && onDiskProblem)
            onDiskProblem("The disk could not keep up while recording: " + juce::String((double) d / sampleRate, 2)
                          + " s of " + (t == 0 ? juce::String("the guitar") : juce::String("INPUT 2")) + " were written as silence so the rest stays in time. "
                          "Close programs that use the disk heavily (cloud sync, virus scans) or free some disk space.");

        juce::int64 length = 0;
        if (std::unique_ptr<juce::AudioFormatReader> r { formats.createReaderFor(ln.passFile) })
            length = r->lengthInSamples;
        const juce::int64 fs = ln.passStart.load();
        const auto minLen = (juce::int64) (0.05 * sampleRate);
        for (const auto& [pin, pout] : ln.passPunches)
        {
            Clip c { ln.passFile, fs, length, pin < 0 ? fs : pin, pout };
            c.in = juce::jlimit(fs, fs + length, c.in);
            c.out = juce::jlimit(fs, fs + length, c.out);
            if (c.out - c.in >= minLen) added[(size_t) t].push_back(c);
        }
        ln.passPunches.clear();
        if (added[(size_t) t].empty())
        {
            ln.passFile.deleteFile(); // nothing was punched in: the pass is not needed
            ln.diPassFile.deleteFile();
        }
        else
            any = true;
    }
    if (!any) return;
    pushStep(); // tracks recorded together = one step
    for (int t = 0; t < kTracks; ++t)
        lanes[(size_t) t].clips.insert(lanes[(size_t) t].clips.end(), added[(size_t) t].begin(), added[(size_t) t].end());
    scheduleRender();
}

bool PlayerRecorder::setArmed(int t, bool on)
{
    if (!validTrack(t)) return false;
    const auto st = getState();
    auto& ln = lanes[(size_t) t];
    if (ln.armed.load() == on) return true;
    if (st == State::recording || st == State::pausedRec)
    {
        // while recording (owner 2026-11-12): this track alone punches in (armed) or out (disarmed) right now;
        // the other track goes on. The punched parts become clips when the recording stops (one undo step).
        if (!on)
        {
            ln.armed.store(false);
            if (ln.rec.exchange(false))
            {
                ln.passPunches.push_back({ ln.punchIn, songPos.load() - compensationSamples(t) });
                ln.punchIn = -1;
                ln.muteTakeFrom.store(std::numeric_limits<juce::int64>::max());
            }
            bool anyRec = false;
            for (const auto& l : lanes) anyRec = anyRec || l.rec.load();
            if (!anyRec && st == State::recording) state.store((int) State::playing, std::memory_order_release); // nothing records: playback goes on
            return true;
        }
        ln.armed.store(true);
        liveForRecording(t);
        const bool fresh = !ln.passActive.load();
        startPass(t);
        if (!ln.passActive.load()) return false; // no file could be written
        ln.punchIn = fresh ? -1 : std::max<juce::int64>(0, songPos.load() - compensationSamples(t));
        ln.muteTakeFrom.store(songPos.load());
        ln.rec.store(true);
        return true;
    }
    ln.armed.store(on);
    if (!on)
        endPasses(t); // corrections punched while playing are kept
    else if ((st == State::playing || st == State::pausedPlay) && hasMaterial(t))
        startPass(t); // ready for a punch-in
    return true;
}

void PlayerRecorder::play()
{
    const auto st = getState();
    if (st == State::recording || st == State::playing || busy.load()) return;
    if (st == State::pausedRec) { pause(); return; } // CONTINUE
    if (st == State::stopped) playStartPos = songPos.load();
    positionTransports(songPos.load());
    startArmedPasses(true); // a correction can be punched in at any moment
    playWallPending.store(true);
    state.store((int) State::playing, std::memory_order_release);
}

void PlayerRecorder::pause()
{
    switch (getState())
    {
        case State::playing:
            state.store((int) State::pausedPlay); // the pass keeps its file: CONTINUE goes on seamlessly
            break;
        case State::recording:
            state.store((int) State::pausedRec);
            break;
        case State::pausedPlay:
            positionTransports(songPos.load());
            state.store((int) State::playing);
            break;
        case State::pausedRec:
            positionTransports(songPos.load());
            state.store((int) State::recording);
            break;
        case State::stopped: break;
    }
}

void PlayerRecorder::stop()
{
    countInLeft.store(0);
    if (const int pt = printTrack.exchange(-1); pt >= 0)
    {
        // PRINT stopped early: nothing is kept (the pass has no punch), the track as it was
        lanes[(size_t) pt].passPunches.clear();
        for (int k = 0; k < kTracks; ++k) lanes[(size_t) k].armed.store(printArmed[(size_t) k]);
    }
    closePunches();
    state.store((int) State::stopped, std::memory_order_release);
    endPasses();
    songPos.store(playStartPos);
    positionTransports(playStartPos);
}

void PlayerRecorder::toStart()
{
    setPositionSeconds(0.0);
    playStartPos = 0;
}

void PlayerRecorder::setPositionSeconds(double seconds)
{
    const auto st = getState();
    if (st == State::recording || st == State::pausedRec) return;
    const auto pos = std::max<juce::int64>(0, (juce::int64) std::llround(seconds * sampleRate));
    if (st == State::pausedPlay) endPasses(); // the pass file would no longer match the timeline
    if (st == State::stopped) playStartPos = pos;
    songPos.store(pos);
    positionTransports(pos);
    if (st == State::playing)
    {
        endPasses();
        startArmedPasses(true);
    }
}

double PlayerRecorder::getCompensationMs(int track) const
{
    // INPUT 2 does not pass through AMPSURD: its own latency is not part of it (TWO PLAYERS: player 2 does)
    const int dev = deviceLatency ? deviceLatency() : 0;
    const double samples = (track == 0 || twoPlayers.load() ? lastAmpsurdLatency.load() : 0) + dev + limiter.getLatencySamples();
    return samples * 1000.0 / sampleRate + offsetMs.load();
}

void PlayerRecorder::record()
{
    if (busy.load()) return;
    switch (getState())
    {
        case State::recording: // second press: punch out, playback continues
            closePunches();
            state.store((int) State::playing, std::memory_order_release);
            return;
        case State::pausedRec:
            return;
        case State::playing:
            startArmedPasses(false);
            break;
        case State::pausedPlay:
            positionTransports(songPos.load());
            startArmedPasses(false);
            break;
        case State::stopped:
            playStartPos = songPos.load();
            clkResetPending.store(true); // a new take: its clocks are measured from here
            positionTransports(songPos.load());
            startArmedPasses(false);
            if (countInBars.load() > 0) // the count-in ends exactly on the beat grid at the start position
            {
                // in the tempo / meter of the bar where recording starts, on that bar's grid
                const auto map = tempoMap();
                const auto& seg = map.segment(map.segmentAtSample((double) songPos.load()));
                countInMap = ampsurd::drums::TempoMap::single(seg.grid, seg.start);
                countInEnd = songPos.load();
                clickSynth.restartGrid();
                countInLeft.store((juce::int64) std::llround(seg.samplesPerBar() * countInBars.load()), std::memory_order_release);
            }
            break;
    }
    bool any = false;
    for (int t = 0; t < kTracks; ++t)
    {
        auto& ln = lanes[(size_t) t];
        if (!ln.armed.load()) continue;
        liveForRecording(t);
        if (!ln.passActive.load()) continue;
        const bool firstTake = ln.clips.empty() && !ln.takeReady.load();
        ln.punchIn = firstTake ? -1 : std::max<juce::int64>(0, songPos.load() - compensationSamples(t));
        ln.muteTakeFrom.store(songPos.load());
        ln.rec.store(true);
        any = true;
    }
    if (!any) { countInLeft.store(0); return; } // nothing armed (or no file could be written)
    state.store((int) State::recording, std::memory_order_release);
}

// ---------------------------------------------------------------------------------------------
// Clips -> composite take
// ---------------------------------------------------------------------------------------------
PlayerRecorder::Snapshot PlayerRecorder::snapshot() const
{
    Snapshot s { backingReady.load() ? backingFile : juce::File(), backingGainDb.load(), {}, takeVideo, videoFrame0Timeline, takeScreen, videoCuts, videoAngles, videoUses, clipsTimeline, drums };
    for (int t = 0; t < kTracks; ++t) s.clips[(size_t) t] = lanes[(size_t) t].clips;
    return s;
}

void PlayerRecorder::pushStep()
{
    undoSnaps.push_back(snapshot());
    if (undoSnaps.size() > 100) undoSnaps.erase(undoSnaps.begin());
    redoSnaps.clear();
    if (onNewStep) onNewStep();
}

void PlayerRecorder::restore(const Snapshot& s)
{
    stop();
    const juce::File cur = backingReady.load() ? backingFile : juce::File();
    if (s.backing != cur)
    {
        if (s.backing.existsAsFile()) loadBacking(s.backing);
        else removeBacking();
    }
    backingGainDb.store(s.backingGainDb);
    for (int t = 0; t < kTracks; ++t) lanes[(size_t) t].clips = s.clips[(size_t) t];
    takeVideo = s.video;
    videoFrame0Timeline = s.videoFrame0;
    takeScreen = s.screen;
    videoCuts = s.cuts;
    videoAngles = s.angles;
    videoUses = s.uses;
    clipsTimeline = s.clipsTimeline;
    if (s.drums != drums) { drums = s.drums; publishDrums(); }
    scheduleRender();
}

// ---------------------------------------------------------------------------------------------
// DRUMS
// ---------------------------------------------------------------------------------------------
void PlayerRecorder::publishDrums()
{
    auto next = std::make_shared<const ampsurd::drums::Song>(drums);
    {
        const juce::SpinLock::ScopedLockType l(drumsLock);
        if (drumsLive != nullptr) drumsOld.push_back(drumsLive);
        drumsLive = std::move(next);
    }
    // copies nobody plays any more (the audio thread only takes drumsLive, so their count cannot go up again)
    drumsOld.erase(std::remove_if(drumsOld.begin(), drumsOld.end(), [](const auto& x) { return x.use_count() == 1; }), drumsOld.end());
}

void PlayerRecorder::setDrums(const ampsurd::drums::Song& s, bool undoStep)
{
    if (s == drums) return;
    if (undoStep) pushStep();
    drums = s;
    publishDrums();
}

ampsurd::drums::Grid PlayerRecorder::drumGrid() const
{
    ampsurd::drums::Grid g;
    g.sampleRate = sampleRate;
    g.bpm = clickBpm.load(std::memory_order_relaxed);
    g.beats = clickBeats.load(std::memory_order_relaxed);
    g.compound = clickCompound.load(std::memory_order_relaxed);
    return g;
}

double PlayerRecorder::getDrumsLengthSeconds() const
{
    const int last = drums.lastSoundingBar();
    return last < 0 ? 0.0 : tempoMap().barStart(last + 1) / sampleRate;
}

ampsurd::drums::TempoMap PlayerRecorder::tempoMap() const { return { drumGrid(), drums.tempo }; }

void PlayerRecorder::setTempoChanges(std::vector<ampsurd::drums::TempoChange> v, bool undoStep)
{
    auto s = drums;
    s.tempo = ampsurd::drums::normalisedTempo(std::move(v));
    setDrums(s, undoStep);
}

void PlayerRecorder::updateTempoAudio() noexcept
{
    const auto g = drumGrid();
    const double key[4] { g.sampleRate, g.bpm, (double) g.beats, g.compound ? 1.0 : 0.0 };
    if (tempoAudioSong == drumsAudio.get() && std::equal(key, key + 4, tempoAudioKey, [](double a, double b) { return juce::exactlyEqual(a, b); }))
        return;
    static const std::vector<ampsurd::drums::TempoChange> none;
    tempoAudio.build(g, drumsAudio != nullptr ? drumsAudio->tempo : none);
    tempoAudioSong = drumsAudio.get();
    std::copy(key, key + 4, tempoAudioKey);
}

void PlayerRecorder::setClipsTimeline(const ampsurd::arrange::Arrangement& a, bool undoStep)
{
    if (a == clipsTimeline) return;
    if (undoStep) pushStep();
    clipsTimeline = a;
}

bool PlayerRecorder::nextUndoIsBounce() const
{
    if (undoSnaps.empty()) return false;
    return undoSnaps.back().backing != (backingReady.load() ? backingFile : juce::File());
}

juce::String PlayerRecorder::loadBackingAsStep(const juce::File& f)
{
    const auto before = snapshot();
    const auto err = loadBacking(f);
    if (err.isEmpty())
    {
        undoSnaps.push_back(before);
        redoSnaps.clear();
        if (onNewStep) onNewStep();
    }
    return err;
}

void PlayerRecorder::deleteBacking()
{
    if (!backingReady.load()) return;
    pushStep();
    removeBacking();
}

void PlayerRecorder::commitClips(int t, std::vector<Clip> next)
{
    pushStep();
    lanes[(size_t) t].clips = std::move(next);
    scheduleRender();
}

void PlayerRecorder::setClipEdges(int index, juce::int64 in, juce::int64 out, int t)
{
    if (!validTrack(t)) return;
    const auto& clips = lanes[(size_t) t].clips;
    if (index < 0 || index >= (int) clips.size()) return;
    auto next = clips;
    auto& c = next[(size_t) index];
    const auto minLen = (juce::int64) (0.05 * sampleRate);
    c.in = juce::jlimit(c.fileStart, c.fileEnd() - minLen, in);
    c.out = juce::jlimit(c.in + minLen, c.fileEnd(), out);
    if (c.in == clips[(size_t) index].in && c.out == clips[(size_t) index].out) return;
    commitClips(t, std::move(next));
}

void PlayerRecorder::removeClip(int index, int t)
{
    if (!validTrack(t)) return;
    const auto& clips = lanes[(size_t) t].clips;
    if (index < 0 || index >= (int) clips.size()) return;
    auto next = clips;
    next.erase(next.begin() + index);
    commitClips(t, std::move(next));
}

bool PlayerRecorder::undo()
{
    if (getState() == State::recording || getState() == State::pausedRec || undoSnaps.empty()) return false;
    redoSnaps.push_back(snapshot());
    const auto s = std::move(undoSnaps.back());
    undoSnaps.pop_back();
    restore(s);
    return true;
}

bool PlayerRecorder::redo()
{
    if (getState() == State::recording || getState() == State::pausedRec || redoSnaps.empty()) return false;
    undoSnaps.push_back(snapshot());
    const auto s = std::move(redoSnaps.back());
    redoSnaps.pop_back();
    restore(s);
    return true;
}

double PlayerRecorder::measuredClockRate(juce::String* why) const
{
    return clockRateFrom((double) clkSamples.load() / sampleRate, clkHostMs.load() / 1000.0, why);
}

double PlayerRecorder::clockRateFrom(double audio, double secs, juce::String* why)
{
    if (!(secs >= 60.0)) { if (why) *why = "under a minute - not needed"; return 1.0; }
    const double r = audio / secs;
    if (!(std::abs(r - 1.0) < 5.0e-4)) // more than 500 ppm: not a clock difference (the device stalled ...) - left as it is
    {
        if (why) *why = juce::String((r - 1.0) * 1.0e6, 0) + " ppm - too far off to be the clocks, not corrected";
        return 1.0;
    }
    if (why) *why = juce::String((r - 1.0) * 1.0e6, 1) + " ppm over " + juce::String(secs / 60.0, 1) + " min ("
                    + juce::String((r - 1.0) * secs * 1000.0, 0) + " ms by the end)";
    return r;
}

void PlayerRecorder::attachVideo(const juce::File& videoFile, juce::int64 firstFrameEpochMs)
{
    // the sound the performer played to at wall time W is heard (and lined up) at timeline position
    // passWallPos + (W - passWallMs - output latency) * sr; output latency ~ half the device latency + limiter
    const int dev = deviceLatency ? deviceLatency() : 0;
    const double outMs = (0.5 * dev + limiter.getLatencySamples()) * 1000.0 / sampleRate;
    videoFrame0Timeline = (double) passWallPos.load() + ((double) (firstFrameEpochMs - passWallMs.load()) - outMs) * sampleRate / 1000.0;
    takeVideo = videoFile;
    takeScreen = {}; // a new take: its screen recording (if any) is attached after this
    videoCuts.clear();
    videoAngles.clear();
    videoUses.clear();
}

int PlayerRecorder::addVideoAngle(const ampsurd::video::Angle& a, const std::vector<ampsurd::video::Use>& uses, bool undoStep)
{
    if (undoStep) pushStep();
    videoAngles.push_back(a);
    const int index = (int) videoAngles.size() - 1;
    for (auto u : uses)
    {
        u.angle = index;
        videoUses = ampsurd::video::addUse(videoUses, u);
    }
    return index;
}

void PlayerRecorder::setVideoPictures(std::vector<ampsurd::video::Angle> angles, std::vector<ampsurd::video::Use> uses)
{
    if (angles == videoAngles && uses == videoUses) return;
    pushStep();
    videoAngles = std::move(angles);
    videoUses = std::move(uses);
}

double PlayerRecorder::cameraTimeOfWallClock(juce::int64 epochMs) const
{
    const int dev = deviceLatency ? deviceLatency() : 0;
    const double outMs = (0.5 * dev + limiter.getLatencySamples()) * 1000.0 / sampleRate;
    const double pos = (double) playWallPos.load() + ((double) (epochMs - playWallMs.load()) - outMs) * sampleRate / 1000.0;
    return videoAudioLeadSeconds((juce::int64) 0) + pos / sampleRate;
}

void PlayerRecorder::setVideoCuts(std::vector<ampsurd::video::Cut> cuts)
{
    cuts = ampsurd::video::normalise(std::move(cuts));
    if (cuts == videoCuts) return;
    pushStep();
    videoCuts = std::move(cuts);
}

void PlayerRecorder::clearTake(int track)
{
    const auto st = getState();
    if (st == State::recording || st == State::pausedRec) return;
    bool changed = false;
    for (int t = 0; t < kTracks; ++t)
        if ((track < 0 || t == track) && !lanes[(size_t) t].clips.empty()) changed = true;
    if (changed) pushStep(); // UNDO brings the track (and its video) back
    for (int t = 0; t < kTracks; ++t)
        if (track < 0 || t == track) lanes[(size_t) t].clips.clear();
    bool left = false;
    for (auto& l : lanes) left = left || !l.clips.empty();
    if (!left) { takeVideo = juce::File(); takeScreen = {}; videoCuts.clear(); videoAngles.clear(); videoUses.clear(); } // the video goes with the last track
    scheduleRender();
}

void PlayerRecorder::scheduleRender()
{
    const int gen = ++renderGeneration;
    std::array<std::vector<Clip>, kTracks> lists;
    std::array<bool, kTracks> todo {};
    bool any = false;
    for (int t = 0; t < kTracks; ++t)
    {
        lists[(size_t) t] = lanes[(size_t) t].clips;
        todo[(size_t) t] = !(lists[(size_t) t] == lanes[(size_t) t].renderedClips);
        any = any || todo[(size_t) t];
    }
    if (!any) { adoptedGeneration.store(gen); renderError = {}; return; } // e.g. UNDO back to what is playing
    auto aliveFlag = alive;
    renderJobs.addJob([this, gen, lists, todo, aliveFlag] {
        std::array<juce::File, kTracks> files, diFiles;
        std::array<juce::int64, kTracks> starts {}, diStarts {};
        std::array<juce::String, kTracks> errs, diErrs;
        for (int t = 0; t < kTracks; ++t)
            if (todo[(size_t) t])
            {
                errs[(size_t) t] = aliveFlag->load() && gen == renderGeneration.load()
                                       ? renderComposite(t, lists[(size_t) t], files[(size_t) t], starts[(size_t) t]) : juce::String("skipped");
                diErrs[(size_t) t] = errs[(size_t) t].isEmpty() && aliveFlag->load() && gen == renderGeneration.load()
                                         ? renderComposite(t, lists[(size_t) t], diFiles[(size_t) t], diStarts[(size_t) t], true) : juce::String("nodi");
            }
        juce::MessageManager::callAsync([this, gen, lists, todo, files, starts, errs, diFiles, diStarts, diErrs, aliveFlag] {
            if (!aliveFlag->load()) return;
            if (gen == renderGeneration.load()) // a newer edit replaces this result
            {
                renderError = {};
                for (int t = 0; t < kTracks; ++t)
                {
                    if (!todo[(size_t) t]) continue;
                    const auto& err = errs[(size_t) t];
                    if (err.isEmpty()) adoptComposite(t, files[(size_t) t], starts[(size_t) t]);
                    else if (err == "empty") adoptComposite(t, {}, 0);
                    if (err.isEmpty() || err == "empty")
                        adoptDi(t, diErrs[(size_t) t].isEmpty() ? diFiles[(size_t) t] : juce::File(), diStarts[(size_t) t]);
                    if (err.isEmpty() || err == "empty") lanes[(size_t) t].renderedClips = lists[(size_t) t];
                    else if (renderError.isEmpty()) renderError = err;
                }
                adoptedGeneration.store(gen);
            }
            else
            {
                for (auto& f : files) f.deleteFile();
                for (auto& f : diFiles) f.deleteFile();
            }
        });
    });
}

juce::String PlayerRecorder::renderNow()
{
    // blocking version (tests, no message loop): renders the current clips here; pending background
    // renders see a newer generation and are dropped
    ++renderGeneration;
    renderJobs.removeAllJobs(false, 10000);
    juce::String result;
    for (int t = 0; t < kTracks; ++t)
    {
        auto& l = lanes[(size_t) t];
        if (l.clips == l.renderedClips && (l.takeReady.load() || l.clips.empty())) continue;
        juce::File f;
        juce::int64 start = 0;
        const auto err = renderComposite(t, l.clips, f, start);
        if (err.isEmpty()) adoptComposite(t, f, start);
        else if (err == "empty") adoptComposite(t, {}, 0);
        if (err.isEmpty() || err == "empty")
        {
            juce::File df;
            juce::int64 ds = 0;
            const auto e2 = err.isEmpty() ? renderComposite(t, l.clips, df, ds, true) : juce::String("nodi");
            adoptDi(t, e2.isEmpty() ? df : juce::File(), ds);
        }
        if (err.isEmpty() || err == "empty") l.renderedClips = l.clips;
        else if (result.isEmpty()) result = err;
    }
    renderError = result;
    adoptedGeneration.store(renderGeneration.load());
    return result;
}

void PlayerRecorder::adoptComposite(int t, const juce::File& f, juce::int64 start)
{
    auto& l = lanes[(size_t) t];
    const auto old = l.takeFile;
    const bool oldIsComposite = old.getFileName().startsWith("Track ") || old.getFileName().startsWith("Input 2 track ");
    l.takeFile = f;
    l.takeStart.store(start);
    if (f.existsAsFile())
    {
        loadTakeForPlayback(t);
        l.takeThumb->setSource(new juce::FileInputSource(f));
    }
    else
    {
        l.takeReady.store(false);
        swapTrack(l.take, nullptr);
        l.takeLength.store(0);
        l.takeThumb->clear();
    }
    if (oldIsComposite && old != f) old.deleteFile(); // composites are rebuilt from the clips at any time
}

void PlayerRecorder::adoptDi(int t, const juce::File& f, juce::int64 start)
{
    auto& l = lanes[(size_t) t];
    const auto old = l.diFile;
    l.diFile = f;
    l.diStart.store(start);
    if (f.existsAsFile()) loadDiForPlayback(t);
    else
    {
        l.diReady.store(false);
        swapTrack(l.diTake, nullptr);
    }
    if (old.existsAsFile() && old != f && (old.getFileName().startsWith("Track ") || old.getFileName().startsWith("Input 2 track ")))
        old.deleteFile(); // (DI composites are rebuilt from the clips)
}

void PlayerRecorder::loadDiForPlayback(int t)
{
    auto& l = lanes[(size_t) t];
    l.diReady.store(false);
    swapTrack(l.diTake, nullptr);
    juce::String err;
    juce::int64 len = 0;
    auto tr = makeTrack(l.diFile, err, len);
    if (!tr) return;
    swapTrack(l.diTake, std::move(tr));
    seekDi(t, songPos.load());
    l.diReady.store(true);
}

void PlayerRecorder::seekDi(int t, juce::int64 pos)
{
    auto& l = lanes[(size_t) t];
    if (!l.diTake) return;
    // REAMP: AMPSURD's output comes its latency after its input - the DI is fed that much ahead
    const juce::int64 lat = lastAmpsurdLatency.load();
    l.diSeekLatency = lat;
    seek(*l.diTake, std::max<juce::int64>(0, pos + lat - l.diStart.load()));
}

void PlayerRecorder::setReamp(int t, bool on)
{
    if (!validTrack(t)) return;
    auto& l = lanes[(size_t) t];
    l.reamp.store(on);
    seekDi(t, songPos.load());
}

void PlayerRecorder::liveForRecording(int t)
{
    // owner 2027-01-01: REC over a part (e.g. silence over noise) with REAMP on recorded the reamped DI - the
    // original part again. REC records what is played now: REAMP goes off for this track (PRINT is the way to
    // record the reamped sound). A pass started while reamping had no latency compensation: a new one starts.
    auto& l = lanes[(size_t) t];
    if (printTrack.load() == t || !l.reamp.exchange(false)) return;
    if (l.passActive.load() && l.passPunches.empty() && l.pendingCompensation.load() != (int) compensationSamples(t))
    {
        endPasses(t);
        startPass(t);
    }
    reampChangedByRec.store(true);
}

bool PlayerRecorder::readReamp(int t, float* dst, int n, bool offline) noexcept
{
    if (!validTrack(t) || n > maxBlock) return false;
    auto& l = lanes[(size_t) t];
    const auto st = getState();
    if (!(st == State::playing || st == State::recording) || countInLeft.load(std::memory_order_relaxed) > 0) return false;
    if (!l.reamp.load(std::memory_order_relaxed) || !l.diReady.load(std::memory_order_relaxed)) return false;
    const juce::CriticalSection::ScopedTryLockType tl(trackLock);
    if (!tl.isLocked() || !l.diTake) { std::fill(dst, dst + n, 0.0f); return true; } // (a swap right now: one block of silence)
    const juce::int64 pos = songPos.load(std::memory_order_relaxed) + (juce::int64) lastAmpsurdLatency.load(std::memory_order_relaxed);
    const int off = (int) juce::jlimit<juce::int64>(0, n, l.diStart.load() - pos);
    std::fill(dst, dst + off, 0.0f);
    if (off < n)
    {
        readTrack(*l.diTake, bufD, n - off, offline);
        const float* a = bufD.getReadPointer(0);
        std::copy(a, a + (n - off), dst + off);
    }
    return true;
}

juce::String PlayerRecorder::print(int t)
{
    if (!validTrack(t) || !hasDi(t)) return "This track has no DI (takes recorded before 0.9.50 have none).";
    if (getState() != State::stopped || busy.load()) return "Stop first.";
    auto& l = lanes[(size_t) t];
    printIn = l.diStart.load();
    printOut = l.takeStart.load() + l.takeLength.load();
    if (printOut <= printIn) return "The track is empty.";
    for (int k = 0; k < kTracks; ++k)
    {
        printArmed[(size_t) k] = lanes[(size_t) k].armed.load(); // ARM as it was comes back afterwards
        if (k != t) lanes[(size_t) k].armed.store(false);       // only this track is recorded
    }
    l.reamp.store(true);
    printTrack.store(t);
    // from 2 s before the track: AMPSURD's amps, gate and effects settle first
    const auto from = std::max<juce::int64>(0, printIn - (juce::int64) (2.0 * sampleRate));
    songPos.store(from);
    playStartPos = from;
    positionTransports(from);
    seekDi(t, from);
    l.armed.store(true);
    startPass(t);
    if (!l.passActive.load())
    {
        printTrack.store(-1);
        for (int k = 0; k < kTracks; ++k) lanes[(size_t) k].armed.store(printArmed[(size_t) k]);
        return "The take could not be written (disk?).";
    }
    l.punchIn = printIn;
    playWallPending.store(true);
    state.store((int) State::playing, std::memory_order_release);
    return {};
}

double PlayerRecorder::getPrintProgress() const
{
    if (!isPrinting() || printOut <= printIn) return 0.0;
    return juce::jlimit(0.0, 1.0, (double) (songPos.load() - printIn) / (double) (printOut - printIn));
}

juce::String PlayerRecorder::renderComposite(int track, const std::vector<Clip>& list, juce::File& result, juce::int64& start, bool di)
{
    if (list.empty()) return "empty";
    const auto X = (juce::int64) std::lround(kCrossfadeSeconds * sampleRate);
    struct Fades { juce::int64 a0, a1, b0, b1; };
    std::vector<Fades> fades;
    juce::int64 t0 = std::numeric_limits<juce::int64>::max(), t1 = 0;
    for (const auto& c : list)
    {
        Fades f {};
        // centred on the edge when the recording extends beyond it, otherwise just inside
        if (c.in - X / 2 >= c.fileStart) { f.a0 = c.in - X / 2; f.a1 = f.a0 + X; }
        else { f.a0 = c.in; f.a1 = c.in + X; }
        if (c.out + X / 2 <= c.fileEnd()) { f.b1 = c.out + X / 2; f.b0 = f.b1 - X; }
        else { f.b1 = c.out; f.b0 = c.out - X; }
        f.b0 = std::max(f.b0, f.a1);
        fades.push_back(f);
        t0 = std::min(t0, f.a0);
        t1 = std::max(t1, f.b1);
    }
    t0 = std::max<juce::int64>(0, t0);

    struct Source { std::unique_ptr<SessionStream> s; juce::int64 next; };
    std::vector<Source> src;
    for (const auto& c : list)
    {
        // the DI: the same clips, the same fades, from each pass's DI file (a take recorded before 0.9.50: none)
        const auto file = di ? diFileFor(c.file) : c.file;
        if (di && !file.existsAsFile()) return "nodi";
        auto st = std::make_unique<SessionStream>(formats, file, sampleRate);
        if (!st->ok()) return di ? juce::String("nodi") : "A recording is missing: " + c.file.getFileName();
        src.push_back({ std::move(st), c.fileStart });
    }

    const auto folder = getRecordingsFolder().getChildFile("Takes");
    folder.createDirectory();
    result = folder.getNonexistentChildFile((track == 0 ? "Track " : "Input 2 track ") + timestamp() + " " + juce::String(renderGeneration.load())
                                                + (di ? " DI" : ""), ".wav");
    std::unique_ptr<juce::OutputStream> os = result.createOutputStream();
    if (!os) return "Cannot write " + result.getFullPathName();
    juce::WavAudioFormat wav;
    auto w = wav.createWriterFor(os, juce::AudioFormatWriterOptions {}.withSampleRate(sampleRate).withNumChannels(di ? 1 : 2).withBitsPerSample(32)
                                         .withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    if (!w) return "Cannot write the track.";

    const int chunk = 32768;
    std::vector<float> accL(chunk), accR(chunk), xl(chunk), xr(chunk), skipBuf(chunk);
    const double halfPi = juce::MathConstants<double>::halfPi;
    for (juce::int64 pos = t0; pos < t1; pos += chunk)
    {
        if (!alive->load()) return "Cancelled.";
        const int n = (int) std::min<juce::int64>(chunk, t1 - pos);
        std::fill(accL.begin(), accL.begin() + n, 0.0f);
        std::fill(accR.begin(), accR.begin() + n, 0.0f);
        for (size_t k = 0; k < list.size(); ++k)
        {
            const auto& f = fades[k];
            const juce::int64 from = std::max(pos, f.a0), to = std::min(pos + n, f.b1);
            if (from >= to) continue;
            auto& sk = src[k];
            while (sk.next < from) // skip forward in the file (sequential reading)
            {
                const int m = (int) std::min<juce::int64>(chunk, from - sk.next);
                sk.s->read(skipBuf.data(), skipBuf.data(), m);
                sk.next += m;
            }
            const int m = (int) (to - from);
            sk.s->read(xl.data(), xr.data(), m);
            sk.next += m;
            for (int i = 0; i < m; ++i)
            {
                const juce::int64 t = from + i;
                double wgt = 1.0;
                if (t < f.a1) wgt = (double) (t - f.a0 + 0.5) / (double) (f.a1 - f.a0);
                else if (t >= f.b0) wgt = (double) (f.b1 - t - 0.5) / (double) (f.b1 - f.b0);
                wgt = juce::jlimit(0.0, 1.0, wgt);
                const auto gIn = (float) std::sin(wgt * halfPi), gOut = (float) std::cos(wgt * halfPi); // equal power
                const size_t o = (size_t) (t - pos);
                accL[o] = accL[o] * gOut + xl[(size_t) i] * gIn;
                accR[o] = accR[o] * gOut + xr[(size_t) i] * gIn;
            }
        }
        const float* p[2] = { accL.data(), accR.data() };
        if (!w->writeFromFloatArrays(p, di ? 1 : 2, n)) return "Writing failed (disk full?)";
    }
    w.reset();
    start = t0;
    return {};
}

void PlayerRecorder::loadTakeForPlayback(int t)
{
    auto& l = lanes[(size_t) t];
    l.takeReady.store(false);
    swapTrack(l.take, nullptr);
    juce::String err;
    juce::int64 len = 0;
    auto tr = makeTrack(l.takeFile, err, len);
    if (!tr) { l.takeLength.store(0); return; }
    seek(*tr, std::max<juce::int64>(0, songPos.load() - l.takeStart.load()));
    l.takeLength.store(len);
    swapTrack(l.take, std::move(tr));
    l.takeReady.store(true);
}

void PlayerRecorder::poll()
{
    if (loopJumpPending.load()) loopJumper.handleUpdateNowIfNeeded(); // REPEAT's jump, if the message loop is slow
    // PRINT: the whole track went through the current sound - it becomes the take (one undo step)
    if (const int pt = printTrack.load(); pt >= 0 && getState() == State::playing && songPos.load() >= printOut + (juce::int64) (0.05 * sampleRate))
    {
        auto& l = lanes[(size_t) pt];
        printTrack.store(-1);
        l.passPunches.push_back({ printIn, printOut });
        l.reamp.store(false); // the new take is heard
        state.store((int) State::stopped, std::memory_order_release);
        endPasses();
        for (int k = 0; k < kTracks; ++k) lanes[(size_t) k].armed.store(printArmed[(size_t) k]);
        songPos.store(playStartPos);
        positionTransports(playStartPos);
        if (onPrinted) onPrinted(pt);
    }
    // REAMP: AMPSURD's latency changed (an amp loaded, PITCH): the DI is positioned again
    for (int t = 0; t < kTracks; ++t)
        if (lanes[(size_t) t].diTake && lanes[(size_t) t].reamp.load() && lanes[(size_t) t].diSeekLatency != (juce::int64) lastAmpsurdLatency.load())
            seekDi(t, songPos.load());
    const auto st = getState();
    bool passing = false;
    for (auto& l : lanes) passing = passing || l.passActive.load();
    if (st == State::playing && !passing && songPos.load() >= (juce::int64) (getLengthSeconds() * sampleRate) + (juce::int64) (0.2 * sampleRate))
        stop(); // end of the material (playback only; while a pass is recorded you can play on)
    if (st == State::playing && passing && songPos.load() >= (juce::int64) (getLengthSeconds() * sampleRate) + (juce::int64) (2.0 * sampleRate))
        stop();
}

double PlayerRecorder::getPositionSeconds() const { return (double) songPos.load() / sampleRate; }
double PlayerRecorder::getBackingLengthSeconds() const { return backingReady.load() ? (double) backingLength.load() / sampleRate : 0.0; }
double PlayerRecorder::getTakeLengthSeconds(int t) const
{
    const auto& l = lanes[(size_t) t];
    return l.takeReady.load() ? (double) l.takeLength.load() / sampleRate : 0.0;
}
double PlayerRecorder::getLengthSeconds() const
{
    double t = 0.0;
    for (auto& l : lanes)
        if (l.takeReady.load()) t = std::max(t, (double) (l.takeStart.load() + l.takeLength.load()) / sampleRate);
    const auto st = getState();
    if (st == State::recording || st == State::pausedRec)
        t = std::max(t, getPositionSeconds());
    return std::max(std::max(getBackingLengthSeconds(), getDrumsLengthSeconds()), t);
}

// ---------------------------------------------------------------------------------------------
// Rendering: the mix as heard (backing x vol + take x vol, limited), at the session rate
// ---------------------------------------------------------------------------------------------
namespace
{
struct MixSpec
{
    bool backing = false;
    juce::File backingFile;
    double backingGain = 1.0, backingBalL = 1.0, backingBalR = 1.0;
    struct Take { bool on = false; juce::File file; double gain = 1.0; juce::int64 start = 0; };
    std::array<Take, PlayerRecorder::kTracks> takes;
    juce::int64 start = 0, end = 0;
    bool click = false;                 // the CLICK track is part of the file (owner 2026-12-14)
    std::shared_ptr<const ampsurd::drums::Song> drums; // the DRUMS track is part of the file (null: not)
    std::shared_ptr<const ampsurd::drums::Kit> kit;
    std::shared_ptr<const ampsurd::drums::TempoMap> tempo; // the song's tempo map (clicks + drums)
    PlayerRecorder::ClickParams clickParams;
};

// renders [start, end) of the timeline in chunks; sink(L, R, n) gets the limited result
juce::String renderTimeline(juce::AudioFormatManager& fm, const MixSpec& m, double sr,
                            const std::function<void(const float*, const float*, int)>& sink, std::atomic<float>& progress,
                            const std::shared_ptr<std::atomic<bool>>& alive)
{
    std::unique_ptr<SessionStream> back;
    std::array<std::unique_ptr<SessionStream>, PlayerRecorder::kTracks> takes;
    if (m.backing) { back = std::make_unique<SessionStream>(fm, m.backingFile, sr); if (!back->ok()) return "The backing track cannot be read."; }
    for (size_t t = 0; t < takes.size(); ++t)
        if (m.takes[t].on)
        {
            takes[t] = std::make_unique<SessionStream>(fm, m.takes[t].file, sr);
            if (!takes[t]->ok()) return "The recording cannot be read.";
        }

    ampsurd::SafetyLimiter lim;
    lim.prepare(sr);
    const int la = lim.getLatencySamples();
    const int chunk = 8192;
    std::vector<float> bl(chunk), br(chunk), tl(chunk), tr(chunk);
    std::vector<double> L(chunk), R(chunk);
    std::vector<float> oL(chunk), oR(chunk);
    juce::int64 pos = m.start, dropped = 0;
    const juce::int64 total = m.end - m.start + la;
    PlayerRecorder::ClickSynth clicks;
    std::vector<double> cl(chunk);
    ampsurd::drums::Sequencer drumSeq;
    juce::int64 done = 0;
    // the backing starts at 0 on the timeline: a render from later on (a video's part) reads it from there
    if (back && m.start > 0) back->seek(m.start, sr);
    std::array<juce::int64, PlayerRecorder::kTracks> consumed {}; // samples of each take read so far
    while (done < total)
    {
        if (!alive->load()) return "Cancelled.";
        const int n = (int) std::min<juce::int64>(chunk, total - done);
        std::fill(L.begin(), L.begin() + n, 0.0);
        std::fill(R.begin(), R.begin() + n, 0.0);
        if (back)
        {
            back->read(bl.data(), br.data(), n);
            for (int i = 0; i < n; ++i)
            {
                L[(size_t) i] += m.backingGain * m.backingBalL * bl[(size_t) i];
                R[(size_t) i] += m.backingGain * m.backingBalR * br[(size_t) i];
            }
        }
        for (size_t t = 0; t < takes.size(); ++t)
        {
            if (!takes[t]) continue;
            const auto& tk = m.takes[t];
            // a take that begins before `start` (the export starts at the earliest take): skip its beginning
            while (consumed[t] < pos - tk.start)
            {
                const int k = (int) std::min<juce::int64>(chunk, pos - tk.start - consumed[t]);
                takes[t]->read(tl.data(), tr.data(), k);
                consumed[t] += k;
            }
            // the take begins at its start on the timeline
            const int off = (int) juce::jlimit<juce::int64>(0, n, tk.start - pos);
            if (off < n)
            {
                takes[t]->read(tl.data(), tr.data(), n - off);
                consumed[t] += n - off;
                for (int i = 0; i < n - off; ++i)
                {
                    L[(size_t) (off + i)] += tk.gain * tl[(size_t) i];
                    R[(size_t) (off + i)] += tk.gain * tr[(size_t) i];
                }
            }
        }
        if (m.drums != nullptr && m.kit != nullptr) drumSeq.render(*m.drums, *m.kit, *m.tempo, L.data(), R.data(), n, pos);
        lim.process(L.data(), R.data(), n);
        if (m.click)
        {
            // as heard: the clicks after the limiter, into the headroom the music leaves; the limiter's output is
            // `la` samples late, so the clicks are made for the timeline position la samples back
            std::fill(cl.begin(), cl.begin() + n, 0.0);
            clicks.render(cl.data(), n, (double) (pos - la), m.clickParams, *m.tempo, nullptr);
            PlayerRecorder::mixClickInto(L.data(), R.data(), cl.data(), n);
        }
        // drop the limiter's look-ahead at the beginning, so the result starts exactly at `start`
        const int skip = (int) std::min<juce::int64>(la - dropped, n);
        dropped += skip;
        for (int i = skip; i < n; ++i) { oL[(size_t) (i - skip)] = (float) L[(size_t) i]; oR[(size_t) (i - skip)] = (float) R[(size_t) i]; }
        if (n - skip > 0) sink(oL.data(), oR.data(), n - skip);
        pos += n;
        done += n;
        progress.store((float) done / (float) std::max<juce::int64>(1, total));
    }
    return {};
}
} // namespace

juce::Range<juce::int64> PlayerRecorder::videoMixWindow(double videoSeconds) const
{
    if (!(videoSeconds > 0.0)) return {};
    // 2 s either side: the start settles (limiter, resampler, drum notes that began before) before the picture begins
    const double from = videoFrame0Timeline - 2.0 * sampleRate - (double) videoOffsetMs.load() * sampleRate / 1000.0;
    return { (juce::int64) std::max(0.0, std::floor(from)), (juce::int64) std::ceil(videoFrame0Timeline + (videoSeconds + 2.0) * sampleRate) };
}

juce::String PlayerRecorder::renderMix(bool withBacking, juce::AudioBuffer<float>& out, int& startOffset, juce::Range<juce::int64> window)
{
    const bool withClick = true, withDrums = true;
    MixSpec m;
    m.backing = withBacking && backingReady.load();
    m.backingFile = backingFile;
    m.backingGain = juce::Decibels::decibelsToGain((double) backingGainDb.load(), -100.0);
    std::tie(m.backingBalL, m.backingBalR) = balanceGains(backingPan.load());
    juce::int64 firstTake = std::numeric_limits<juce::int64>::max(), takeEnd = 0;
    for (int t = 0; t < kTracks; ++t)
    {
        auto& l = lanes[(size_t) t];
        auto& tk = m.takes[(size_t) t];
        tk.on = l.takeReady.load();
        tk.file = l.takeFile;
        tk.gain = juce::Decibels::decibelsToGain((double) l.gainDb.load(), -100.0);
        tk.start = l.takeStart.load();
        if (tk.on) { firstTake = std::min(firstTake, tk.start); takeEnd = std::max(takeEnd, tk.start + l.takeLength.load()); }
    }
    const bool anyTake = takeEnd > 0;
    m.start = backingReady.load() ? 0 : (anyTake ? firstTake : 0);
    m.end = std::max(m.backing ? backingLength.load() : 0, takeEnd);
    m.click = withClick && clickInFiles.load() && clickOn.load();
    m.clickParams = clickParams();
    std::shared_ptr<const ampsurd::drums::Song> live; // (also called from a saving thread: the published copy)
    {
        const juce::SpinLock::ScopedLockType l(drumsLock);
        live = drumsLive;
    }
    static const std::vector<ampsurd::drums::TempoChange> noChanges;
    m.tempo = std::make_shared<const ampsurd::drums::TempoMap>(drumGrid(), live != nullptr ? live->tempo : noChanges);
    if (withDrums && drumsInFiles.load() && live != nullptr && live->lastSoundingBar() >= 0)
    {
        m.drums = live;
        m.kit = drumKit;
        m.start = 0; // the drums begin with the song
        m.end = std::max(m.end, (juce::int64) std::ceil(m.tempo->barStart(live->lastSoundingBar() + 1)));
    }
    if (!window.isEmpty())
    {
        // only what the video needs (owner 2026-12-27: saving a 2 s video take mixed the whole 20 min song first - 27 s)
        m.start = std::max(m.start, window.getStart());
        m.end = std::min(m.end, window.getEnd());
    }
    startOffset = (int) m.start;
    if (m.end <= m.start) return "Nothing to export yet.";
    out.setSize(2, (int) (m.end - m.start));
    int w = 0;
    std::atomic<float> prog { 0.0f };
    return renderTimeline(formats, m, sampleRate, [&](const float* l, const float* r, int n) {
        out.copyFrom(0, w, l, n);
        out.copyFrom(1, w, r, n);
        w += n;
    }, prog, alive);
}

// the DI of the player tracks (owner 2026-12-30): mono, from the song's start (lines up with the backing in a DAW),
// untouched (no limiter). PLAYER 2 (TWO PLAYERS) into "<name> P2 DI"; PLAYER 1 / the guitar into dest.
static juce::String writeDi(juce::AudioFormatManager& fm, const juce::File& src, juce::int64 start, double sr, const juce::File& dest,
                            const PlayerRecorder::ExportOptions& o, std::atomic<float>& progress)
{
    std::unique_ptr<juce::AudioFormatReader> r(fm.createReaderFor(src));
    if (!r) return "The DI cannot be read.";
    const bool flac = o.format >= 3;
    const int bits = o.format == 0 || o.format == 3 ? 16 : (o.format == 2 ? 32 : 24);
    dest.deleteFile();
    std::unique_ptr<juce::OutputStream> os = dest.createOutputStream();
    if (!os) return "Cannot write " + dest.getFullPathName();
    auto opts = juce::AudioFormatWriterOptions {}.withSampleRate(o.rate).withNumChannels(1).withBitsPerSample(bits);
    if (bits == 32) opts = opts.withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint);
    std::unique_ptr<juce::AudioFormatWriter> w;
    if (flac) { juce::FlacAudioFormat f; w = f.createWriterFor(os, opts); }
    else { juce::WavAudioFormat f; w = f.createWriterFor(os, opts); }
    if (!w) return "This format cannot be written.";
    ampsurd::StreamResampler rs(sr, o.rate, 1);
    std::vector<std::vector<float>> conv(1);
    juce::Random rnd(777);
    const float lsb = bits == 32 ? 0.0f : 1.0f / (float) (1 << (bits - 1));
    juce::String err;
    auto flush = [&] {
        if (conv[0].empty()) return;
        if (lsb > 0.0f)
            for (auto& v : conv[0]) v += (rnd.nextFloat() - rnd.nextFloat()) * lsb;
        const float* p[1] = { conv[0].data() };
        if (!w->writeFromFloatArrays(p, 1, (int) conv[0].size())) err = "Writing failed (disk full?)";
        conv[0].clear();
    };
    const int chunk = 32768;
    std::vector<float> buf((size_t) chunk, 0.0f);
    const juce::int64 total = start + (juce::int64) std::ceil((double) r->lengthInSamples * sr / r->sampleRate);
    juce::int64 done = 0, filePos = 0;
    while (done < total && err.isEmpty())
    {
        const int n = (int) std::min<juce::int64>(chunk, total - done);
        std::fill(buf.begin(), buf.end(), 0.0f);
        const int silent = (int) juce::jlimit<juce::int64>(0, n, start - done);
        if (silent < n)
        {
            // (the DI composite is at the session rate)
            juce::AudioBuffer<float> b(1, n - silent);
            r->read(&b, 0, n - silent, filePos, true, false);
            std::copy(b.getReadPointer(0), b.getReadPointer(0) + (n - silent), buf.begin() + silent);
            filePos += n - silent;
        }
        const float* p[1] = { buf.data() };
        rs.process(p, n, conv);
        flush();
        done += n;
        progress.store((float) done / (float) std::max<juce::int64>(1, total));
    }
    rs.finish(conv);
    flush();
    return err;
}

juce::String PlayerRecorder::runExport(const juce::File& dest, ExportOptions o)
{
    if (o.diOnly)
    {
        bool any = false;
        for (int t = 0; t < kTracks; ++t)
        {
            auto& l = lanes[(size_t) t];
            if (!l.diReady.load() || !l.diFile.existsAsFile()) continue;
            const auto f = t == 0 || !any ? dest : dest.getSiblingFile(dest.getFileNameWithoutExtension() + " P2" + dest.getFileExtension());
            const auto e = writeDi(formats, l.diFile, l.diStart.load(), sampleRate, f, o, progress);
            if (e.isNotEmpty()) return e;
            any = true;
        }
        return any ? juce::String() : juce::String("No DI to save: the tracks were recorded before 0.9.50, or nothing is recorded yet.");
    }
    const bool withClick = o.withClick, withDrums = o.withDrums;
    MixSpec m;
    m.backing = o.withBacking && backingReady.load();
    m.backingFile = backingFile;
    m.backingGain = juce::Decibels::decibelsToGain((double) backingGainDb.load(), -100.0);
    std::tie(m.backingBalL, m.backingBalR) = balanceGains(backingPan.load());
    juce::int64 firstTake = std::numeric_limits<juce::int64>::max(), takeEnd = 0;
    for (int t = 0; t < kTracks; ++t)
    {
        auto& l = lanes[(size_t) t];
        auto& tk = m.takes[(size_t) t];
        tk.on = l.takeReady.load();
        tk.file = l.takeFile;
        tk.gain = juce::Decibels::decibelsToGain((double) l.gainDb.load(), -100.0);
        tk.start = l.takeStart.load();
        if (tk.on) { firstTake = std::min(firstTake, tk.start); takeEnd = std::max(takeEnd, tk.start + l.takeLength.load()); }
    }
    const bool anyTake = takeEnd > 0;
    // the recordings alone still start at the backing's start (they line up with it in a DAW)
    m.start = backingReady.load() ? 0 : (anyTake ? firstTake : 0);
    m.end = std::max(m.backing ? backingLength.load() : 0, takeEnd);
    m.click = withClick && clickInFiles.load() && clickOn.load();
    m.clickParams = clickParams();
    std::shared_ptr<const ampsurd::drums::Song> live; // (also called from a saving thread: the published copy)
    {
        const juce::SpinLock::ScopedLockType l(drumsLock);
        live = drumsLive;
    }
    static const std::vector<ampsurd::drums::TempoChange> noChanges;
    m.tempo = std::make_shared<const ampsurd::drums::TempoMap>(drumGrid(), live != nullptr ? live->tempo : noChanges);
    if (withDrums && drumsInFiles.load() && live != nullptr && live->lastSoundingBar() >= 0)
    {
        m.drums = live;
        m.kit = drumKit;
        m.start = 0; // the drums begin with the song
        m.end = std::max(m.end, (juce::int64) std::ceil(m.tempo->barStart(live->lastSoundingBar() + 1)));
    }
    if (m.end <= m.start) return "Nothing to export yet.";


    const bool flac = o.format >= 3;
    const int bits = o.format == 0 || o.format == 3 ? 16 : (o.format == 2 ? 32 : 24);
    dest.deleteFile();
    std::unique_ptr<juce::OutputStream> os = dest.createOutputStream();
    if (!os) return "Cannot write " + dest.getFullPathName();
    auto opts = juce::AudioFormatWriterOptions {}.withSampleRate(o.rate).withNumChannels(2).withBitsPerSample(bits);
    if (bits == 32) opts = opts.withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint);
    std::unique_ptr<juce::AudioFormatWriter> w;
    if (flac) { juce::FlacAudioFormat f; w = f.createWriterFor(os, opts); }
    else { juce::WavAudioFormat f; w = f.createWriterFor(os, opts); }
    if (!w) return "This format cannot be written.";

    ampsurd::StreamResampler rs(sampleRate, o.rate, 2);
    std::vector<std::vector<float>> conv(2);
    juce::Random rnd(12345);
    const float lsb = bits == 32 ? 0.0f : 1.0f / (float) (1 << (bits - 1));
    juce::String err;
    auto write = [&] {
        const int n = (int) conv[0].size();
        if (n == 0) return;
        if (lsb > 0.0f) // TPDF dither (+-1 LSB) before reducing to 16 / 24 bit
            for (auto& ch : conv)
                for (auto& v : ch) v += (rnd.nextFloat() - rnd.nextFloat()) * lsb;
        const float* p[2] = { conv[0].data(), conv[1].data() };
        if (!w->writeFromFloatArrays(p, 2, n)) err = "Writing failed (disk full?)";
        conv[0].clear();
        conv[1].clear();
    };
    const auto renderErr = renderTimeline(formats, m, sampleRate, [&](const float* l, const float* r, int n) {
        const float* p[2] = { l, r };
        rs.process(p, n, conv);
        write();
    }, progress, alive);
    if (renderErr.isNotEmpty()) return renderErr;
    rs.finish(conv);
    write();
    w.reset();
    return err;
}

void PlayerRecorder::exportAudio(const juce::File& dest, ExportOptions o, std::function<void(const juce::String&)> done)
{
    if (busy.exchange(true)) return;
    progress.store(0.0f);
    auto aliveFlag = alive;
    jobs.addJob([this, dest, o, done, aliveFlag] {
        const auto err = runExport(dest, o);
        busy.store(false);
        juce::MessageManager::callAsync([done, err, aliveFlag] {
            if (aliveFlag->load() && done) done(err);
        });
    });
}

juce::File PlayerRecorder::newBounceFile() const
{
    const auto folder = getRecordingsFolder().getChildFile("Bounces");
    folder.createDirectory();
    return folder.getNonexistentChildFile("Bounce " + timestamp(), ".wav");
}


juce::String PlayerRecorder::adoptBounce(const juce::File& file)
{
    stop();
    pushStep(); // UNDO takes the bounce back: the backing and the recorded tracks as they were
    // the bounce becomes the backing track; the takes are now part of it
    ++renderGeneration;
    takeVideo = juce::File();
    takeScreen = {};
    videoCuts.clear();
    videoAngles.clear();
    videoUses.clear();
    for (auto& l : lanes)
    {
        l.clips.clear();
        l.renderedClips.clear();
        l.takeReady.store(false);
        swapTrack(l.take, nullptr);
        l.takeFile = juce::File();
        l.takeLength.store(0);
        l.takeThumb->clear();
    }
    adoptedGeneration.store(renderGeneration.load());
    backingGainDb.store(0.0f);
    return loadBacking(file);
}

void PlayerRecorder::bounce(std::function<void(const juce::String&)> done)
{
    if (!hasAnyTake()) { if (done) done("Record a take first."); return; }
    const auto file = newBounceFile();
    ExportOptions o;
    o.format = 2; // 32-bit float at the session rate: no loss
    o.rate = sampleRate;
    o.withBacking = true;
    o.withClick = false; // the CLICK and DRUMS tracks stay their own tracks (else they would be heard twice)
    o.withDrums = false;
    exportAudio(file, o, [this, file, done](const juce::String& err) {
        const auto e = err.isEmpty() ? adoptBounce(file) : err;
        if (done) done(e);
    });
}

juce::String PlayerRecorder::bounceNow()
{
    if (!hasAnyTake()) return "Record a take first.";
    const auto file = newBounceFile();
    ExportOptions o;
    o.format = 2;
    o.rate = sampleRate;
    o.withBacking = true;
    o.withClick = false; // the CLICK and DRUMS tracks stay their own tracks (else they would be heard twice)
    o.withDrums = false;
    const auto err = runExport(file, o);
    return err.isEmpty() ? adoptBounce(file) : err;
}

// ---------------------------------------------------------------------------------------------
// Projects
// ---------------------------------------------------------------------------------------------
namespace
{
const juce::Identifier kProject("AMPSURD_PROJECT"), kTrack("TRACK"), kClip("CLIP"), kScreen("SCREEN"), kKey("KEY"), kPart("PART"),
    kCut("CUT"), kAngle("ANGLE"), kUse("USE");
juce::String path(const juce::File& f) { return f == juce::File() ? juce::String() : f.getFullPathName(); }
juce::File fileOf(const juce::var& v)
{
    const auto s = v.toString();
    return s.isNotEmpty() && juce::File::isAbsolutePath(s) ? juce::File(s) : juce::File();
}
juce::String i64(juce::int64 v) { return juce::String(v); }
juce::int64 toI64(const juce::var& v) { return v.toString().getLargeIntValue(); }
} // namespace

double PlayerRecorder::videoTakeEndSeconds() const
{
    juce::int64 end = 0;
    for (const auto& l : lanes)
        for (const auto& c : l.clips) end = std::max(end, c.out);
    return end > 0 ? videoTimeOfSong((double) end / sampleRate) : 0.0;
}

bool PlayerRecorder::isEmptyProject() const
{
    if (backingReady.load() || !clipsTimeline.empty() || !drums.isEmpty() || !drums.tempo.empty()) return false;
    for (const auto& l : lanes)
        if (!l.clips.empty()) return false;
    return true;
}

juce::ValueTree PlayerRecorder::getProject() const
{
    juce::ValueTree p(kProject);
    p.setProperty("version", 1, nullptr);
    p.setProperty("rate", sampleRate, nullptr);
    p.setProperty("backing", path(backingReady.load() ? backingFile : juce::File()), nullptr);
    p.setProperty("backingGainDb", backingGainDb.load(), nullptr);
    p.setProperty("backingPan", backingPan.load(), nullptr);
    p.setProperty("video", path(takeVideo), nullptr);
    p.setProperty("videoFrame0", videoFrame0Timeline, nullptr);
    for (int t = 0; t < kTracks; ++t)
    {
        const auto& l = lanes[(size_t) t];
        juce::ValueTree tr(kTrack);
        tr.setProperty("index", t, nullptr);
        tr.setProperty("gainDb", l.gainDb.load(), nullptr);
        tr.setProperty("pan", l.pan.load(), nullptr);
        for (const auto& c : l.clips)
        {
            juce::ValueTree ct(kClip);
            ct.setProperty("file", path(c.file), nullptr);
            ct.setProperty("fileStart", i64(c.fileStart), nullptr);
            ct.setProperty("fileLength", i64(c.fileLength), nullptr);
            ct.setProperty("in", i64(c.in), nullptr);
            ct.setProperty("out", i64(c.out), nullptr);
            tr.appendChild(ct, nullptr);
        }
        p.appendChild(tr, nullptr);
    }
    juce::ValueTree sc(kScreen);
    sc.setProperty("file", path(takeScreen.file), nullptr);
    sc.setProperty("offset", takeScreen.offsetSeconds, nullptr);
    sc.setProperty("aspect", takeScreen.previewAspect, nullptr);
    if (!juce::exactlyEqual(takeScreen.clockRate, 1.0)) sc.setProperty("clockRate", takeScreen.clockRate, nullptr);
    for (const auto& k : takeScreen.keys)
    {
        juce::ValueTree kt(kKey);
        kt.setProperty("t", k.t, nullptr);
        kt.setProperty("visible", k.visible, nullptr);
        kt.setProperty("x", k.rect.getX(), nullptr);
        kt.setProperty("y", k.rect.getY(), nullptr);
        kt.setProperty("w", k.rect.getWidth(), nullptr);
        kt.setProperty("h", k.rect.getHeight(), nullptr);
        kt.setProperty("swapped", k.swapped, nullptr);
        kt.setProperty("aspect", k.aspect, nullptr);
        sc.appendChild(kt, nullptr);
    }
    for (const auto& c : takeScreen.cameraParts)
    {
        juce::ValueTree pt(kPart);
        pt.setProperty("file", path(c.file), nullptr);
        pt.setProperty("start", c.start, nullptr);
        sc.appendChild(pt, nullptr);
    }
    p.appendChild(sc, nullptr);
    for (const auto& c : videoCuts)
    {
        juce::ValueTree ct(kCut);
        ct.setProperty("from", c.from, nullptr);
        ct.setProperty("to", c.to, nullptr);
        ct.setProperty("withSound", c.withSound, nullptr);
        p.appendChild(ct, nullptr);
    }
    for (const auto& a : videoAngles)
    {
        juce::ValueTree at(kAngle);
        at.setProperty("file", path(a.file), nullptr);
        at.setProperty("start", a.start, nullptr);
        at.setProperty("kind", a.kind, nullptr);
        at.setProperty("name", a.name, nullptr);
        p.appendChild(at, nullptr);
    }
    for (const auto& u : videoUses)
    {
        juce::ValueTree ut(kUse);
        ut.setProperty("from", u.from, nullptr);
        ut.setProperty("to", u.to, nullptr);
        ut.setProperty("angle", u.angle, nullptr);
        p.appendChild(ut, nullptr);
    }
    if (!clipsTimeline.empty()) p.appendChild(ampsurd::arrange::toTree(clipsTimeline), nullptr);
    if (!(drums == ampsurd::drums::Song {})) p.appendChild(ampsurd::drums::toTree(drums), nullptr);
    return p;
}

juce::StringArray PlayerRecorder::projectFiles(const juce::ValueTree& p)
{
    juce::StringArray out;
    auto add = [&out](const juce::var& v) { if (const auto f = fileOf(v); f != juce::File()) out.addIfNotAlreadyThere(f.getFullPathName()); };
    add(p["backing"]);
    add(p["video"]);
    for (const auto& c : p)
    {
        if (c.hasType(kTrack)) for (const auto& cl : c) add(cl["file"]);
        if (c.hasType(kScreen)) { add(c["file"]); for (const auto& pt : c) if (pt.hasType(kPart)) add(pt["file"]); }
        if (c.hasType(kAngle)) add(c["file"]);
        if (c.hasType("CLIPS")) for (const auto& x : c) if (x.hasType("SOURCE")) add(x["file"]);
    }
    return out;
}

juce::String PlayerRecorder::openProject(const juce::ValueTree& p)
{
    if (!p.hasType(kProject)) return "This is not an AMPSURD project.";
    const auto st = getState();
    if (st == State::recording || st == State::pausedRec) return "Not while recording.";
    const double k = sampleRate / juce::jmax(1.0, (double) p.getProperty("rate", sampleRate)); // its samples -> this rate
    auto scaled = [k](const juce::var& v) { return (juce::int64) std::llround((double) toI64(v) * k); };
    juce::StringArray missing;
    auto existing = [&missing](const juce::File& f) {
        if (f == juce::File() || f.existsAsFile()) return f;
        missing.addIfNotAlreadyThere(f.getFileName());
        return juce::File();
    };
    Snapshot s;
    s.backing = existing(fileOf(p["backing"]));
    s.backingGainDb = (float) p.getProperty("backingGainDb", 0.0f);
    s.video = existing(fileOf(p["video"]));
    s.videoFrame0 = (double) p.getProperty("videoFrame0", 0.0) * k;
    std::array<float, kTracks> gains {}, pans {};
    for (const auto& c : p)
    {
        if (c.hasType(kTrack))
        {
            const int t = (int) c.getProperty("index", -1);
            if (!validTrack(t)) continue;
            gains[(size_t) t] = (float) c.getProperty("gainDb", 0.0f);
            pans[(size_t) t] = (float) c.getProperty("pan", 0.0f);
            for (const auto& cl : c)
            {
                Clip clip;
                clip.file = existing(fileOf(cl["file"]));
                if (clip.file == juce::File()) continue;
                clip.fileStart = scaled(cl["fileStart"]);
                clip.fileLength = scaled(cl["fileLength"]);
                clip.in = scaled(cl["in"]);
                clip.out = scaled(cl["out"]);
                if (clip.out > clip.in && clip.fileLength > 0) s.clips[(size_t) t].push_back(clip);
            }
        }
        else if (c.hasType(kScreen))
        {
            s.screen.file = existing(fileOf(c["file"]));
            s.screen.offsetSeconds = (double) c.getProperty("offset", 0.0);
            s.screen.previewAspect = (double) c.getProperty("aspect", 16.0 / 9.0);
            s.screen.clockRate = juce::jlimit(0.999, 1.001, (double) c.getProperty("clockRate", 1.0));
            for (const auto& x : c)
            {
                if (x.hasType(kKey))
                {
                    ampsurd::screen::BoxKey key;
                    key.t = (double) x["t"];
                    key.visible = (bool) x["visible"];
                    key.rect = { (float) x["x"], (float) x["y"], (float) x["w"], (float) x["h"] };
                    key.swapped = (bool) x["swapped"];
                    key.aspect = (double) x["aspect"];
                    s.screen.keys.push_back(key);
                }
                else if (x.hasType(kPart))
                {
                    if (const auto f = existing(fileOf(x["file"])); f != juce::File()) s.screen.cameraParts.push_back({ f, (double) x["start"] });
                }
            }
        }
        else if (c.hasType(kCut)) s.cuts.push_back({ (double) c["from"], (double) c["to"], (bool) c["withSound"] });
        else if (c.hasType(kAngle))
        {
            ampsurd::video::Angle a;
            a.file = existing(fileOf(c["file"]));
            a.start = (double) c["start"];
            a.kind = (int) c["kind"];
            a.name = c["name"].toString();
            s.angles.push_back(a); // (kept when its file is missing: the uses point to it by number)
        }
        else if (c.hasType(kUse)) s.uses.push_back({ (double) c["from"], (double) c["to"], (int) c["angle"] });
        else if (c.hasType("CLIPS")) s.clipsTimeline = ampsurd::arrange::fromTree(c, &missing);
        else if (c.hasType("DRUMS")) s.drums = ampsurd::drums::fromTree(c);
    }
    if (s.video == juce::File()) { s.screen = {}; s.cuts.clear(); s.angles.clear(); s.uses.clear(); }
    s.uses.erase(std::remove_if(s.uses.begin(), s.uses.end(), [&s](const ampsurd::video::Use& u) {
                     return u.angle < 0 || u.angle >= (int) s.angles.size() || s.angles[(size_t) u.angle].file == juce::File();
                 }), s.uses.end());
    pushStep();
    restore(s);
    if (s.backing != juce::File() && !backingReady.load()) missing.addIfNotAlreadyThere(s.backing.getFileName()); // could not be read
    backingPan.store(juce::jlimit(-1.0f, 1.0f, (float) p.getProperty("backingPan", 0.0f)));
    for (int t = 0; t < kTracks; ++t)
    {
        lanes[(size_t) t].gainDb.store(gains[(size_t) t]);
        lanes[(size_t) t].pan.store(juce::jlimit(-1.0f, 1.0f, pans[(size_t) t]));
    }
    setPositionSeconds(0.0);
    return missing.isEmpty() ? juce::String() : "Missing: " + missing.joinIntoString(", ");
}

void PlayerRecorder::newProject()
{
    const auto st = getState();
    if (st == State::recording || st == State::pausedRec || isEmptyProject()) return;
    pushStep();
    restore(Snapshot {});
    setPositionSeconds(0.0);
}
