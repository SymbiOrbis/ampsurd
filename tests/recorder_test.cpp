// recorder_test: the standalone player / recorder through the real AMPSURD processor.
// Exit 0 = all pass.  Needs no audio device: blocks are processed directly.

#include <juce_audio_processors/juce_audio_processors.h>

#include <cerrno>
#include <cmath>
#include <iostream>

#include "../plugin/PluginEditor.h"
#include "../plugin/PluginProcessor.h"
#include "../plugin/SafeFile.h"
#include "../plugin/player/ScreenOverlay.h"
#include "../plugin/player/PictureCheck.h"
#include "../plugin/player/VideoSound.h"
#include "../plugin/ui/VideoView.h"
#include "../plugin/player/Arrange.h"
#include "../plugin/player/ArrangeRender.h"
#include "../plugin/player/VideoMux.h"
#include "Mp4Keyframes.h"
#include "../plugin/player/VideoTools.h"

static int failures = 0;
static void check(bool ok, const juce::String& msg)
{
    std::cout << (ok ? "[PASS] " : "[FAIL] ") << msg << "\n";
    failures += ok ? 0 : 1;
}

static void setP(AmpsurdProcessor& p, const juce::String& id, float v)
{
    if (auto* rp = p.params.getParameter(id)) rp->setValueNotifyingHost(rp->convertTo0to1(v));
}

static juce::File writeWav(const juce::File& f, double rate, const juce::AudioBuffer<float>& b, int bits = 24)
{
    f.deleteFile();
    std::unique_ptr<juce::OutputStream> os = f.createOutputStream();
    juce::WavAudioFormat wav;
    auto w = wav.createWriterFor(os, juce::AudioFormatWriterOptions {}.withSampleRate(rate).withNumChannels(b.getNumChannels()).withBitsPerSample(bits));
    w->writeFromAudioSampleBuffer(b, 0, b.getNumSamples());
    return f;
}

// click track: one-sample clicks every 0.5 s
static juce::AudioBuffer<float> clicks(double rate, double seconds, float amp = 0.5f)
{
    juce::AudioBuffer<float> b(2, (int) (rate * seconds));
    b.clear();
    for (double t = 0.5; t < seconds - 0.1; t += 0.5)
        for (int c = 0; c < 2; ++c) b.setSample(c, (int) std::lround(t * rate), amp);
    return b;
}

// positions of the clicks: the maximum of each burst above the threshold
static std::vector<int> peaks(const juce::AudioBuffer<float>& b, float thr)
{
    std::vector<int> p;
    for (int i = 0; i < b.getNumSamples(); ++i)
        if (std::abs(b.getSample(0, i)) > thr && (p.empty() || i - p.back() > 1000))
        {
            int best = i;
            for (int k = i; k < std::min(b.getNumSamples(), i + 64); ++k)
                if (std::abs(b.getSample(0, k)) > std::abs(b.getSample(0, best))) best = k;
            p.push_back(best);
            i = best;
        }
    return p;
}

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    const auto tmp = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("ampsurd_recorder_test");
    tmp.deleteRecursively();
    tmp.createDirectory();

    const double sr = 48000.0;
    const int block = 256;
    auto proc = std::make_unique<AmpsurdProcessor>();
    proc->setNonRealtime(true); // faster than real time: the player waits for disk reads
    proc->prepareToPlay(sr, block);
    auto* pl = proc->getPlayer();
    if (!pl) { std::cout << "player missing (set AMPSURD_FORCE_PLAYER=1)\n"; return 2; }
    setP(*proc, "bypass", 1.0f);  // the guitar passes through AMPSURD (with its exact latency)
    setP(*proc, "gateOn", 0.0f);
    const int deviceLatency = 300; // simulated audio interface: input + output latency
    pl->setDeviceLatencyProvider([] { return deviceLatency; });
    const int limLat = pl->getLimiterLatency();

    juce::MidiBuffer midi;

    // GUITAR INPUT: the guitar plugged into interface input 2 (e.g. Scarlett Solo instrument jack).
    // Bypassed, so the output is the selected input itself.
    {
        const int saved = proc->getGuitarInput();
        auto runInput2Only = [&](int selected, float& selPeak, float& otherPeak) {
            proc->setGuitarInput(selected);
            proc->getAndResetSelectedInputRawPeak();
            proc->getAndResetOtherInputRawPeak();
            float outMax = 0.0f;
            juce::AudioBuffer<float> b(2, block);
            for (int k = 0; k < 40; ++k)
            {
                b.clear();
                for (int i = 0; i < block; ++i)
                    b.setSample(1, i, 0.25f * (float) std::sin(2.0 * 3.14159265358979 * 110.0 * (k * block + i) / sr));
                proc->processBlock(b, midi);
                if (k >= 20) outMax = juce::jmax(outMax, b.getMagnitude(0, 0, block));
            }
            selPeak = proc->getAndResetSelectedInputRawPeak();
            otherPeak = proc->getAndResetOtherInputRawPeak();
            return outMax;
        };
        float s1 = 0, o1 = 0, s2 = 0, o2 = 0;
        const float out1 = runInput2Only(0, s1, o1);
        const float out2 = runInput2Only(1, s2, o2);
        check(proc->hasSecondInput() && out1 < 1e-4f && s1 < 1e-6f && std::abs(o1 - 0.25f) < 0.01f
                  && std::abs(out2 - 0.25f) < 0.01f && std::abs(s2 - 0.25f) < 0.01f && o2 < 1e-6f,
              "GUITAR INPUT: guitar on input 2 - silent with input 1 selected (the hint sees input 2: "
                  + juce::String(o1, 3) + "), heard with input 2 (" + juce::String(out2, 3) + ")");
        proc->setGuitarInput(saved);
        for (int k = 0; k < 20; ++k) { juce::AudioBuffer<float> b(2, block); b.clear(); proc->processBlock(b, midi); }
    }

   #if AMPSURD_ROOT
    // ROOT (experimental): off by default; on, it adds the low layer from the DI (no amp loaded here:
    // the amps are silent, so the output is the layer alone); off again: silent again
    {
        setP(*proc, "bypass", 0.0f);
        auto runChord = [&](int blocks) {
            float peak = 0.0f;
            juce::AudioBuffer<float> b(2, block);
            for (int k = 0; k < blocks; ++k)
            {
                b.clear();
                for (int i = 0; i < block; ++i)
                {
                    const double t = (double) (k * block + i) / sr;
                    b.setSample(0, i, (float) (0.15 * (std::sin(2.0 * 3.14159265358979 * 61.735 * t) + std::sin(2.0 * 3.14159265358979 * 92.499 * t))));
                }
                proc->processBlock(b, midi);
                if (k >= blocks / 2) peak = juce::jmax(peak, b.getMagnitude(0, 0, block), b.getMagnitude(1, 0, block));
            }
            return peak;
        };
        const bool offByDefault = !proc->isRootOn();
        const float off = runChord(40);
        setP(*proc, "rootOn", 1.0f);
        const float on = runChord(80);
        setP(*proc, "rootOn", 0.0f);
        const float offAgain = runChord(40);
        check(offByDefault && off < 1e-3f && on > 0.05f && offAgain < 1e-6f,
              "ROOT: off by default, power chord -> low layer " + juce::String(on, 3) + " when on, silent when off again (off " + juce::String(off, 7) + ", again " + juce::String(offAgain, 7) + ", default off " + juce::String((int) offByDefault) + ")");
        setP(*proc, "bypass", 1.0f);
        for (int k = 0; k < 20; ++k) { juce::AudioBuffer<float> b(2, block); b.clear(); proc->processBlock(b, midi); }
    }
   #endif
    // runs the processor for `seconds`; input(t) = guitar DI at processing sample t; returns the output
    auto run = [&](double seconds, const std::function<float(juce::int64)>& input) {
        const int total = (int) (seconds * sr);
        juce::AudioBuffer<float> out(2, total);
        juce::AudioBuffer<float> io(2, block);
        static juce::int64 clock = 0;
        for (int p = 0; p < total; p += block)
        {
            const int n = std::min(block, total - p);
            juce::AudioBuffer<float> chunk(2, n);
            for (int i = 0; i < n; ++i) chunk.setSample(0, i, input ? input(clock + i) : 0.0f), chunk.setSample(1, i, 0.0f);
            proc->processBlock(chunk, midi);
            out.copyFrom(0, p, chunk, 0, 0, n);
            out.copyFrom(1, p, chunk, 1, 0, n);
            clock += n;
        }
        return out;
    };
    auto waitIdle = [&] { for (int i = 0; i < 6000 && pl->isBusy(); ++i) juce::Thread::sleep(5); };

    // 1. backing playback: clicks come out where they belong (after the sum limiter's 1 ms)
    const auto back48 = writeWav(tmp.getChildFile("clicks48.wav"), 48000, clicks(48000, 4.0));
    check(pl->loadBacking(back48).isEmpty() && pl->hasBacking(), "BACKING: WAV loaded");
    run(0.05, nullptr); // settle
    pl->play();
    const auto o1 = run(2.0, nullptr);
    const auto p1 = peaks(o1, 0.2f);
    bool exact = p1.size() >= 3;
    for (size_t k = 0; k < p1.size() && k < 3; ++k) exact = exact && p1[k] == (int) (24000 * (k + 1)) + limLat;
    check(exact, "BACKING: clicks heard exactly at 0.5 / 1.0 / 1.5 s (+" + juce::String(limLat) + " samples safety limiter)");
    pl->stop();

    // 2. recording: a musician plays exactly with the clicks they hear. Each click mixed at song
    //    position c is heard at c + limLat + output latency; the guitar arrives input-latency later,
    //    i.e. at processing time c + limLat + deviceLatency. The take must line up with the clicks.
    run(0.05, nullptr);
    juce::int64 recStartClock = -1;
    pl->record();
    const juce::int64 base = [] { return (juce::int64) 0; }();
    (void) base;
    // processing clock at song position 0 = the clock when recording starts (next block)
    static juce::int64 songZero = -1;
    run(4.0, [&](juce::int64 clock) {
        if (songZero < 0) songZero = clock;
        const juce::int64 songPos = clock - songZero;
        const juce::int64 heardAt = songPos - limLat - deviceLatency; // the backing sample the player reacts to now
        return (heardAt > 0 && heardAt % 24000 == 0) ? 0.3f : 0.0f;
    });
    (void) recStartClock;
    pl->stop();
    pl->renderNow();
    check(pl->hasTake(), "RECORD: take recorded (" + juce::String(pl->getTakeLengthSeconds(), 2) + " s), shift "
                         + juce::String(pl->getCompensationMs(), 2) + " ms = AMPSURD latency + device latency + limiter");
    juce::AudioBuffer<float> guitar;
    int startOff = 0;
    pl->renderMix(false, guitar, startOff);
    const auto gp = peaks(guitar, 0.1f);
    bool aligned = gp.size() >= 5;
    juce::String where;
    for (size_t k = 0; k < gp.size() && k < 7; ++k)
    {
        where << gp[k] << " ";
        aligned = aligned && gp[k] == (int) (24000 * (k + 1));
    }
    check(aligned, "RECORD: every guitar note lands exactly on its click (samples " + where + "= 24000 x k)");

    // 3. playback of backing + take + live guitar
    pl->play();
    const auto o3 = run(1.2, [](juce::int64) { return 0.0f; });
    pl->stop();
    const float atClick = std::abs(o3.getSample(0, 24000 + limLat));
    check(std::abs(atClick - 0.8f) < 0.02f, "PLAYBACK: backing click and recorded note together at 0.5 s (" + juce::String(atClick, 3) + " = 0.5 + 0.3)");

    // 3b. DI, REAMP, PRINT (owner 2026-12-30): the take's DI is kept in the same place; REAMP plays the DI through
    //     AMPSURD instead of the take (the notes land where the take's do); PRINT makes it the take again
    {
        const bool hasDi = pl->hasDi(0);
        const auto diOut = tmp.getChildFile("di_export.wav");
        bool done = false;
        juce::String err;
        PlayerRecorder::ExportOptions o { 2, 48000.0, false };
        o.diOnly = true;
        pl->exportAudio(diOut, o, [&](const juce::String& e) { err = e; done = true; });
        waitIdle();
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r(fm.createReaderFor(diOut));
        std::vector<int> dp;
        int ch = 0;
        if (r != nullptr)
        {
            juce::AudioBuffer<float> b((int) r->numChannels, (int) r->lengthInSamples);
            r->read(&b, 0, (int) r->lengthInSamples, 0, true, false);
            dp = peaks(b, 0.1f);
            ch = (int) r->numChannels;
        }
        bool diAligned = hasDi && err.isEmpty() && ch == 1 && dp.size() >= 5;
        juce::String w2;
        for (size_t k = 0; k < dp.size() && k < 7; ++k)
        {
            w2 << dp[k] << " ";
            diAligned = diAligned && dp[k] == (int) (24000 * (k + 1));
        }
        check(diAligned, "DI: recorded with the take, saved alone (mono, from the song's start), notes exactly on the clicks (" + w2 + ") " + err);

        pl->setReamp(0, true);
        pl->play();
        const auto o4 = run(1.2, [](juce::int64) { return 0.25f * 0.0f; });
        pl->stop();
        pl->setReamp(0, false);
        const float reampAt = std::abs(o4.getSample(0, 24000 + limLat));
        float elsewhere = 0.0f;
        for (int i = 24000 + limLat + 200; i < 48000; ++i) elsewhere = std::max(elsewhere, std::abs(o4.getSample(0, i)));
        check(std::abs(reampAt - 0.8f) < 0.02f && elsewhere < 0.02f, "REAMP: the DI through AMPSURD instead of the take - the note again at 0.5 s with the "
                                                                  "backing click (" + juce::String(reampAt, 3) + " = 0.5 + 0.3), nothing doubled");

        const int clipsBefore = (int) pl->getClips(0).size();
        const auto perr = pl->print(0);
        bool printing = perr.isEmpty() && pl->isPrinting();
        for (int k = 0; k < 400 && pl->isPrinting(); ++k)
        {
            run(0.05, [](juce::int64) { return 0.0f; });
            pl->poll();
        }
        pl->renderNow();
        juce::AudioBuffer<float> printed;
        int po = 0;
        pl->renderMix(false, printed, po);
        const auto pp = peaks(printed, 0.1f);
        bool printAligned = printing && !pl->isPrinting() && (int) pl->getClips(0).size() == clipsBefore + 1 && pp.size() >= 5 && pl->hasDi(0)
                            && !pl->isReamp(0);
        juce::String w3;
        for (size_t k = 0; k < pp.size() && k < 7; ++k)
        {
            w3 << (pp[k] + po) << " ";
            printAligned = printAligned && pp[k] + po == (int) (24000 * (k + 1));
        }
        check(printAligned, "PRINT: the DI through the current sound became the take (" + juce::String((int) pl->getClips(0).size()) + " clips, notes at "
                                + w3 + "), its DI kept " + perr);
        pl->undo(); // (the take as recorded, for the tests below)
        pl->renderNow();

        // owner 2027-01-01: silence punched in over a part while REAMP was on still had the original part (REC
        // recorded the reamped DI). REC records the live guitar: REAMP goes off, the part is silent.
        const size_t clips0 = pl->getClips(0).size();
        pl->setReamp(0, true);
        pl->setPositionSeconds(0.3);
        pl->play();
        run(0.1, [](juce::int64) { return 0.0f; });
        pl->record();
        const bool reampOff = !pl->isReamp(0);
        run(1.2, [](juce::int64) { return 0.0f; });
        pl->record();
        run(0.2, [](juce::int64) { return 0.0f; });
        pl->stop();
        for (int k = 0; k < 40 && pl->getClips(0).size() == clips0; ++k) { run(0.05, [](juce::int64) { return 0.0f; }); pl->poll(); }
        pl->renderNow();
        const bool oneClip = pl->getClips(0).size() == clips0 + 1;
        juce::AudioBuffer<float> silenced;
        int so = 0;
        pl->renderMix(false, silenced, so);
        bool gone = reampOff && oneClip && pl->takeReampSwitchedOffByRec();
        juce::String w4;
        bool later = false;
        for (const int pk : peaks(silenced, 0.1f))
        {
            const int at = pk + so;
            w4 << at << " ";
            if (at > 24000 - 200 && at < 72000 + 200) gone = false;
            if (at == 96000) later = true;
        }
        pl->undo();
        pl->renderNow();
        pl->setPositionSeconds(0.0); // (STOP went back to 0.3 s; the tests below play from the start)
        check(gone && later && pl->getClips(0).size() == clips0, "REC with REAMP on: REAMP off, the punched part silent, the rest kept (notes at " + w4
                                                                     + "), one undo step (" + juce::String((int) pl->getClips(0).size()) + " clips)");

        // REPEAT (owner 2027-01-02): the part 0.5 - 1.0 s plays over and over while PLAY runs, no take is changed
        {
            const size_t c0 = pl->getClips(0).size();
            pl->setLoop(0.5, 1.0);
            pl->setRepeat(true);
            pl->setPositionSeconds(0.3);
            pl->play();
            double maxPos = 0.0;
            int jumps = 0;
            double last = 0.3;
            for (int k = 0; k < 40; ++k)
            {
                run(0.05, [](juce::int64) { return 0.0f; });
                pl->poll();
                const double p = pl->getPositionSeconds();
                maxPos = std::max(maxPos, p);
                if (p < last - 0.2) ++jumps;
                last = p;
            }
            pl->stop();
            pl->setRepeat(false);
            pl->clearLoop();
            pl->setPositionSeconds(0.0);
            check(jumps >= 3 && maxPos < 1.15 && pl->getClips(0).size() == c0 && !pl->hasLoop(),
                  "REPEAT: 0.5 - 1.0 s repeated " + juce::String(jumps) + " times in 2 s, furthest " + juce::String(maxPos, 3) + " s, takes unchanged");
        }

        // SESSION RECORDING (owner 2027-01-01): the player's output written as heard (here while REAMP plays); tracks untouched
        {
            const size_t c0 = pl->getClips(0).size();
            pl->setReamp(0, true);
            const auto demoWav = tmp.getChildFile("demo_sound.wav");
            const auto de = pl->startDemoSound(demoWav);
            pl->play();
            const auto heard = run(1.2, [](juce::int64) { return 0.0f; });
            pl->stop();
            const auto d = pl->stopDemoSound();
            pl->setReamp(0, false);
            pl->setPositionSeconds(0.0);
            juce::AudioFormatManager fm2;
            fm2.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> dr(fm2.createReaderFor(demoWav));
            double diff = 1.0;
            if (dr != nullptr && dr->lengthInSamples >= 48000)
            {
                juce::AudioBuffer<float> b(2, (int) dr->lengthInSamples);
                dr->read(&b, 0, (int) dr->lengthInSamples, 0, true, true);
                diff = 0.0;
                for (int i = 0; i < 48000; ++i) diff = std::max(diff, (double) std::abs(b.getSample(0, i) - heard.getSample(0, i)));
            }
            const double lead = pl->demoAudioLeadSeconds(1000000, 1000000);
            check(de.isEmpty() && d.samples >= 48000 && diff < 1.0e-5 && d.firstSampleWallMs > 0 && pl->getClips(0).size() == c0 && lead >= 0.0 && lead < 0.05,
                  "SESSION RECORDING: the sound as heard (" + juce::String((int) d.samples) + " samples, largest difference " + juce::String(diff, 7)
                      + "), tracks unchanged, lead " + juce::String(lead * 1000.0, 1) + " ms " + de);
        }
    }

    // 4. exports: formats and rates
    struct Case { int fmt; double rate; bool withBacking; juce::String ext; int bits; };
    for (const Case c : { Case { 0, 44100, true, ".wav", 16 }, Case { 1, 48000, false, ".wav", 24 }, Case { 2, 96000, true, ".wav", 32 },
                          Case { 3, 44100, true, ".flac", 16 }, Case { 4, 96000, false, ".flac", 24 } })
    {
        const auto f = tmp.getChildFile("export_" + juce::String(c.fmt) + c.ext);
        bool done = false;
        juce::String err;
        PlayerRecorder::ExportOptions o { c.fmt, c.rate, c.withBacking };
        pl->exportAudio(f, o, [&](const juce::String& e) { err = e; done = true; });
        waitIdle();
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r(fm.createReaderFor(f));
        bool ok = r != nullptr && err.isEmpty();
        float peak = 0.0f;
        std::vector<int> pk;
        if (ok)
        {
            juce::AudioBuffer<float> b((int) r->numChannels, (int) r->lengthInSamples);
            r->read(&b, 0, (int) r->lengthInSamples, 0, true, true);
            peak = b.getMagnitude(0, b.getNumSamples());
            pk = peaks(b, 0.1f);
            ok = std::abs(r->sampleRate - c.rate) < 1 && (int) r->bitsPerSample == c.bits && r->numChannels == 2
                 && std::abs((double) r->lengthInSamples / r->sampleRate - pl->getLengthSeconds()) < 0.01 && peak <= 0.8913f
                 && !pk.empty() && std::abs(pk[0] - 0.5 * c.rate) <= 1.0;
        }
        check(ok, PlayerRecorder::formatNames()[c.fmt] + " " + juce::String(c.rate / 1000.0, 1) + " kHz, "
                      + (c.withBacking ? "guitar + backing" : "guitar only") + ": readable, right format and length, first note at "
                      + (pk.empty() ? juce::String("-") : juce::String(pk[0] / c.rate, 4)) + " s, peak "
                      + juce::String(juce::Decibels::gainToDecibels(peak), 2) + " dBFS" + (err.isNotEmpty() ? " (" + err + ")" : juce::String()));
    }

    // 5. pause / resume while recording: one seamless take
    pl->stop();
    pl->removeBacking();
    pl->clearTake();
    pl->renderNow();
    pl->record();
    run(1.0, [](juce::int64 t) { return 0.1f * (float) std::sin(t * 0.05); });
    pl->pause();
    run(0.5, [](juce::int64) { return 0.0f; });
    pl->pause(); // resume
    run(1.0, [](juce::int64 t) { return 0.1f * (float) std::sin(t * 0.05); });
    pl->stop();
    pl->renderNow();
    check(std::abs(pl->getTakeLengthSeconds() - 2.0) < 0.02, "PAUSE: recording paused and resumed -> one take of "
                                                              + juce::String(pl->getTakeLengthSeconds(), 3) + " s (2 s played)");

    // 6. BOUNCE: backing + take become the new backing; a new take layers on top
    pl->loadBacking(back48);
    pl->clearTake();
    pl->renderNow();
    pl->record();
    songZero = -1;
    run(2.0, [&](juce::int64 clock) {
        if (songZero < 0) songZero = clock;
        const juce::int64 heardAt = clock - songZero - limLat - deviceLatency;
        return (heardAt > 0 && heardAt % 24000 == 0) ? 0.2f : 0.0f;
    });
    pl->stop();
    pl->renderNow();
    const auto berr = pl->bounceNow();
    check(berr.isEmpty() && pl->hasBacking() && !pl->hasTake() && pl->getBackingName().startsWith("Bounce"),
          "BOUNCE: backing + take became the new backing track '" + pl->getBackingName() + "' " + berr);
    pl->record();
    songZero = -1;
    run(2.0, [&](juce::int64 clock) {
        if (songZero < 0) songZero = clock;
        const juce::int64 heardAt = clock - songZero - limLat - deviceLatency;
        return (heardAt > 0 && heardAt % 24000 == 0) ? 0.15f : 0.0f;
    });
    pl->stop();
    pl->renderNow();
    juce::AudioBuffer<float> mix;
    pl->renderMix(true, mix, startOff);
    const float layered = mix.getSample(0, 24000);
    check(std::abs(layered - 0.85f) < 0.02f, "LAYERS: click + first take + second take all at 0.5 s (" + juce::String(layered, 3) + " = 0.5 + 0.2 + 0.15)");
    // only a part of the song (owner 2026-12-27: saving a 2 s video take mixed the whole song first): from 0.6 s, the
    // backing read from there - the same samples as the whole mix (after the 2 s the start settles in, here none)
    {
        juce::AudioBuffer<float> part;
        int partStart = 0;
        const auto e = pl->renderMix(true, part, partStart, { 28800, 72000 });
        float worst = 0.0f;
        for (int i = 0; i < part.getNumSamples(); ++i)
            for (int c = 0; c < 2; ++c) worst = std::max(worst, std::abs(part.getSample(c, i) - mix.getSample(c, partStart - startOff + i)));
        check(e.isEmpty() && partStart == 28800 && part.getNumSamples() == 72000 - 28800 && worst < 0.01f,
              "PART OF THE SONG: 0.6 - 1.5 s mixed alone (" + juce::String(part.getNumSamples()) + " samples from " + juce::String(partStart)
                  + "), off from the whole mix by " + juce::String(worst, 5));
    }

    // a cleared take is really gone once rendered: the next REC is a new take, not a punch-in into the old one
    {
        pl->clearTake();
        pl->renderNow();
        pl->toStart();
        pl->record();
        const bool newTake = pl->getState() == PlayerRecorder::State::recording && pl->getPunchIn() < 0;
        run(0.3, nullptr);
        pl->stop();
        pl->renderNow();
        pl->undo(); // the new take
        pl->renderNow();
        pl->undo(); // the clear
        pl->renderNow();
        check(newTake && pl->hasTake(), "CLEAR + REC: a new take (no punch-in into the cleared one); UNDO twice brings the old take back");
    }

    // UNDO takes back the second take, then the BOUNCE: the original backing and the first take are back
    {
        pl->undo();
        pl->renderNow();
        const bool secondGone = !pl->hasTake() && pl->getBackingName().startsWith("Bounce") && pl->nextUndoIsBounce();
        pl->undo();
        pl->renderNow();
        juce::AudioBuffer<float> m2;
        int so = 0;
        pl->renderMix(true, m2, so);
        const float v = m2.getNumSamples() > 24000 ? m2.getSample(0, 24000) : 0.0f;
        check(secondGone && pl->hasBacking() && pl->getBackingName() == back48.getFileNameWithoutExtension() && pl->hasTake()
                  && std::abs(v - 0.7f) < 0.02f,
              "UNDO BOUNCE: 1st UNDO = the 2nd take, 2nd UNDO = the bounce: backing '" + pl->getBackingName() + "' and the 1st take are back ("
                  + juce::String(v, 3) + " = 0.5 + 0.2)");
    }

    // 7. never clips: full-scale backing + loud guitar
    {
        juce::AudioBuffer<float> loud(2, (int) (sr * 2));
        for (int i = 0; i < loud.getNumSamples(); ++i)
            for (int c = 0; c < 2; ++c) loud.setSample(c, i, 0.99f * (float) std::sin(2 * juce::MathConstants<double>::pi * 110 * i / sr));
        pl->stop();
        pl->loadBacking(writeWav(tmp.getChildFile("loud.wav"), sr, loud, 24));
        pl->setBackingGainDb(6.0f);
        pl->play();
        const auto o = run(1.5, [](juce::int64 t) { return 0.9f * (float) std::sin(t * 0.01); });
        pl->stop();
        check(o.getMagnitude(0, o.getNumSamples()) <= 0.8913f, "NO CLIPPING: backing +6 dB at full scale + loud guitar -> peak "
                                                                  + juce::String(juce::Decibels::gainToDecibels(o.getMagnitude(0, o.getNumSamples())), 2) + " dBFS");
        pl->setBackingGainDb(0.0f);
    }

    // 8. a 44.1 kHz backing track in a 48 kHz session: export lines up exactly, playback within a few samples
    {
        pl->stop();
        pl->loadBacking(writeWav(tmp.getChildFile("clicks441.wav"), 44100, clicks(44100, 3.0)));
        run(0.05, nullptr); // let the previous test's last millisecond leave the limiter
        pl->play();
        const auto o = run(1.2, nullptr);
        pl->stop();
        const auto pk = peaks(o, 0.15f);
        juce::AudioBuffer<float> m;
        pl->renderMix(true, m, startOff);
        const auto pm = peaks(m, 0.15f);
        const int live = pk.empty() ? -1 : pk[0] - limLat, exported = pm.empty() ? -1 : pm[0];
        check(exported >= 23999 && exported <= 24001 && std::abs(live - exported) <= 4,
              "44.1 kHz BACKING: click at sample " + juce::String(exported) + " in the export, " + juce::String(live) + " live (expected 24000)");
    }

    // 9. corrections: punch in / out while the take plays, crossfades, moving the start edge, undo
    {
        pl->stop();
        pl->removeBacking();
        pl->setTakeGainDb(0.0f);
        pl->clearTake();
        pl->renderNow();
        auto sine = [&](double f) { return [f, sr](juce::int64 t) { return 0.2f * (float) std::sin(2 * juce::MathConstants<double>::pi * f * (double) t / sr); }; };
        pl->toStart();
        pl->record(); // first take: 220 Hz for 3 s
        run(3.0, sine(220.0));
        pl->stop();
        pl->renderNow();
        // correction: play from the start, punch in at 1.0 s, out at 2.0 s, playing 330 Hz all along
        pl->toStart();
        pl->play();
        run(1.0, sine(330.0));
        pl->record();          // punch in
        run(1.0, sine(330.0));
        pl->record();          // punch out (playback goes on)
        run(0.5, sine(330.0));
        pl->stop();
        pl->renderNow();

        auto freqAt = [&](double seconds) {
            juce::AudioBuffer<float> g;
            int off = 0;
            pl->renderMix(false, g, off);
            const int a = (int) (seconds * sr) - off, len = (int) (0.1 * sr);
            int zc = 0;
            for (int i = a + 1; i < a + len && i < g.getNumSamples(); ++i)
                if ((g.getSample(0, i - 1) < 0.0f) != (g.getSample(0, i) < 0.0f)) ++zc;
            return zc * 5.0; // crossings per 0.1 s -> Hz
        };
        auto smooth = [&] {
            juce::AudioBuffer<float> g;
            int off = 0;
            pl->renderMix(false, g, off);
            float worst = 0.0f;
            for (int i = 1; i < g.getNumSamples(); ++i) worst = std::max(worst, std::abs(g.getSample(0, i) - g.getSample(0, i - 1)));
            return worst;
        };
        const float maxStep = 1.15f * (float) (2 * juce::MathConstants<double>::pi * 330.0 / sr * 0.2 * std::sqrt(2.0));
        const auto& cl = pl->getClips();
        const double inS = cl.size() == 2 ? (double) cl[1].in / sr : -1, outS = cl.size() == 2 ? (double) cl[1].out / sr : -1;
        const double f05 = freqAt(0.5), f15 = freqAt(1.5), f25 = freqAt(2.5);
        check(cl.size() == 2 && std::abs(f05 - 220) < 15 && std::abs(f15 - 330) < 15 && std::abs(f25 - 220) < 15,
              "PUNCH: correction recorded " + juce::String(inS, 3) + "-" + juce::String(outS, 3) + " s; heard: "
                  + juce::String(f05, 0) + " Hz / " + juce::String(f15, 0) + " Hz / " + juce::String(f25, 0) + " Hz (220 / 330 / 220)");
        const float st1 = smooth();
        check(st1 <= maxStep, "PUNCH: crossfades without a click (largest sample step " + juce::String(st1, 4) + " <= "
                                  + juce::String(maxStep, 4) + " = a smooth 330 Hz crossfade)");

        // drag the correction's start 0.3 s earlier: the pass was recorded from 0 s, so that audio exists
        if (cl.size() == 2) pl->setClipEdges(1, cl[1].in - (juce::int64) (0.3 * sr), cl[1].out);
        pl->renderNow();
        const double fEarly = freqAt(0.8);
        check(std::abs(fEarly - 330) < 15 && smooth() <= maxStep,
              "EDGE: start moved 0.3 s earlier (before the punch-in point) -> the correction is heard from 0.7 s (" + juce::String(fEarly, 0) + " Hz at 0.8 s), still smooth");
        const auto edgesEarly = pl->getClips()[1];
        if (const char* dir = std::getenv("RECORDER_SNAPSHOT")) // picture of the timeline (2 clips, backing loaded)
        {
            pl->loadBacking(back48);
            pl->setPositionSeconds(1.2);
            std::unique_ptr<juce::AudioProcessorEditor> ed(proc->createEditor());
            auto* e = dynamic_cast<AmpsurdEditor*>(ed.get());
            e->showPlayer(true);
            for (int k = 0; k < 20; ++k) { juce::Thread::sleep(100); e->refreshAll(); }
            auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
            juce::File out(juce::String(dir) + "/player_timeline.png");
            out.deleteFile();
            juce::FileOutputStream os(out);
            juce::PNGImageFormat().writeImageToStream(img, os);
            ed.reset();
            pl->removeBacking();
        }
        pl->setClipEdges(1, edgesEarly.in + (juce::int64) (0.6 * sr), edgesEarly.out);
        pl->renderNow();
        const double fLate = freqAt(1.1);
        check(std::abs(fLate - 220) < 15 && smooth() <= maxStep,
              "EDGE: start moved later -> the original take plays until 1.3 s (" + juce::String(fLate, 0) + " Hz at 1.1 s), still smooth");
        pl->undo();
        pl->renderNow();
        check(pl->getClips()[1].in == edgesEarly.in && std::abs(freqAt(0.8) - 330) < 15, "UNDO: the previous edge position is back");
        pl->undo();
        pl->undo();
        pl->renderNow();
        check(pl->getClips().size() == 1 && std::abs(freqAt(1.5) - 220) < 15, "UNDO: undoing the correction restores the original take");
        // a plain playback pass leaves no clip and no file behind
        const int files = pl->getRecordingsFolder().getChildFile("Takes").getNumberOfChildFiles(juce::File::findFiles);
        pl->toStart();
        pl->play();
        run(0.5, sine(330.0));
        pl->stop();
        check(pl->getClips().size() == 1 && pl->getRecordingsFolder().getChildFile("Takes").getNumberOfChildFiles(juce::File::findFiles) == files,
              "PLAY without REC: nothing is added (the pass recording is discarded)");
    }

    // 9b. several corrections in one session (owner 2026-12-03): three punch-ins / outs in ONE playback pass, then a
    // second pass that corrects inside an earlier correction - with the player's R key (the same path as REC)
    {
        pl->stop();
        pl->clearTake();
        pl->renderNow();
        auto sine = [&](double f) { return [f, sr](juce::int64 t) { return 0.2f * (float) std::sin(2 * juce::MathConstants<double>::pi * f * (double) t / sr); }; };
        auto freqAt = [&](double seconds) {
            juce::AudioBuffer<float> g;
            int off = 0;
            pl->renderMix(false, g, off);
            const int a = (int) (seconds * sr) - off, len = (int) (0.1 * sr);
            int zc = 0;
            for (int i = a + 1; i < a + len && i < g.getNumSamples(); ++i)
                if ((g.getSample(0, i - 1) < 0.0f) != (g.getSample(0, i) < 0.0f)) ++zc;
            return zc * 5.0;
        };
        auto worstStep = [&] {
            juce::AudioBuffer<float> g;
            int off = 0;
            pl->renderMix(false, g, off);
            float w = 0.0f;
            for (int i = 1; i < g.getNumSamples(); ++i) w = std::max(w, std::abs(g.getSample(0, i) - g.getSample(0, i - 1)));
            return w;
        };
        pl->toStart();
        pl->record(); // the take: 220 Hz for 6 s
        run(6.0, sine(220.0));
        pl->stop();
        pl->renderNow();
        // pass 1: 330 Hz 1.0-1.6 s, 440 Hz 2.5-3.1 s, 550 Hz 4.0-4.6 s - punch in / out three times without stopping
        pl->toStart();
        pl->play();
        run(1.0, sine(220.0));
        pl->record(); run(0.6, sine(330.0)); pl->record();
        run(0.9, sine(220.0));
        pl->record(); run(0.6, sine(440.0)); pl->record();
        run(0.9, sine(220.0));
        pl->record(); run(0.6, sine(550.0)); pl->record();
        run(0.6, sine(220.0));
        pl->stop();
        pl->renderNow();
        const auto clips1 = pl->getClips().size();
        const double a1 = freqAt(0.5), a2 = freqAt(1.25), a3 = freqAt(2.0), a4 = freqAt(2.75), a5 = freqAt(3.5), a6 = freqAt(4.25), a7 = freqAt(5.3);
        const bool pass1 = clips1 == 4 && std::abs(a1 - 220) < 15 && std::abs(a2 - 330) < 15 && std::abs(a3 - 220) < 15 && std::abs(a4 - 440) < 15
                           && std::abs(a5 - 220) < 15 && std::abs(a6 - 550) < 15 && std::abs(a7 - 220) < 15;
        check(pass1, "SEVERAL PUNCHES in one pass: " + juce::String((int) clips1 - 1) + " corrections; heard " + juce::String(a1, 0) + " / "
                         + juce::String(a2, 0) + " / " + juce::String(a3, 0) + " / " + juce::String(a4, 0) + " / " + juce::String(a5, 0) + " / "
                         + juce::String(a6, 0) + " / " + juce::String(a7, 0) + " Hz (220 / 330 / 220 / 440 / 220 / 550 / 220)");
        // pass 2 with the R key: from 2.0 s, punch 660 Hz over 2.6-2.9 s (inside the 440 Hz correction) and 0.0 over 5.0-5.4 s
        std::unique_ptr<juce::AudioProcessorEditor> ed(proc->createEditor());
        auto* e = dynamic_cast<AmpsurdEditor*>(ed.get());
        e->showPlayer(true);
        e->refreshAll();
        const auto key = [&] { ed->keyPressed(juce::KeyPress('r', {}, 'r')); e->refreshAll(); };
        pl->setPositionSeconds(2.0);
        pl->play();
        run(0.6, sine(220.0));
        key(); run(0.3, sine(660.0)); key();
        run(2.1, sine(220.0));
        key(); run(0.4, nullptr); key(); // silence over a "mistake"
        run(0.3, sine(220.0));
        pl->stop();
        e->refreshAll();
        pl->renderNow();
        const double b1 = freqAt(2.65), b2 = freqAt(2.93), b3 = freqAt(4.25), b4 = freqAt(1.25);
        juce::AudioBuffer<float> g;
        int off = 0;
        pl->renderMix(false, g, off);
        const float hole = g.getMagnitude(0, (int) (5.1 * sr) - off, (int) (0.2 * sr));
        const float step = worstStep(), maxStep = 1.15f * (float) (2 * juce::MathConstants<double>::pi * 660.0 / sr * 0.2 * std::sqrt(2.0));
        check(std::abs(b1 - 660) < 15 && std::abs(b2 - 440) < 15 && std::abs(b3 - 550) < 15 && std::abs(b4 - 330) < 15 && hole < 1e-3f
                  && pl->getClips().size() == 6,
              "SECOND PASS with R: a correction inside a correction (" + juce::String(b1, 0) + " Hz, then " + juce::String(b2, 0)
                  + " Hz again), the earlier corrections kept (" + juce::String(b4, 0) + " / " + juce::String(b3, 0) + " Hz), silence over 5.0-5.4 s ("
                  + juce::String(hole, 5) + "); " + juce::String((int) pl->getClips().size() - 1) + " corrections in all");
        check(step <= maxStep, "SEVERAL PUNCHES: every join crossfaded, no click (largest step " + juce::String(step, 4) + " <= " + juce::String(maxStep, 4) + ")");
        // undo takes the corrections back one by one, newest first
        pl->undo(); pl->renderNow();
        const double u1a = freqAt(5.15), u1b = freqAt(2.65);
        pl->undo(); pl->renderNow();
        const double u2a = freqAt(5.15), u2b = freqAt(2.65), u2c = freqAt(4.25);
        std::printf("  undo 1: 5.15 s %.0f Hz, 2.65 s %.0f Hz; undo 2: %.0f / %.0f / 4.25 s %.0f Hz\n", u1a, u1b, u2a, u2b, u2c);
        // one UNDO step = one playback pass with all its punches (today's design): the 2nd pass goes as a whole, then the 1st
        check(std::abs(u1a - 220) < 15 && std::abs(u1b - 440) < 15 && std::abs(u2a - 220) < 15 && std::abs(u2b - 220) < 15 && std::abs(u2c - 220) < 15,
              "UNDO after several punches: one step per playback pass - the 2nd pass (silence + 660 Hz) goes first, then the 1st (330 / 440 / 550 Hz)");
        ed.reset();
    }

    // 10. keyboard shortcuts (standalone): Space play / stop, R record / punch, W / Home to the start
    {
        pl->stop();
        std::unique_ptr<juce::AudioProcessorEditor> ed(proc->createEditor());
        using S = PlayerRecorder::State;
        pl->setPositionSeconds(1.0);
        const bool space1 = ed->keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)) && pl->getState() == S::playing;
        run(0.3, nullptr);
        const bool space2 = ed->keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)) && pl->getState() == S::stopped;
        const bool rKey = ed->keyPressed(juce::KeyPress('r', {}, 'r')) && pl->getState() == S::recording;
        run(0.3, nullptr);
        ed->keyPressed(juce::KeyPress('r', {}, 'r')); // punch out
        const bool punchedOut = pl->getState() == S::playing;
        ed->keyPressed(juce::KeyPress(juce::KeyPress::spaceKey));
        pl->renderNow();
        pl->setPositionSeconds(2.0);
        const bool wKey = ed->keyPressed(juce::KeyPress('w', {}, 'w')) && pl->getPositionSeconds() == 0.0;
        pl->setPositionSeconds(2.0);
        const bool home = ed->keyPressed(juce::KeyPress(juce::KeyPress::homeKey)) && pl->getPositionSeconds() == 0.0;
        check(space1 && space2 && rKey && punchedOut && wKey && home,
              "KEYS: Space plays / stops, R records and punches out, W and Home go to the start");
        ed.reset();
    }

    // 9. metronome: on the beat grid, accented first beat, heard but never recorded; count-in before REC
    {
        pl->stop();
        pl->clearTake();
        pl->removeBacking();
        pl->renderNow();
        waitIdle();
        pl->toStart();
        pl->setClickSound(0); // BEEP (the player window, opened by an earlier test, sets its saved choice)
        pl->setMetronome(true, 120.0, 4, false, -6.0f, 0);
        run(0.3, nullptr);
        pl->play();
        const auto o = run(2.2, nullptr);
        pl->stop();
        // clicks every 0.5 s at song positions 0, 24000, 48000 ... (+ limiter latency); beat 1 louder
        std::vector<int> onsets;
        std::vector<float> levels;
        for (int i = 0; i < o.getNumSamples(); ++i)
            if (std::abs(o.getSample(0, i)) > 0.003f && (onsets.empty() || i - onsets.back() > 4000))
            {
                onsets.push_back(i);
                levels.push_back(o.getMagnitude(0, i, std::min(1200, o.getNumSamples() - i)));
            }
        bool grid = onsets.size() >= 4;
        for (size_t k = 1; k < onsets.size(); ++k) grid = grid && std::abs(onsets[k] - onsets[k - 1] - 24000) <= 1;
        const bool accent = levels.size() >= 4 && levels[0] > levels[1] * 1.4f && levels[1] > 0.02f;
        check(grid && accent, "METRONOME: 120 BPM -> a click every 0.5 s (" + juce::String((int) onsets.size()) + " clicks), the bar's first beat accented");

        // EVEN (1 beat per bar): every click the same
        pl->setMetronome(true, 120.0, 1, false, -6.0f, 0);
        pl->toStart();
        run(0.1, nullptr);
        pl->play();
        const auto e = run(2.2, nullptr);
        pl->stop();
        std::vector<float> lv;
        int last = -100000;
        for (int i = 0; i < e.getNumSamples(); ++i)
            if (std::abs(e.getSample(0, i)) > 0.003f && i - last > 4000) { last = i; lv.push_back(e.getMagnitude(0, i, std::min(1200, e.getNumSamples() - i))); }
        bool even = lv.size() >= 4;
        for (float v : lv) even = even && std::abs(v - lv[0]) < 0.01f * lv[0] + 1e-4f;
        check(even, "METRONOME: EVEN -> all " + juce::String((int) lv.size()) + " clicks sound the same");

        // HI-HAT: bright (many zero crossings), all clicks alike with EVEN, +12 dB much louder than 0 dB
        auto hatRun = [&](float volDb, float& peak, double& zcPerSecond, bool& alike) {
            pl->setClickSound(1);
            pl->setMetronome(true, 120.0, 1, false, volDb, 0);
            pl->toStart();
            run(0.1, nullptr);
            pl->play();
            const auto h = run(2.2, nullptr);
            pl->stop();
            peak = h.getMagnitude(0, 0, h.getNumSamples());
            int zc = 0, active = 0;
            for (int i = 1; i < h.getNumSamples(); ++i)
                if (std::abs(h.getSample(0, i)) > 0.02f * peak)
                {
                    ++active;
                    if ((h.getSample(0, i) > 0) != (h.getSample(0, i - 1) > 0)) ++zc;
                }
            zcPerSecond = active > 0 ? zc * sr / active : 0.0;
            std::vector<float> lv2;
            int last2 = -100000;
            for (int i = 0; i < h.getNumSamples(); ++i)
                if (std::abs(h.getSample(0, i)) > 0.01f * peak && i - last2 > 4000)
                {
                    last2 = i;
                    lv2.push_back(h.getMagnitude(0, i, std::min(1200, h.getNumSamples() - i)));
                }
            alike = lv2.size() >= 4;
            for (float v : lv2) alike = alike && std::abs(v - lv2[0]) < 0.01f * lv2[0] + 1e-4f;
        };
        float p0 = 0, p12 = 0;
        double zc0 = 0, zc12 = 0;
        bool alike0 = false, alike12 = false;
        hatRun(0.0f, p0, zc0, alike0);
        hatRun(12.0f, p12, zc12, alike12);
        pl->setClickSound(0);
        check(zc0 > 4000.0 && alike0 && p12 > 1.3f * p0 && p12 <= 0.8913f,
              "METRONOME HI-HAT: bright (" + juce::String((int) zc0) + " zero crossings / s), EVEN clicks alike, +12 dB peak "
                  + juce::String(p12, 3) + " vs 0 dB " + juce::String(p0, 3) + " (soft-limited, never clips)");

        // the loudest click does not push the guitar down (owner 2026-10-29: "guitar tone and click track on its
        // loudest setting don't mix well" - the limiter ducked the whole sum on every click). A loud steady guitar,
        // +12 dB hi-hat: between and during the clicks the guitar keeps its level (before: -10.9 dB on every click;
        // now ~-0.9 dB, mostly the click itself inside the measuring window); the sum never clips.
        {
            pl->setClickSound(1);
            auto tone = [](juce::int64 t) { return (float) (0.6 * std::sin(2.0 * juce::MathConstants<double>::pi * 220.0 * (double) t / 48000.0)); };
            pl->setMetronome(false, 120.0, 4, false, 12.0f, 0);
            run(0.3, tone);
            const auto quiet = run(1.0, tone);
            pl->setMetronome(true, 120.0, 4, false, 12.0f, 0);
            const auto loud = run(2.0, tone);
            pl->setMetronome(false, 120.0, 4, false, -12.0f, 0);
            pl->setClickSound(0);
            // the guitar's level per 220 Hz cycle (correlation with the tone removes the click)
            auto level220 = [&](const juce::AudioBuffer<float>& b, int from, int len) {
                double re = 0, im = 0;
                for (int i = from; i < from + len; ++i)
                {
                    const double w = 2.0 * juce::MathConstants<double>::pi * 220.0 * i / 48000.0;
                    re += b.getSample(0, i) * std::cos(w);
                    im += b.getSample(0, i) * std::sin(w);
                }
                return 2.0 * std::sqrt(re * re + im * im) / len;
            };
            const double ref = level220(quiet, 0, 48000);
            double minLevel = 1e9;
            for (int at = 0; at + 2400 <= loud.getNumSamples(); at += 1200) minLevel = std::min(minLevel, level220(loud, at, 2400));
            const float peak = loud.getMagnitude(0, 0, loud.getNumSamples());
            const double duckDb = 20.0 * std::log10(minLevel / ref);
            check(duckDb > -1.5 && peak <= 0.8913f, "METRONOME +12 dB over a loud guitar: the guitar is not turned down by the clicks ("
                                                       + juce::String(duckDb, 2) + " dB), peak " + juce::String(peak, 3) + " (never clips)");
        }

        // count-in 1 bar (2 s at 120 BPM, 4/4), then recording; the take must contain no click
        pl->setMetronome(true, 120.0, 4, false, -6.0f, 1);
        pl->toStart();
        pl->record();
        const auto during = run(1.0, nullptr);
        const bool counting = pl->isCountingIn() && pl->getPositionSeconds() == 0.0 && during.getMagnitude(0, 0, during.getNumSamples()) > 0.02f;
        run(1.2, nullptr);
        const bool started = !pl->isCountingIn() && pl->getPositionSeconds() > 0.1;
        run(1.5, nullptr);
        pl->stop();
        pl->renderNow();
        waitIdle();
        juce::AudioBuffer<float> take;
        int off = 0;
        pl->renderMix(false, take, off);
        const float takePeak = take.getNumSamples() > 0 ? take.getMagnitude(0, take.getNumSamples()) : 1.0f;
        check(counting && started && pl->hasTake() && takePeak < 1e-4f,
              "METRONOME: count-in plays 1 bar before recording starts; the recording contains no click (peak " + juce::String(takePeak, 6) + ")");

        // CLICK track IN SAVED FILES (owner 2026-12-14): the saved mix gets the clicks on the song's beat grid;
        // metronome off or NOT IN FILES = none
        {
            pl->setClickInFiles(true);
            juce::AudioBuffer<float> withClick;
            int offC = 0;
            pl->renderMix(false, withClick, offC);
            std::vector<juce::int64> at; // timeline positions of the click onsets
            for (int i = 0; i < withClick.getNumSamples(); ++i)
                if (std::abs(withClick.getSample(0, i)) > 0.003f && (at.empty() || (juce::int64) i + offC - at.back() > 4000))
                    at.push_back((juce::int64) i + offC);
            // the onset is found a few samples into the click's 1 ms attack: within 2 ms after its beat
            bool onGrid = at.size() >= 3;
            juce::String late;
            for (auto t : at)
            {
                const auto d = t - (juce::int64) (24000.0 * std::floor((double) t / 24000.0 + 0.01));
                late << (int) d << " ";
                onGrid = onGrid && d >= 0 && d <= 96;
            }
            const float peakC = withClick.getNumSamples() > 0 ? withClick.getMagnitude(0, withClick.getNumSamples()) : 0.0f;
            pl->setMetronome(false, 120.0, 4, false, -6.0f, 0);
            juce::AudioBuffer<float> offMetro;
            pl->renderMix(false, offMetro, offC);
            const float peakOff = offMetro.getNumSamples() > 0 ? offMetro.getMagnitude(0, offMetro.getNumSamples()) : 1.0f;
            pl->setClickInFiles(false);
            check(onGrid && peakC <= 0.8913f && peakOff < 1e-4f,
                  "CLICK TRACK IN SAVED FILES: " + juce::String((int) at.size()) + " clicks in the saved mix, all on the 0.5 s grid of the song (found "
                  + late + "samples after their beats) (peak " + juce::String(peakC, 3) + "); metronome off -> none (peak " + juce::String(peakOff, 6) + ")");
        }
        pl->setMetronome(false, 120.0, 4, false, -6.0f, 0);
    }

    // DRUMS track (owner 2026-12-14): the kit, the grid, swing, block-size independence, heard live but not recorded,
    // in saved files, undo, projects
    {
        namespace dr = ampsurd::drums;
        pl->stop();
        pl->clearTake();
        pl->removeBacking();
        pl->renderNow();
        waitIdle();
        pl->setMetronome(false, 120.0, 4, false, -12.0f, 0);
        // the kit: every drum sounds, finite, never above full scale
        const auto kit = dr::Kit::make(sr);
        bool kitOk = true;
        juce::String kitInfo;
        for (int i = 0; i < dr::kNumInstruments; ++i)
        {
            const auto& v = kit->sound(i);
            float pk = 0.0f;
            bool finite = true;
            for (auto x : v) { pk = std::max(pk, std::abs(x)); finite = finite && std::isfinite(x); }
            kitOk = kitOk && finite && pk > 0.2f && pk <= 1.0f && !v.empty() && std::abs(v.back()) < 1e-4f;
            kitInfo << dr::instrumentName(i) << " " << juce::String(pk, 2) << " ";
        }
        check(kitOk, "DRUMS: all 8 drums sound, finite, ending in silence (peaks " + kitInfo.trim() + ")");
        // the CC0 samples (owner 2026-12-16): used, stereo, the right length at every rate; the synthesised kit too
        {
            bool ok = kit->isSampled();
            juce::String info;
            for (double rate : { 44100.0, 48000.0, 96000.0 })
            {
                const auto k = dr::Kit::make(rate);
                const double secs = (double) k->sound(dr::crash).size() / rate;
                ok = ok && k->isSampled() && k->sound(dr::crash).size() == k->soundR(dr::crash).size() && std::abs(secs - 10.01) < 0.02;
                float diff = 0.0f; // the cymbal is really stereo
                for (size_t i = 0; i < k->sound(dr::crash).size(); i += 7) diff = std::max(diff, std::abs(k->sound(dr::crash)[i] - k->soundR(dr::crash)[i]));
                ok = ok && diff > 0.05f;
                info << juce::String(rate / 1000.0, 1) << " kHz crash " << juce::String(secs, 2) << " s; ";
            }
            const auto synth = dr::Kit::make(sr, true);
            ok = ok && !synth->isSampled() && !synth->sound(dr::kick).empty();
            check(ok, "DRUMS: the CC0 samples are used (stereo, resampled: " + info.trim() + "), the synthesised kit stays as a fallback");
        }

        // AMPSURD_DRUM_DEMO=<file.wav>: every factory groove, 2 bars each at 110 BPM (to listen to the kit)
        if (const auto demo = juce::SystemStats::getEnvironmentVariable("AMPSURD_DRUM_DEMO", {}); demo.isNotEmpty())
        {
            dr::Grid gd;
            gd.sampleRate = sr;
            gd.bpm = 110.0;
            const int barLen = (int) std::ceil(gd.samplesPerBar());
            const auto& grooves = dr::factoryGrooves();
            const int total = barLen * 3 * (int) grooves.size();
            std::vector<double> L((size_t) total, 0.0), R((size_t) total, 0.0);
            for (size_t gi = 0; gi < grooves.size(); ++gi)
            {
                dr::Song one;
                one.gainDb = 0.0f;
                one.patterns[0] = grooves[gi].pattern;
                one.bars = { 0, 0 };
                dr::Sequencer seq;
                const int o = barLen * 3 * (int) gi;
                for (int p0 = 0; p0 < barLen * 3; p0 += 512) seq.render(one, *kit, dr::TempoMap(gd, {}), L.data() + o + p0, R.data() + o + p0, std::min(512, barLen * 3 - p0), p0);
            }
            juce::AudioBuffer<float> wav(2, total);
            double pk = 1e-9;
            for (int i = 0; i < total; ++i) pk = std::max(pk, std::max(std::abs(L[(size_t) i]), std::abs(R[(size_t) i])));
            for (int i = 0; i < total; ++i) { wav.setSample(0, i, (float) (L[(size_t) i] * 0.89 / pk)); wav.setSample(1, i, (float) (R[(size_t) i] * 0.89 / pk)); }
            juce::File f(demo);
            f.deleteFile();
            std::unique_ptr<juce::OutputStream> os = f.createOutputStream();
            juce::WavAudioFormat wf;
            if (auto w = wf.createWriterFor(os, juce::AudioFormatWriterOptions {}.withSampleRate(sr).withNumChannels(2).withBitsPerSample(24)))
                w->writeFromAudioSampleBuffer(wav, 0, total);
            std::cout << "[INFO] drum demo written: " << f.getFullPathName() << "\n";
        }

        // the grid: KICK on steps 0 and 8 of a 1-bar pattern over 2 bars at 120 BPM = every 1.0 s; swing moves step 1
        dr::Song song;
        song.patterns[0].hits[dr::kick][0] = dr::accent;
        song.patterns[0].hits[dr::kick][8] = dr::normal;
        song.bars = { 0, 0 };
        dr::Grid grid;
        grid.sampleRate = sr;
        grid.bpm = 120.0;
        auto renderSong = [&](const dr::Song& sg, int blk, int len) {
            std::vector<double> L((size_t) len, 0.0), R((size_t) len, 0.0);
            dr::Sequencer seq;
            const dr::TempoMap map(grid, sg.tempo);
            for (int p0 = 0; p0 < len; p0 += blk) seq.render(sg, *kit, map, L.data() + p0, R.data() + p0, std::min(blk, len - p0), p0);
            return L;
        };
        // onsets: a 5 ms window much louder than the one before; then the first sample above a quarter of its peak
        auto onsets = [](const std::vector<double>& x) {
            constexpr int w = 240;
            std::vector<int> o;
            double prev = 0.0;
            for (int s0 = 0; s0 + w <= (int) x.size(); s0 += w)
            {
                double m = 0.0;
                for (int i = s0; i < s0 + w; ++i) m = std::max(m, std::abs(x[(size_t) i]));
                if (m > 0.02 && m > 4.0 * prev && (o.empty() || s0 - o.back() > 2000))
                {
                    int at = std::max(0, s0 - w);
                    while (at < s0 + w && std::abs(x[(size_t) at]) < 0.25 * m) ++at;
                    o.push_back(at);
                }
                prev = m;
            }
            return o;
        };
        const int len = (int) (2.5 * sr);
        const auto a = renderSong(song, 64, len), b = renderSong(song, 4096, len);
        const auto on = onsets(a);
        bool sameAnyBlock = true;
        for (size_t i = 0; i < a.size(); ++i) sameAnyBlock = sameAnyBlock && juce::exactlyEqual(a[i], b[i]);
        const bool grid1 = on.size() == 3 && on[0] <= 60 && std::abs(on[1] - 48000) <= 60 && std::abs(on[2] - 96000) <= 60;
        // accent louder than normal
        auto peakAt = [&](const std::vector<double>& x, int at) { double m = 0; for (int i = at; i < std::min((int) x.size(), at + 4800); ++i) m = std::max(m, std::abs(x[(size_t) i])); return m; };
        const bool accentOk = on.size() >= 2 && peakAt(a, on[0]) > peakAt(a, on[1]) * 1.2;
        dr::Song swung;
        swung.patterns[0].hits[dr::snare][1] = dr::normal;
        swung.patterns[0].swing = 1.0f;
        swung.bars = { 0 };
        const auto sw = onsets(renderSong(swung, 512, (int) sr));
        const int step = 6000; // a 16th at 120 BPM, 48 kHz
        const bool swingOk = sw.size() == 1 && std::abs(sw[0] - (step + step / 3)) <= 60;
        juce::String onTxt;
        for (auto o : on) onTxt << o << " ";
        check(grid1 && sameAnyBlock && accentOk && swingOk,
              "DRUMS: kicks exactly on the grid (" + onTxt.trim() + "), the same in any block size, ACCENT louder, SWING moves the off-16th to "
              + juce::String(sw.empty() ? -1 : sw[0]) + " (" + juce::String(step + step / 3) + " = triplet feel)");

        // a 2-bar pattern over 4 song bars plays 1 2 1 2; silent bars stay silent
        dr::Song two;
        two.patterns[1].bars = 2;
        two.patterns[1].hits[dr::kick][0] = dr::normal;                       // bar 1 of the pattern: beat 1
        two.patterns[1].hits[dr::snare][dr::kMaxStepsPerBar + 4] = dr::normal; // bar 2: beat 2
        two.bars = { 1, 1, -1, 1, 1 };
        const bool runOk = two.patternBarAt(0) == 0 && two.patternBarAt(1) == 1 && two.patternBarAt(3) == 0 && two.patternBarAt(4) == 1
                           && two.lastSoundingBar() == 4;
        const auto tw = onsets(renderSong(two, 256, (int) (10.5 * sr)));
        // bar = 2 s: kick 0, snare 2.5, (bar 3 silent), kick 6, snare 8.5
        const bool twoOk = tw.size() == 4 && tw[0] < 60 && std::abs(tw[1] - 120000) < 60 && std::abs(tw[2] - 288000) < 60 && std::abs(tw[3] - 408000) < 60;
        juce::String twTxt;
        for (auto o : tw) twTxt << o << " ";
        check(runOk && twoOk, "DRUMS: a 2-bar pattern over song bars plays bar 1, 2, 1, 2; a silent bar stays silent (hits at " + twTxt.trim() + ")");

        // TEMPO / METER CHANGES (owner 2026-12-15): 120 BPM 4/4, from bar 3 60 BPM 3/4
        {
            const std::vector<dr::TempoChange> ch { { 2, 60.0, 3, false, 4 } };
            const dr::TempoMap map(grid, ch);
            const bool mapOk = map.numSegments() == 2 && std::abs(map.barStart(1) - 96000.0) < 1e-6 && std::abs(map.barStart(2) - 192000.0) < 1e-6
                               && std::abs(map.barStart(3) - 336000.0) < 1e-6 && std::abs(map.barAt(240000.0) - (2.0 + 1.0 / 3.0)) < 1e-9
                               && map.gridAtBar(5).beats == 3 && map.gridAtBar(1).beats == 4 && std::abs(map.barAt(-48000.0) + 0.5) < 1e-9;
            // the click: random block sizes, accents on every bar's first click
            PlayerRecorder::ClickParams cp;
            cp.sampleRate = sr;
            cp.volumeDb = 0.0f;
            const int clen = 400000;
            std::vector<double> cl((size_t) clen, 0.0);
            PlayerRecorder::ClickSynth cs;
            juce::Random rnd(7);
            for (int p0 = 0; p0 < clen;)
            {
                const int nb = std::min(clen - p0, 1 + rnd.nextInt(3000));
                cs.render(cl.data() + p0, nb, (double) p0, cp, map, nullptr);
                p0 += nb;
            }
            const auto co = onsets(cl);
            const std::vector<int> want { 0, 24000, 48000, 72000, 96000, 120000, 144000, 168000, 192000, 240000, 288000, 336000, 384000 };
            bool clicksOk = co.size() == want.size();
            for (size_t i = 0; clicksOk && i < want.size(); ++i) clicksOk = std::abs(co[i] - want[i]) <= 60;
            const bool accents = clicksOk && peakAt(cl, co[8]) > peakAt(cl, co[9]) * 1.4 && peakAt(cl, co[11]) > peakAt(cl, co[10]) * 1.4;
            juce::String coTxt;
            for (auto o : co) coTxt << o << " ";
            // the drums: a kick on every beat of 4 bars; the 3/4 bars have 3
            dr::Song beatSong;
            for (int st : { 0, 4, 8, 12 }) beatSong.patterns[0].hits[dr::kick][(size_t) st] = dr::normal;
            beatSong.bars = { 0, 0, 0, 0 };
            beatSong.tempo = ch;
            const auto ko = onsets(renderSong(beatSong, 333, 500000));
            const std::vector<int> kwant { 0, 24000, 48000, 72000, 96000, 120000, 144000, 168000, 192000, 240000, 288000, 336000, 384000, 432000 };
            bool kicksOk = ko.size() == kwant.size();
            for (size_t i = 0; kicksOk && i < kwant.size(); ++i) kicksOk = std::abs(ko[i] - kwant[i]) <= 60;
            juce::String koTxt;
            for (auto o : ko) koTxt << o << " ";
            const auto backT = dr::fromTree(dr::toTree(beatSong));
            check(mapOk && clicksOk && accents && kicksOk && backT == beatSong,
                  "TEMPO CHANGES: 120 BPM 4/4, from bar 3 60 BPM 3/4 - bars at 0 / 2 / 4 / 7 s (" + juce::String(mapOk ? 1 : 0) + "); clicks in any block size at "
                  + coTxt.trim() + " (accents on bar 1: " + juce::String(accents ? 1 : 0) + "); drums " + koTxt.trim() + "; saved and read back");

            // ONE BAR LONGER / SHORTER (dragging a song box's edge): bar 2 (index 1) 5 beats, then back to 4; again 4 = no changes
            {
                const auto v5 = dr::withBarBeats(grid, {}, 1, 5);
                const dr::TempoMap m5(grid, v5);
                const bool fiveOk = v5.size() == 2 && v5[0].bar == 1 && v5[0].beats == 5 && v5[1].bar == 2 && v5[1].beats == 4
                                    && std::abs(m5.barStart(2) - 216000.0) < 1e-6 && std::abs(m5.barStart(3) - 312000.0) < 1e-6;
                const auto back = dr::withBarBeats(grid, v5, 1, 4);
                // inside the 3/4 part: bar 5 (index 4) 2 beats -> 2/4, bar 6 back to 3/4; the 3/4 change at bar 3 stays
                const auto in34 = dr::withBarBeats(grid, ch, 4, 2);
                const bool in34Ok = in34.size() == 3 && in34[0].bar == 2 && in34[1].bar == 4 && in34[1].beats == 2 && juce::exactlyEqual(in34[1].bpm, 60.0)
                                    && in34[2].bar == 5 && in34[2].beats == 3;
                int lo = 0;
                const int hi44 = dr::barBeatsRange(grid, lo);
                check(fiveOk && back.empty() && in34Ok && hi44 == 8 && lo == 2,
                      "BAR LENGTH: dragging bar 2 to 5 beats = a 5/4 bar, bar 3 back in 4/4 (bar 3 at 4.5 s); back to 4 = no changes; "
                      "a bar inside a 3/4 part -> 2/4 and back to 3/4; 2-8 beats in 4/4");
            }

            // MIDI import: 4/4 120, bar 3 7/8 (quarter = 90: 180 eighths a minute), a tempo of 140 just after bar 5 starts
            juce::MidiFile mf;
            mf.setTicksPerQuarterNote(480);
            juce::MidiMessageSequence tr;
            tr.addEvent(juce::MidiMessage::tempoMetaEvent(500000), 0.0);
            tr.addEvent(juce::MidiMessage::timeSignatureMetaEvent(4, 4), 0.0);
            tr.addEvent(juce::MidiMessage::timeSignatureMetaEvent(7, 8), 3840.0);
            tr.addEvent(juce::MidiMessage::tempoMetaEvent((int) std::lround(60.0e6 / 90.0)), 3840.0);
            tr.addEvent(juce::MidiMessage::tempoMetaEvent((int) std::lround(60.0e6 / 140.0)), 7200.0 + 100.0);
            tr.addEvent(juce::MidiMessage::noteOn(10, 37, (juce::uint8) 100), 9000.0);
            mf.addTrack(tr);
            juce::MemoryOutputStream mo;
            mf.writeTo(mo);
            juce::MidiFile rd;
            juce::MemoryInputStream mi(mo.getData(), mo.getDataSize(), false);
            const bool readOk = rd.readFrom(mi, false);
            juce::String rep;
            const auto got = dr::tempoFromMidi(rd, rep);
            const bool midiOk = readOk && got.size() == 3 && got[0].bar == 0 && std::abs(got[0].bpm - 120.0) < 0.01 && got[0].beats == 4 && got[0].unit == 4
                                && got[1].bar == 2 && std::abs(got[1].bpm - 180.0) < 0.01 && got[1].beats == 7 && got[1].unit == 8
                                && got[2].bar == 4 && std::abs(got[2].bpm - 280.0) < 0.01 && got[2].beats == 7 && rep.contains("1 change inside a bar");
            juce::String gotTxt;
            for (const auto& c : got) gotTxt << "bar " << (c.bar + 1) << " " << c.bpm << " " << dr::meterText(c.beats, c.compound, c.unit) << "; ";
            check(midiOk, "IMPORT MIDI: tempo + time signatures read (" + gotTxt.trim() + ") - " + rep);
        }

        // DRUM LEVELS (owner 2026-12-16): a drum at -6 dB plays at half the amplitude, the others unchanged; saved
        {
            dr::Song lv;
            lv.gainDb = 0.0f;
            lv.patterns[0].hits[dr::kick][0] = dr::normal;
            lv.bars = { 0 };
            const auto a = renderSong(lv, 512, (int) sr);
            lv.levelDb[dr::kick] = -6.0f;
            const auto b = renderSong(lv, 512, (int) sr);
            double pa = 0.0, pb = 0.0;
            for (size_t i = 0; i < a.size(); ++i) { pa = std::max(pa, std::abs(a[i])); pb = std::max(pb, std::abs(b[i])); }
            const double ratioDb = juce::Decibels::gainToDecibels(pb / pa);
            const auto lvBack = dr::fromTree(dr::toTree(lv));
            const auto old = dr::fromTree(dr::toTree(dr::Song {})); // older files: all levels 0 dB
            const bool ok = std::abs(ratioDb + 6.0) < 0.01 && lvBack == lv && juce::exactlyEqual(old.levelDb[dr::snare], 0.0f);
            check(ok, "DRUM LEVELS: KICK at -6 dB plays " + juce::String(ratioDb, 2) + " dB, saved and read back; older songs at 0 dB");
        }

        // saving: toTree / fromTree, factory grooves
        const auto back = dr::fromTree(dr::toTree(two));
        bool groovesOk = dr::factoryGrooves().size() >= 10;
        for (const auto& g : dr::factoryGrooves()) groovesOk = groovesOk && !g.pattern.isEmpty();
        check(back == two && groovesOk, "DRUMS: a song saves and reads back identical; " + juce::String((int) dr::factoryGrooves().size()) + " factory grooves");

        // in the player: heard while playing, never in the guitar take; in saved files (IN SAVED FILES), not when off;
        // undo; part of the project
        dr::Song rock;
        rock.patterns[0] = dr::factoryGrooves()[0].pattern;
        rock.bars = { 0, 0 };
        pl->setDrums(rock, true);
        const bool lenOk = std::abs(pl->getLengthSeconds() - 4.0) < 0.01;
        pl->setTempoChanges({ { 1, 60.0, 3, false, 4 } }, false); // bar 2 at 60 BPM 3/4: 2 s + 3 s
        const double lenTempo = pl->getLengthSeconds();
        pl->setTempoChanges({}, false);
        check(std::abs(lenTempo - 5.0) < 0.01 && std::abs(pl->getLengthSeconds() - 4.0) < 0.01,
              "TEMPO CHANGES in the player: 2 bars of drums last " + juce::String(lenTempo, 3) + " s with bar 2 at 60 BPM 3/4 (5 s), 4 s without");
        pl->toStart();
        pl->record();
        const auto heard = run(2.0, nullptr);
        pl->stop();
        pl->renderNow();
        waitIdle();
        juce::AudioBuffer<float> take;
        int off = 0;
        pl->setDrumsInFiles(false);
        pl->renderMix(false, take, off);
        const float takePeak = take.getNumSamples() > 0 ? take.getMagnitude(0, take.getNumSamples()) : 1.0f;
        pl->setDrumsInFiles(true);
        juce::AudioBuffer<float> mix;
        pl->renderMix(false, mix, off);
        const float mixPeak = mix.getNumSamples() > 0 ? mix.getMagnitude(0, mix.getNumSamples()) : 0.0f;
        const bool heardOk = heard.getMagnitude(0, 0, heard.getNumSamples()) > 0.05f;
        const bool mixOk = off == 0 && mix.getNumSamples() >= (int) (4.0 * sr) && mixPeak > 0.05f && mixPeak <= 0.8913f;
        // project round trip, then undo back to no drums
        const auto proj = pl->getProject();
        pl->newProject();
        const bool cleared = pl->getDrums().isEmpty();
        pl->openProject(proj);
        const bool reopened = pl->getDrums() == rock;
        pl->clearTake();
        while (pl->undo() && !pl->getDrums().isEmpty()) {}
        const bool undone = pl->getDrums().isEmpty();
        check(lenOk && heardOk && takePeak < 1e-4f && mixOk && cleared && reopened && undone,
              "DRUMS in the player: the song lasts 2 bars (4 s with drums only: " + juce::String(lenOk ? "yes" : "no") + "), heard while recording, "
              "the guitar take has no drums (peak " + juce::String(takePeak, 6) + "), the saved mix has them (peak " + juce::String(mixPeak, 3)
              + ", from 0:00), project keeps them, undo removes them");
        pl->setDrums({}, false);
    }

    // GUITAR PAN is recorded (panned left -> the take is in the left channel, it plays back as recorded,
    // also with PAN back in the centre). GUITAR VOL: monitors while recording and the take's playback level,
    // never the file
    {
        pl->stop();
        pl->clearTake();
        pl->removeBacking();
        pl->setTakeGainDb(-6.0f);
        pl->setTakePan(-1.0f); // hard left
        pl->toStart();
        run(0.1, nullptr);
        auto tone = [&](juce::int64 t) { return 0.2f * (float) std::sin(2 * juce::MathConstants<double>::pi * 220 * (double) t / sr); };
        pl->record();
        const auto mon = run(1.5, tone);
        pl->stop();
        pl->renderNow();
        waitIdle();
        const int from = (int) (0.8 * sr), len = (int) (0.5 * sr);
        const float monL = mon.getMagnitude(0, from, len), monR = mon.getMagnitude(1, from, len);
        const float expectL = 0.2f * 0.5012f * 1.41421f, fileExpect = 0.2f * 1.41421f;
        // the file: hard left at full level (VOL not in it), PAN back in the centre does not move it
        pl->setTakeGainDb(0.0f);
        pl->setTakePan(0.0f);
        juce::AudioBuffer<float> take;
        int off = 0;
        pl->renderMix(false, take, off);
        const float fileL = take.getNumSamples() > from + len ? take.getMagnitude(0, from, len) : 0.0f;
        const float fileR = take.getNumSamples() > from + len ? take.getMagnitude(1, from, len) : 1.0f;
        // playback with VOL -6 dB, PAN centre: still left only
        pl->setTakeGainDb(-6.0f);
        pl->toStart();
        pl->play();
        const auto play = run(1.5, nullptr);
        pl->stop();
        const float playL = play.getMagnitude(0, from, len), playR = play.getMagnitude(1, from, len);
        check(std::abs(monL - expectL) < 0.01f && monR < 1e-3f && std::abs(fileL - fileExpect) < 0.01f && fileR < 1e-3f
                  && std::abs(playL - expectL) < 0.01f && playR < 1e-3f,
              "GUITAR PAN hard L is recorded: monitors while recording (VOL -6) L " + juce::String(monL, 3) + " R " + juce::String(monR, 4)
                  + " (expected " + juce::String(expectL, 3) + " / 0); file L " + juce::String(fileL, 3) + " R " + juce::String(fileR, 4)
                  + " (expected " + juce::String(fileExpect, 3) + " / 0); playback with PAN centre L " + juce::String(playL, 3) + " R "
                  + juce::String(playR, 4));
        pl->setTakeGainDb(0.0f);
        pl->setTakePan(0.0f);
        pl->clearTake();
    }

    // VIDEO takes: sync arithmetic and when a take keeps its video
    {
        // frame 0 at timeline 48000 (1 s): audio starting at 0 begins 1 s before frame 0; at 72000 0.5 s after;
        // SOUND OFFSET +100 ms moves the sound 0.1 s later
        const double a = PlayerRecorder::videoLeadSeconds(48000.0, 0, 48000.0, 0.0);
        const double b = PlayerRecorder::videoLeadSeconds(48000.0, 72000, 48000.0, 0.0);
        const double c = PlayerRecorder::videoLeadSeconds(48000.0, 72000, 48000.0, 100.0);
        pl->stop();
        pl->clearTake();
        pl->toStart();
        pl->record();
        run(1.0, [&](juce::int64 t) { return 0.2f * (float) std::sin(t * 0.03); });
        pl->stop();
        pl->renderNow();
        waitIdle();
        const auto fakeVideo = tmp.getChildFile("camera.mov");
        fakeVideo.replaceWithText("not really a video");
        pl->attachVideo(fakeVideo, juce::Time::currentTimeMillis());
        const bool attached = pl->takeHasVideo() && pl->getTakeVideo() == fakeVideo;
        const double lead = pl->videoAudioLeadSeconds(0); // a camera whose first frame is "now", after the take began
        // a correction on the video take (owner 2026-12-02): play it, punch in silence over 0.35 - 0.65 s, punch out -
        // the take keeps its camera file (the picture) and only the sound changes
        {
            pl->toStart();
            pl->play();
            run(0.35, nullptr);
            pl->record(); // punch in: nothing played = silence over the mistake
            run(0.3, nullptr);
            pl->record(); // punch out
            run(0.2, nullptr);
            pl->stop();
            pl->renderNow();
            waitIdle();
            juce::AudioBuffer<float> fixedMix;
            int fixedOff = 0;
            pl->renderMix(false, fixedMix, fixedOff);
            const auto at = [&](double from, double to) {
                const int f = (int) (from * sr) - fixedOff, n = (int) ((to - from) * sr);
                return f >= 0 && f + n <= fixedMix.getNumSamples() ? fixedMix.getMagnitude(0, f, n) : -1.0f;
            };
            const float before = at(0.1, 0.3), hole = at(0.42, 0.58), after = at(0.75, 0.95);
            check(pl->takeHasVideo() && pl->getTakeVideo() == fakeVideo && before > 0.1f && hole >= 0.0f && hole < 1e-3f && after > 0.1f,
                  "VIDEO CORRECTION: silence punched into a video take - before " + juce::String(before, 3) + ", in the correction "
                      + juce::String(hole, 5) + ", after " + juce::String(after, 3) + "; the take keeps its camera file: "
                      + juce::String((int) (pl->getTakeVideo() == fakeVideo)));
        }
        // VIDEO TRACK cuts (owner 2026-12-04): kept with the take, an undo step each, gone with the video
        {
            using ampsurd::video::Cut;
            pl->setVideoCuts({ { 0.2, 0.4, true }, { 0.5, 0.6, false } });
            const auto c1 = pl->getVideoCuts();
            const bool undone = pl->undo() && pl->getVideoCuts().empty();
            const bool redone = pl->redo() && pl->getVideoCuts() == c1;
            pl->setVideoCuts(pl->getVideoCuts()); // the same: no new step
            const bool same = pl->undo() && pl->getVideoCuts().empty() && pl->redo();
            // song <-> video time
            const double vt = pl->videoTimeOfSong(1.0), back = pl->songTimeOfVideo(vt);
            check(c1.size() == 2 && undone && redone && same && std::abs(back - 1.0) < 1e-9 && std::abs(vt - (1.0 + lead)) < 1e-9,
                  "VIDEO CUTS on the take: stored (" + juce::String((int) c1.size()) + "), UNDO " + juce::String((int) undone) + ", REDO "
                      + juce::String((int) redone) + ", an unchanged list is no step " + juce::String((int) same) + ", song <-> video time");
        }
        // OTHER PICTURES (phases 2 + 3): an angle with its uses is one undo step; removing it is another; gone with the video
        {
            using namespace ampsurd::video;
            const Angle a { juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("cam2.mov"), 0.25, Angle::camera2, "CAM 2" };
            pl->addVideoAngle(a, { { 0.1, 0.3, 7 } });
            const bool added = pl->getVideoAngles().size() == 1 && pl->getVideoUses().size() == 1 && pl->getVideoUses()[0].angle == 0;
            const bool undone = pl->undo() && pl->getVideoAngles().empty() && pl->getVideoUses().empty() && pl->getVideoCuts().size() == 2;
            const bool redone = pl->redo() && pl->getVideoAngles().size() == 1;
            const auto e = pl->getVideoEdit();
            pl->addVideoAngle(a, {}, false); // CAMERA 2 after a take: no undo step of its own
            const bool quiet = pl->getVideoAngles().size() == 2 && pl->undo() && pl->getVideoAngles().empty() && pl->redo();
            check(added && undone && redone && quiet && e.cuts.size() == 2 && e.uses.size() == 1,
                  "VIDEO OTHER PICTURES on the take: added " + juce::String((int) added) + ", UNDO " + juce::String((int) undone) + ", REDO "
                      + juce::String((int) redone) + ", without a step " + juce::String((int) quiet) + ", the edit for saving");
        }
        // RE-FILM sync: camera time of the moment PLAY started = the song position then (+ the lead), less the output latency
        {
            pl->toStart();
            pl->play();
            run(0.2, nullptr);
            const auto now = juce::Time::currentTimeMillis();
            const double v = pl->cameraTimeOfWallClock(now);
            pl->stop();
            // played 0.2 s of audio (faster than real time) from 0: the wall clock moved less, the camera time is near lead
            check(v > lead - 0.5 && v < lead + 0.6, "VIDEO RE-FILM sync: camera time of now " + juce::String(v, 3) + " s (lead " + juce::String(lead, 3) + ")");
        }
        pl->clearTake();
        const bool cleared = !pl->takeHasVideo() && pl->getVideoCuts().empty() && pl->getVideoAngles().empty() && pl->getVideoUses().empty();
        check(std::abs(a + 1.0) < 1e-9 && std::abs(b - 0.5) < 1e-9 && std::abs(c - 0.6) < 1e-9 && attached && cleared
                  && lead < 0.0 && lead > -3.0, // the take began before the (later) camera frame; tests run faster than real time
              "VIDEO: sync arithmetic (-1.0 / +0.5 / +0.6 s), a recorded take keeps its camera file (lead " + juce::String(lead, 2)
                  + " s), CLEAR TAKE drops it");
    }

    // VIDEO TRACK cuts: the arithmetic the saved video uses (VideoEdit)
    {
        using namespace ampsurd::video;
        // normalise: sorted, same kind joined, the sound cut wins over a picture-only cut, tiny ones dropped
        const auto n = normalise({ { 5.0, 6.0, true }, { 1.0, 2.0, false }, { 1.5, 3.0, false }, { 5.5, 7.0, true }, { 2.5, 4.0, true },
                                   { 9.0, 9.01, true }, { -1.0, 0.5, false } });
        // expected: [0,0.5) pic, [1,2.5) pic, [2.5,4) snd, [5,7) snd
        const bool normOk = n.size() == 4 && !n[0].withSound && std::abs(n[0].from) < 1e-9 && std::abs(n[0].to - 0.5) < 1e-9
                            && !n[1].withSound && std::abs(n[1].from - 1.0) < 1e-9 && std::abs(n[1].to - 2.5) < 1e-9
                            && n[2].withSound && std::abs(n[2].from - 2.5) < 1e-9 && std::abs(n[2].to - 4.0) < 1e-9
                            && n[3].withSound && std::abs(n[3].from - 5.0) < 1e-9 && std::abs(n[3].to - 7.0) < 1e-9;
        const bool fateOk = fateAt(n, 0.7) == Fate::keep && fateAt(n, 1.2) == Fate::black && fateAt(n, 3.0) == Fate::drop
                            && fateAt(n, 4.0) == Fate::keep && fateAt(n, 6.99) == Fate::drop && fateAt(n, 7.0) == Fate::keep;
        // output time: 1.5 s removed before 4.0, 3.5 s before 8.0; inside a cut = where the cut is
        const bool outOk = std::abs(outputTime(n, 1.0) - 1.0) < 1e-9 && std::abs(outputTime(n, 4.0) - 2.5) < 1e-9
                           && std::abs(outputTime(n, 8.0) - 4.5) < 1e-9 && std::abs(outputTime(n, 3.0) - 2.5) < 1e-9;
        // the sound: 10 s of a ramp (value = its camera time) starting 1 s before frame 0 (lead -1); cut 2.5-4 and 5-7
        const double rate = 1000.0;
        juce::AudioBuffer<float> snd(2, 10000);
        for (int i = 0; i < 10000; ++i) for (int ch = 0; ch < 2; ++ch) snd.setSample(ch, i, (float) (-1.0 + i / rate));
        double lead = -1.0;
        cutAudio(n, snd, rate, lead);
        // 3.5 s gone; at saved time t the sound is camera time: t (< 2.5), t + 1.5 (2.5 .. 3.5), t + 3.5 (>= 3.5)
        auto at = [&](double t) { return snd.getSample(0, (int) std::lround((t - lead) * rate)); };
        const bool lenOk = snd.getNumSamples() == 6500 && std::abs(lead + 1.0) < 1e-9;
        const bool mapOk = std::abs(at(1.0) - 1.0f) < 1e-3f && std::abs(at(3.0) - 4.5f) < 1e-3f && std::abs(at(4.0) - 7.5f) < 1e-3f;
        // a short fade at each join (no click): the sample right at the join is (near) 0
        const bool fadeOk = std::abs(at(2.5)) < 0.05f * 4.0f && std::abs(snd.getSample(0, (int) std::lround((2.5 - lead) * rate) - 1)) < 0.6f;
        // sound that starts inside a cut: its start moves to the cut's place
        juce::AudioBuffer<float> s2(1, 3000);
        s2.clear();
        double lead2 = 3.0; // starts at camera time 3 (inside 2.5-4)
        cutAudio(n, s2, rate, lead2);
        check(normOk && fateOk && outOk && lenOk && mapOk && fadeOk,
              "VIDEO CUTS arithmetic: normalise " + juce::String((int) normOk) + ", frame fate " + juce::String((int) fateOk) + ", saved time "
                  + juce::String((int) outOk) + ", sound cut (length " + juce::String(snd.getNumSamples()) + ", lead " + juce::String(lead, 3) + ", map "
                  + juce::String((int) mapOk) + ", fades " + juce::String((int) fadeOk) + ")");
        // a sound starting inside a cut: (3..6 s) minus 3-4 and 5-6 = 1 s left, it starts where the first cut is (2.5)
        check(s2.getNumSamples() == 1000 && std::abs(lead2 - 2.5) < 1e-9,
              "VIDEO CUTS: sound that starts inside a cut - " + juce::String(s2.getNumSamples()) + " samples left (1000), starts at "
                  + juce::String(lead2, 3) + " s (2.5)");
    }

    // OTHER PICTURES arithmetic (phases 2 + 3): uses replace what they cover; lining up by the sound; turning pictures
    {
        using namespace ampsurd::video;
        std::vector<Use> u;
        u = addUse(u, { 1.0, 5.0, 0 });
        u = addUse(u, { 2.0, 3.0, 1 });  // splits the first
        u = addUse(u, { 3.0, 4.0, 1 });  // touches the last one of angle 1: joined
        u = addUse(u, { 4.5, 6.0, -1 }); // the take's camera again: cuts back
        const bool usesOk = u.size() == 3 && u[0].angle == 0 && std::abs(u[0].to - 2.0) < 1e-9 && u[1].angle == 1 && std::abs(u[1].from - 2.0) < 1e-9
                            && std::abs(u[1].to - 4.0) < 1e-9 && u[2].angle == 0 && std::abs(u[2].from - 4.0) < 1e-9 && std::abs(u[2].to - 4.5) < 1e-9;
        const bool atOk = angleAt(u, 0.5) == -1 && angleAt(u, 1.5) == 0 && angleAt(u, 3.5) == 1 && angleAt(u, 4.2) == 0 && angleAt(u, 5.0) == -1;
        std::vector<Angle> angles { { juce::File(), 0.0, Angle::camera2, "A" }, { juce::File(), 0.0, Angle::refilm, "B" } };
        auto u2 = u;
        removeAngle(angles, u2, 0);
        const bool removeOk = angles.size() == 1 && angles[0].name == "B" && u2.size() == 1 && u2[0].angle == 0;

        // a "take" of 20 s: noise bursts (notes) at random moments; the "phone" heard it from 3.217 s on, quieter, with
        // room noise and a different tone, and started recording 1.5 s before that point in its own time
        const double rate = 8000.0;
        juce::Random rnd(7);
        std::vector<float> take((size_t) (20.0 * rate), 0.0f);
        for (int note = 0; note < 40; ++note)
        {
            const int at = rnd.nextInt((int) take.size() - 4000);
            for (int i = 0; i < 2400; ++i) take[(size_t) (at + i)] += (rnd.nextFloat() * 2.0f - 1.0f) * 0.5f * std::exp(-i / 600.0f);
        }
        const double trueOffset = 3.217 - 1.5; // phone time u = take time u + offset
        std::vector<float> phone((size_t) (12.0 * rate), 0.0f);
        float lp = 0.0f;
        for (size_t i = 0; i < phone.size(); ++i)
        {
            const double tt = (double) i / rate + trueOffset;
            const auto k = (long) std::lround(tt * rate);
            const float x = k >= 0 && k < (long) take.size() ? take[(size_t) k] : 0.0f;
            lp += 0.3f * (x - lp); // a duller sound
            phone[i] = 0.3f * lp + (rnd.nextFloat() * 2.0f - 1.0f) * 0.01f;
        }
        const auto res = findSoundOffset(take, phone, rate);
        const bool syncOk = res.found && std::abs(res.offset - trueOffset) < 0.003 && res.confidence > 0.25f;
        // unrelated sound: not sure
        std::vector<float> other((size_t) (10.0 * rate));
        for (auto& x : other) x = (rnd.nextFloat() * 2.0f - 1.0f) * 0.2f;
        const auto res2 = findSoundOffset(take, other, rate);

        // turning a 4 x 2 picture by 90: the top left pixel goes to the top right
        const uint8_t pic[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
        std::vector<uint8_t> out;
        int ow = 0, oh = 0;
        rotatePlane(pic, 4, 2, 4, 1, 90, out, ow, oh);
        const bool rot90 = ow == 2 && oh == 4 && out[1] == 1 && out[0] == 5 && out[7] == 4;
        rotatePlane(pic, 4, 2, 4, 1, 180, out, ow, oh);
        const bool rot180 = ow == 4 && oh == 2 && out[0] == 8 && out[7] == 1;
        rotatePlane(pic, 4, 2, 4, 1, 270, out, ow, oh);
        const bool rot270 = ow == 2 && oh == 4 && out[0] == 4 && out[6] == 1;
        check(usesOk && atOk && removeOk && syncOk && rot90 && rot180 && rot270 && res2.confidence < res.confidence,
              "VIDEO OTHER PICTURES arithmetic: uses " + juce::String((int) usesOk) + ", which at a time " + juce::String((int) atOk) + ", remove "
                  + juce::String((int) removeOk) + ", lined up by the sound at " + juce::String(res.offset, 4) + " s (true " + juce::String(trueOffset, 4)
                  + ", sure " + juce::String(res.confidence, 2) + "; unrelated sound: sure " + juce::String(res2.confidence, 2) + "), turned 90 / 180 / 270 "
                  + juce::String((int) rot90) + juce::String((int) rot180) + juce::String((int) rot270));
    }

    // INPUT 2 (owner 2026-11-12): a second interface input (mic, keyboard...) on its own track. GUITAR is armed by
    // default, INPUT 2 by hand. Both armed = recorded together; GUITAR off + INPUT 2 on = recorded to the guitar take.
    // INPUT 2 does not pass through AMPSURD: it is lined up without AMPSURD's latency.
    {
        pl->stop();
        pl->clearTake();
        pl->removeBacking();
        pl->toStart();
        auto run2 = [&](double seconds, const std::function<float(juce::int64)>& guitar, const std::function<float(juce::int64)>& in2) {
            const int total = (int) (seconds * sr);
            juce::AudioBuffer<float> out(2, total);
            static juce::int64 clock2 = 0;
            for (int p = 0; p < total; p += block)
            {
                const int n = std::min(block, total - p);
                juce::AudioBuffer<float> chunk(2, n);
                for (int i = 0; i < n; ++i)
                {
                    chunk.setSample(0, i, guitar ? guitar(clock2 + i) : 0.0f);
                    chunk.setSample(1, i, in2 ? in2(clock2 + i) : 0.0f);
                }
                proc->processBlock(chunk, midi);
                out.copyFrom(0, p, chunk, 0, 0, n);
                out.copyFrom(1, p, chunk, 1, 0, n);
                clock2 += n;
            }
            return out;
        };
        const bool defaults = pl->isArmed(0) && !pl->isArmed(1);
        pl->setInput2Available(true);
        const bool compOk = std::abs(pl->getCompensationMs(1) - (deviceLatency + limLat) * 1000.0 / sr) < 0.01 && pl->getCompensationMs(0) > pl->getCompensationMs(1);

        // monitoring: an armed INPUT 2 is heard, a disarmed one is not
        auto tone2 = [&](juce::int64 t) { return 0.2f * (float) std::sin(2 * juce::MathConstants<double>::pi * 440 * (double) t / sr); };
        const float heardOff = run2(0.3, nullptr, tone2).getMagnitude(0, (int) (0.2 * sr), (int) (0.1 * sr));
        pl->setArmed(1, true);
        const float heardOn = run2(0.3, nullptr, tone2).getMagnitude(0, (int) (0.2 * sr), (int) (0.1 * sr));
        // INPUT 2 MUTED (owner 2026-11-12: a mic fed back): armed but not on the speakers
        pl->setInput2Listen(false);
        const float heardMuted = run2(0.3, nullptr, tone2).getMagnitude(0, (int) (0.2 * sr), (int) (0.1 * sr));
        pl->setInput2Listen(true);
        run2(0.3, nullptr, nullptr);
        check(heardMuted < 1e-4f, "INPUT 2 MUTED: an armed INPUT 2 is not heard when LISTEN is off (" + juce::String(heardMuted, 5) + ")");

        // together: the musician plays guitar and INPUT 2 exactly on the backing clicks they hear
        check(pl->loadBacking(back48).isEmpty(), "INPUT 2: backing loaded");
        run2(0.05, nullptr, nullptr);
        pl->record();
        juce::int64 zero = -1;
        auto onClick = [&](juce::int64 clock, float v) {
            if (zero < 0) zero = clock;
            const juce::int64 heardAt = clock - zero - limLat - deviceLatency;
            return (heardAt > 0 && heardAt % 24000 == 0) ? v : 0.0f;
        };
        run2(2.6, [&](juce::int64 c) { return onClick(c, 0.3f); }, [&](juce::int64 c) { return onClick(c, 0.2f); });
        pl->stop();
        pl->renderNow();
        const bool both = pl->hasTake(0) && pl->hasTake(1) && pl->getClips(0).size() == 1 && pl->getClips(1).size() == 1;
        auto notesOf = [&](int track) {
            pl->setTakeGainDb(-100.0f, 1 - track); // the other track silent
            juce::AudioBuffer<float> b;
            int off = 0;
            pl->renderMix(false, b, off);
            pl->setTakeGainDb(0.0f, 1 - track);
            juce::String w;
            auto pk = peaks(b, 0.1f);
            bool ok = pk.size() >= 3;
            for (size_t k = 0; k < pk.size() && k < 4; ++k) { w << (pk[k] + off) << " "; ok = ok && pk[k] + off == (int) (24000 * (k + 1)); }
            return std::make_pair(ok, w);
        };
        const auto g = notesOf(0), i2 = notesOf(1);
        check(defaults && compOk && heardOff < 1e-4f && std::abs(heardOn - 0.2f) < 0.01f && both && g.first && i2.first,
              "INPUT 2 together: GUITAR armed / INPUT 2 not by default (" + juce::String((int) defaults) + "), INPUT 2 heard only when armed ("
                  + juce::String(heardOff, 4) + " / " + juce::String(heardOn, 3) + "), both tracks recorded (" + juce::String((int) both)
                  + "), notes on the clicks: guitar " + g.second + "/ INPUT 2 " + i2.second
                  + "(INPUT 2 lined up without AMPSURD's latency: " + juce::String((int) compOk) + ")");

        // one after the other: GUITAR off, INPUT 2 again (a new take) while the guitar take plays
        pl->clearTake(1);
        pl->renderNow();
        const bool guitarKept = pl->hasTake(0) && !pl->hasTake(1);
        pl->setArmed(0, false);
        pl->toStart();
        run2(0.05, nullptr, nullptr);
        pl->record();
        zero = -1;
        const auto o = run2(2.6, nullptr, [&](juce::int64 c) { return onClick(c, 0.2f); });
        pl->stop();
        pl->renderNow();
        const auto i2b = notesOf(1);
        const bool guitarSame = pl->getClips(0).size() == 1 && pl->hasTake(1);
        // what was heard while recording: backing click + the guitar take (0.5 + 0.3) at 0.5 s
        const float heardTake = std::abs(o.getSample(0, 24000 + limLat));
        check(guitarKept && guitarSame && i2b.first && std::abs(heardTake - 0.8f) < 0.03f,
              "INPUT 2 after the guitar: GUITAR disarmed keeps its take (" + juce::String((int) guitarSame) + "), heard while recording ("
                  + juce::String(heardTake, 3) + " = 0.5 + 0.3), INPUT 2 notes on the clicks " + i2b.second);

        // UNDO takes back the INPUT 2 take only; BOUNCE mixes both tracks into the backing
        proc->undo();
        pl->renderNow();
        const bool undone = pl->hasTake(0) && !pl->hasTake(1);
        proc->redo();
        pl->renderNow();
        const auto berr = pl->bounceNow();
        check(undone && berr.isEmpty() && !pl->hasAnyTake() && pl->hasBacking(),
              "INPUT 2: UNDO takes back only the INPUT 2 take; BOUNCE puts both tracks into the backing " + berr);

        // TWO PLAYERS (owner 2026-11-12): player 2 on input 2 through AMPSURD (bypassed here: their dry guitar, with
        // AMPSURD's latency) - heard, recorded on the INPUT 2 track, lined up like the guitar; player 1 on GUITAR only
        {
            pl->removeBacking();
            pl->clearTake();
            pl->renderNow();
            pl->toStart();
            setP(*proc, "twoPlayers", 1.0f);
            pl->setArmed(0, true);
            pl->setArmed(1, true);
            run2(0.1, nullptr, nullptr);
            const bool active = proc->isTwoPlayersActive() && pl->isTwoPlayers();
            const float heard2 = run2(0.3, nullptr, tone2).getMagnitude(0, (int) (0.2 * sr), (int) (0.1 * sr));
            run2(0.1, nullptr, nullptr);
            pl->toStart();
            pl->record();
            juce::int64 z = -1;
            auto hit = [&](juce::int64 clock, int every) {
                if (z < 0) z = clock;
                const juce::int64 h = clock - z - limLat - deviceLatency;
                return h > 0 && h % every == 0;
            };
            run2(2.6, [&](juce::int64 c) { return hit(c, 24000) ? 0.3f : 0.0f; }, [&](juce::int64 c) { return hit(c, 48000) ? 0.2f : 0.0f; });
            pl->stop();
            pl->renderNow();
            auto trackPeaks = [&](int track) {
                pl->setTakeGainDb(-100.0f, 1 - track); // the other track silent
                juce::AudioBuffer<float> b;
                int off = 0;
                pl->renderMix(false, b, off);
                pl->setTakeGainDb(0.0f, 1 - track);
                std::vector<int> at;
                for (auto pk : peaks(b, 0.1f)) at.push_back(pk + off);
                return std::make_pair(at, b.getNumSamples() > 0 ? b.getMagnitude(0, 0, b.getNumSamples()) : 0.0f);
            };
            const auto t0 = trackPeaks(0), t1 = trackPeaks(1);
            bool p1 = t0.first.size() >= 3 && t0.second < 0.35f, p2 = t1.first.size() >= 2 && t1.second < 0.25f;
            juce::String w0, w1;
            for (size_t k = 0; k < t0.first.size() && k < 4; ++k) { w0 << t0.first[k] << " "; if (k < 3) p1 = p1 && t0.first[k] == (int) (24000 * (k + 1)); }
            for (size_t k = 0; k < t1.first.size() && k < 3; ++k) { w1 << t1.first[k] << " "; if (k < 2) p2 = p2 && t1.first[k] == (int) (48000 * (k + 1)); }
            check(active && heard2 > 0.15f && p1 && p2,
                  "TWO PLAYERS: on (" + juce::String((int) active) + "), player 2 heard (" + juce::String(heard2, 3) + "), player 1 on GUITAR only: "
                      + w0 + "(max " + juce::String(t0.second, 2) + "), player 2 on INPUT 2, lined up like the guitar: " + w1 + "(max "
                      + juce::String(t1.second, 2) + ")");
            setP(*proc, "twoPlayers", 0.0f);
            pl->clearTake();
            pl->renderNow();
            run2(0.05, nullptr, nullptr);
        }

        // ARM while recording (owner 2026-11-12): INPUT 2 stops at 1 s and starts again at 2 s, the guitar goes on
        {
            pl->clearTake();
            pl->renderNow();
            pl->toStart();
            pl->setArmed(0, true);
            pl->setArmed(1, true);
            run2(0.1, nullptr, nullptr);
            pl->toStart();
            pl->record();
            auto steady = [](juce::int64 c) { return (float) (0.2 * std::sin((double) c * 0.05)); };
            run2(1.0, steady, steady);
            const bool off = pl->setArmed(1, false) && pl->getState() == PlayerRecorder::State::recording;
            run2(1.0, steady, steady);
            const bool on = pl->setArmed(1, true) && pl->isTrackRecording(1);
            run2(1.0, steady, steady);
            pl->stop();
            pl->renderNow();
            const auto& c0 = pl->getClips(0);
            const auto& c1 = pl->getClips(1);
            const juce::int64 tol = (juce::int64) (0.05 * sr);
            const bool guitar = c0.size() == 1 && c0[0].out - c0[0].in > (juce::int64) (2.8 * sr);
            const bool split = c1.size() == 2 && std::llabs(c1[0].out - (juce::int64) (1.0 * sr)) < tol && std::llabs(c1[1].in - (juce::int64) (2.0 * sr)) < tol;
            // everything disarmed while recording: playback goes on
            pl->toStart();
            pl->record();
            run2(0.3, nullptr, nullptr);
            pl->setArmed(0, false);
            pl->setArmed(1, false);
            const bool playing = pl->getState() == PlayerRecorder::State::playing;
            pl->stop();
            pl->setArmed(0, true);
            check(off && on && guitar && split && playing,
                  "ARM WHILE RECORDING: INPUT 2 off at 1 s / on at 2 s (" + juce::String((int) off) + juce::String((int) on) + "), its clips "
                      + (c1.size() == 2 ? juce::String(c1[0].out / sr, 2) + " s / " + juce::String(c1[1].in / sr, 2) + " s" : juce::String((int) c1.size()) + " clips")
                      + ", the guitar one clip (" + juce::String((int) guitar) + "), all off = playback goes on (" + juce::String((int) playing) + ")");
            pl->clearTake();
            pl->renderNow();
            run2(0.05, nullptr, nullptr);
        }

        // keys: R and Ctrl+R start recording, Space stops it
        {
            pl->removeBacking();
            pl->clearTake();
            pl->setArmed(0, true);
            pl->setArmed(1, false);
            pl->toStart();
            std::unique_ptr<juce::AudioProcessorEditor> ed(proc->createEditor());
            using S = PlayerRecorder::State;
            const bool ctrlR = ed->keyPressed(juce::KeyPress('r', juce::ModifierKeys::commandModifier, 0)) && pl->getState() == S::recording;
            run2(0.3, tone2, nullptr);
            const bool spaceStops = ed->keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)) && pl->getState() == S::stopped;
            pl->renderNow();
            const bool recorded = pl->hasTake(0);
            pl->clearTake();
            pl->renderNow();
            const bool rKey = ed->keyPressed(juce::KeyPress('r', {}, 'r')) && pl->getState() == S::recording;
            run2(0.3, tone2, nullptr);
            const bool spaceStops2 = ed->keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)) && pl->getState() == S::stopped;
            check(ctrlR && spaceStops && recorded && rKey && spaceStops2,
                  "KEYS: Ctrl+R and R start recording, Space stops it (" + juce::String((int) ctrlR) + juce::String((int) spaceStops)
                      + juce::String((int) recorded) + juce::String((int) rKey) + juce::String((int) spaceStops2) + ")");
            ed.reset();
        }
        pl->setInput2Available(false);
        pl->clearTake();
        pl->renderNow();
    }

    // SCREEN BOX (owner 2026-11-12): the platform-independent part - when / where the box is, the picture maths
    {
        namespace sc = ampsurd::screen;
        std::vector<sc::BoxKey> keys { { 1.0, true, { 0.6f, 0.6f, 0.3f, 0.3f } }, { 3.0, false, { 0.6f, 0.6f, 0.3f, 0.3f } },
                                       { 4.0, true, { 0.1f, 0.1f, 0.2f, 0.2f } } };
        const bool timing = !sc::boxAt(keys, 0.5).visible && sc::boxAt(keys, 2.0).visible && !sc::boxAt(keys, 3.5).visible
                            && sc::boxAt(keys, 5.0).visible && juce::exactlyEqual(sc::boxAt(keys, 5.0).rect.getX(), 0.1f);
        // a 4:3 camera in a 16:9 preview: the picture covers x 0.125 .. 0.875; a box in the right black bar moves inside
        const auto b = sc::boxInPicture({ 0.75f, 0.0f, 0.25f, 0.25f }, 16.0 / 9.0, 640, 480);
        const bool inside = !b.isEmpty() && b.getRight() <= 640 && b.getBottom() <= 480 && b.getX() % 2 == 0 && b.getWidth() % 2 == 0
                            && std::abs(b.getWidth() - 212) <= 2 && b.getY() == 0;
        // colours: white / black / red into NV12 (BT.601 limited range)
        uint8_t px[2 * 2 * 4];
        auto conv = [&](uint8_t B, uint8_t G, uint8_t R, uint8_t& Y, uint8_t& U, uint8_t& V) {
            for (int i = 0; i < 4; ++i) { px[i * 4] = B; px[i * 4 + 1] = G; px[i * 4 + 2] = R; px[i * 4 + 3] = 255; }
            uint8_t y[4], uv[2];
            sc::bgraToNv12(px, 2, 2, 8, y, 2, uv, 2);
            Y = y[0]; U = uv[0]; V = uv[1];
        };
        uint8_t Y, U, V, Y2, U2, V2, Y3, U3, V3;
        conv(255, 255, 255, Y, U, V);
        conv(0, 0, 0, Y2, U2, V2);
        conv(0, 0, 255, Y3, U3, V3);
        const bool colours = Y == 235 && U == 128 && V == 128 && Y2 == 16 && U2 == 128 && V2 == 128 && std::abs(Y3 - 82) <= 1 && V3 > 230 && U3 < 110;
        // area average: a 0 / 255 checkerboard scaled to half size is mid grey
        uint8_t chk[16], half[4];
        for (int i = 0; i < 16; ++i) chk[i] = (uint8_t) (((i % 4) + (i / 4)) % 2 ? 255 : 0);
        sc::scalePlane(chk, 4, 4, 4, half, 2, 2, 2, 1);
        // not a whole number (owner 2026-12-24, review): 1-pixel stripes scaled by 1.5 (a 4K screen in a 2560 video) stay
        // an even grey - before, every other picture column took a single stripe and thin text flickered
        std::vector<uint8_t> stripes(12 * 6), smaller(8 * 4, 7);
        for (int i = 0; i < 12 * 6; ++i) stripes[(size_t) i] = (uint8_t) ((i % 12) % 3 == 1 ? 255 : 0);
        sc::scalePlane(stripes.data(), 12, 6, 12, smaller.data(), 8, 4, 8, 1);
        bool even = true;
        for (auto v : smaller) even = even && v == 85;
        std::vector<uint8_t> grad(7 * 5 * 4), g2(3 * 2 * 4);
        for (size_t i = 0; i < grad.size(); ++i) grad[i] = (uint8_t) (i * 3 % 256);
        sc::scalePlane(grad.data(), 7, 5, 28, g2.data(), 3, 2, 12, 4); // (4 channels, odd sizes: no crash, values in range)
        const bool average = half[0] == 128 && half[3] == 128 && even;
        // the box drawn into a camera frame: outside unchanged, a light frame, the screen picture inside
        const int cw = 320, ch = 240, sw = 160, sh = 90;
        std::vector<uint8_t> camY((size_t) (cw * ch), 100), camUV((size_t) (cw * ch / 2), 128), scrY((size_t) (sw * sh), 50), scrUV((size_t) (sw * sh / 2), 128);
        const juce::Rectangle<int> box { 200, 140, 100, 80 };
        sc::drawBoxNv12(camY.data(), cw, camUV.data(), cw, cw, ch, scrY.data(), sw, scrUV.data(), sw, sw, sh, box);
        const auto pic = sc::fitInBox(box, sw, sh);
        const bool drawn = camY[(size_t) (10 * cw + 10)] == 100 && camY[(size_t) (140 * cw + 200)] == 200
                           && camY[(size_t) (pic.getCentreY() * cw + pic.getCentreX())] == 50 && std::abs(pic.getWidth() * 9 - pic.getHeight() * 16) < 40;
        const auto rs = sc::recordSize(2560, 1440);
        check(timing && inside && colours && average && drawn && rs.x == 1920 && rs.y == 1088,
              "SCREEN BOX maths: box shown / hidden at its times (" + juce::String((int) timing) + "), kept inside a 4:3 picture ("
                  + b.toString() + "), colours to NV12 (" + juce::String(Y) + "/" + juce::String(Y2) + "/" + juce::String(Y3) + "), area average "
                  + juce::String(half[0]) + ", box drawn (" + juce::String((int) drawn) + "), screen recorded at " + juce::String(rs.x) + " x " + juce::String(rs.y));
    }
    // CAMERA SWITCH during a take (owner 2026-12-02): which camera file plays when, and a later camera of another shape
    // fitted into the first camera's picture (NV12, as the Windows save does it: black around, centred)
    {
        namespace sc = ampsurd::screen;
        const std::vector<sc::CameraPart> parts { { juce::File(), 12.5 }, { juce::File(), 40.0 } };
        const bool which = sc::partAt(parts, 0.0) == 0 && sc::partAt(parts, 12.49) == 0 && sc::partAt(parts, 12.5) == 1 && sc::partAt(parts, 39.9) == 1
                           && sc::partAt(parts, 41.0) == 2 && sc::partAt({}, 99.0) == 0;
        sc::Overlay a, b;
        b.cameraParts = parts;
        const bool kept = !(a == b) && b.cameraParts.size() == 2; // part of the take's undo state
        const int w = 320, h = 180, pw = 160, ph = 120; // the take 16:9, the later camera 4:3
        std::vector<uint8_t> pic((size_t) pw * ph * 3 / 2), canvas;
        std::fill(pic.begin(), pic.begin() + pw * ph, (uint8_t) 200);         // Y
        std::fill(pic.begin() + pw * ph, pic.end(), (uint8_t) 90);            // UV
        canvas.assign((size_t) w * h, 16);
        canvas.resize((size_t) w * h * 3 / 2, 128);
        const auto r = sc::fitInArea({ 0, 0, w, h }, pw, ph);
        sc::scaleBilinear(pic.data(), pw, ph, pw, canvas.data() + (size_t) r.getY() * w + (size_t) r.getX(), r.getWidth(), r.getHeight(), w, 1);
        sc::scaleBilinear(pic.data() + (size_t) pw * ph, pw / 2, ph / 2, pw, canvas.data() + (size_t) w * h + (size_t) (r.getY() / 2) * w + (size_t) r.getX(),
                          r.getWidth() / 2, r.getHeight() / 2, w, 2);
        const uint8_t* uv = canvas.data() + (size_t) w * h;
        const bool fitted = r.getHeight() == h && std::abs(r.getWidth() - 240) <= 2 && r.getX() % 2 == 0
                            && canvas[(size_t) (h / 2) * w + w / 2] == 200 && canvas[(size_t) (h / 2) * w + 5] == 16 && canvas[(size_t) (h / 2) * w + w - 5] == 16
                            && uv[(size_t) (h / 4) * w + w / 2] == 90 && uv[(size_t) (h / 4) * w + 4] == 128 && uv[(size_t) (h / 4) * w + w - 4] == 128;
        check(which && kept && fitted, "CAMERA SWITCH maths: camera file by time (" + juce::String((int) which) + "), kept with the take ("
                                           + juce::String((int) kept) + "), a 4:3 camera fitted into a 16:9 take " + r.toString() + " ("
                                           + juce::String((int) fitted) + ")");
    }
    // the saved video's size (owner 2026-11-12: SWAP looked blown up) and smooth scaling
    {
        namespace sc = ampsurd::screen;
        sc::Overlay ov;
        ov.file = juce::File::getCurrentWorkingDirectory();
        sc::BoxKey k;
        k.visible = true;
        ov.keys = { k };
        const auto boxOnly = sc::outputSize(640, 480, &ov, 1080);
        ov.keys[0].swapped = true;
        const auto swapped = sc::outputSize(640, 480, &ov, 1080), wide = sc::outputSize(1280, 720, &ov, 1080), hd = sc::outputSize(1920, 1080, &ov, 1080);
        const auto rs = sc::recordSize(2560, 1440), light = sc::recordSize(1920, 1080, true);
        // a ramp scaled up 4x stays a smooth ramp (no steps of 4)
        std::vector<uint8_t> src(16), dst(64);
        for (int i = 0; i < 16; ++i) src[(size_t) i] = (uint8_t) (i * 16);
        sc::scaleBilinear(src.data(), 16, 1, 16, dst.data(), 64, 1, 64, 1);
        int maxStep = 0;
        for (int i = 9; i < 55; ++i) maxStep = std::max(maxStep, std::abs((int) dst[(size_t) i + 1] - (int) dst[(size_t) i]));
        check(boxOnly == juce::Point<int>(640, 480) && swapped == juce::Point<int>(1440, 1080) && wide == juce::Point<int>(1920, 1080)
                  && hd == juce::Point<int>(1920, 1080) && rs == juce::Point<int>(1920, 1088) && light == juce::Point<int>(1280, 720) && maxStep <= 5,
              "VIDEO SIZE: box only = the camera's size, with SWAP 640x480 -> " + juce::String(swapped.x) + "x" + juce::String(swapped.y) + ", 1280x720 -> "
                  + juce::String(wide.x) + "x" + juce::String(wide.y) + "; the screen recorded at " + juce::String(rs.x) + "x" + juce::String(rs.y)
                  + " (the slow GDI way: " + juce::String(light.x) + "x" + juce::String(light.y) + ")" + "; scaling up is smooth (largest step " + juce::String(maxStep) + ")");
    }
    // SCREEN SHAPE (owner 2026-12-19: the saved video "squashed a bit", lines and letters partly missing): the screen is
    // recorded in its own shape - a 1080p screen 1:1 in a 1920 x 1088 frame (4 black rows above / below), never squashed
    // into 1072 rows - and with SWAP drawn 1:1 into the saved picture
    {
        namespace sc = ampsurd::screen;
        bool ok = true;
        juce::String info;
        for (auto [w, h] : { std::pair<int, int> { 1920, 1080 }, { 2560, 1440 }, { 1920, 1200 }, { 3840, 2160 }, { 1366, 768 }, { 3440, 1440 }, { 1512, 982 } })
        {
            const auto c = sc::recordContent(w, h), c2 = sc::recordContent(w, h, true);
            const auto r = sc::recordSize(w, h), r2 = sc::recordSize(w, h, true);
            for (auto [cc, rr] : { std::pair { c, r }, std::pair { c2, r2 } })
            {
                const double shapeErr = std::abs((double) cc.getWidth() / cc.getHeight() / ((double) w / h) - 1.0);
                ok = ok && rr.x % 16 == 0 && rr.y % 16 == 0 && cc.getRight() <= rr.x && cc.getBottom() <= rr.y && rr.x - cc.getWidth() < 16
                     && rr.y - cc.getHeight() < 16 && shapeErr < 0.003 && cc.getX() % 2 == 0 && cc.getY() % 2 == 0;
            }
            info << w << "x" << h << " -> " << c.getWidth() << "x" << c.getHeight() << " in " << r.x << "x" << r.y << "; ";
        }
        const auto hd = sc::recordContent(1920, 1080);
        ok = ok && hd == juce::Rectangle<int>(0, 4, 1920, 1080);
        // SWAP with a 1280 x 720 camera: the saved picture is 1088 high, so the 1920 x 1088 screen frame is drawn 1:1
        sc::Overlay ov;
        ov.file = juce::File::getCurrentWorkingDirectory();
        sc::BoxKey k;
        k.swapped = true;
        ov.keys = { k };
        const auto out = sc::outputSize(1280, 720, &ov, 1088);
        const auto pic = sc::fitInArea({ 0, 0, out.x, out.y }, 1920, 1088);
        ok = ok && pic.getWidth() == 1920 && pic.getHeight() == 1088;
        // the same size = a copy: every 1-pixel line kept
        std::vector<uint8_t> a(64 * 48), b(64 * 48, 0);
        for (size_t i = 0; i < a.size(); ++i) a[i] = (uint8_t) ((i * 37) & 255);
        sc::scalePlane(a.data(), 64, 48, 64, b.data(), 64, 48, 64, 1);
        ok = ok && a == b;
        check(ok, "SCREEN SHAPE: kept when recorded (" + info.trim() + "), SWAP with a 720p camera saved " + juce::String(out.x) + "x"
                      + juce::String(out.y) + " with the screen 1:1, same size = an exact copy");
    }
    // SWAP (owner 2026-11-12): the screen large and the camera in the box; box hidden = the screen alone
    {
        namespace sc = ampsurd::screen;
        const int cw = 320, ch = 180, sw = 160, sh = 90;
        auto camFrame = [&] { std::vector<uint8_t> f((size_t) (cw * ch * 3 / 2), 128); std::fill_n(f.begin(), cw * ch, (uint8_t) 100); return f; };
        std::vector<uint8_t> scr((size_t) (sw * sh * 3 / 2), 128), scratch;
        std::fill_n(scr.begin(), sw * sh, (uint8_t) 50);
        sc::BoxKey k;
        k.visible = true;
        k.swapped = true;
        k.rect = { 0.5f, 0.5f, 0.4f, 0.4f };
        auto f = camFrame();
        const bool did = sc::composeNv12(k, 16.0 / 9.0, f.data(), cw, ch, scr.data(), sw, sh, scratch);
        const auto box = sc::boxInPicture(k.rect, 16.0 / 9.0, cw, ch);
        const bool swappedOk = did && f[(size_t) (10 * cw + 10)] == 50 // the screen everywhere outside the box
                               && f[(size_t) (box.getCentreY() * cw + box.getCentreX())] == 100; // the camera in the box
        k.visible = false;
        auto f2 = camFrame();
        sc::composeNv12(k, 16.0 / 9.0, f2.data(), cw, ch, scr.data(), sw, sh, scratch);
        const bool screenOnly = f2[(size_t) (box.getCentreY() * cw + box.getCentreX())] == 50;
        k.swapped = false;
        auto f3 = camFrame();
        const bool untouched = !sc::composeNv12(k, 16.0 / 9.0, f3.data(), cw, ch, scr.data(), sw, sh, scratch) && f3[0] == 100;
        sc::Overlay ov;
        ov.file = juce::File::getCurrentWorkingDirectory();
        ov.keys = { k };
        const bool unused = !ov.isUsed();
        ov.keys[0].swapped = true;
        const bool used = ov.isUsed();
        check(swappedOk && screenOnly && untouched && unused && used,
              "SCREEN SWAP: screen large + camera in the box (" + juce::String((int) swappedOk) + "), box hidden = screen alone ("
                  + juce::String((int) screenOnly) + "), neither = camera unchanged (" + juce::String((int) untouched) + "), SWAP alone counts as used ("
                  + juce::String((int) (unused && used)) + ")");
    }

    // BOX SHAPE (owner 2026-11-13): a 16:9 box seen in a wide preview stays 16:9 in the video, even when the window has
    // another shape when the take is saved (each box state keeps its own preview shape)
    {
        namespace sc = ampsurd::screen;
        const double wide = 2.4;                       // the preview area when the box state was taken (maximised)
        const float bw = 0.3f, bh = (float) (bw * wide / (16.0 / 9.0)); // a 16:9 box in that area's units
        const auto withOwn = sc::boxInPicture({ 0.6f, 0.5f, bw, bh }, wide, 1920, 1080);
        sc::BoxKey k;
        k.visible = true;
        k.rect = { 0.6f, 0.5f, bw, bh };
        k.aspect = wide;
        const int cw = 320, ch = 180, sw = 160, sh = 90;
        std::vector<uint8_t> f((size_t) (cw * ch * 3 / 2), 128), scr((size_t) (sw * sh * 3 / 2), 128), scratch;
        std::fill_n(f.begin(), cw * ch, (uint8_t) 100);
        std::fill_n(scr.begin(), sw * sh, (uint8_t) 200);
        sc::composeNv12(k, 1.5 /* the window's shape at saving: another one */, f.data(), cw, ch, scr.data(), sw, sh, scratch);
        int x0 = cw, x1 = -1, y0 = ch, y1 = -1;
        for (int y = 0; y < ch; ++y)
            for (int x = 0; x < cw; ++x)
                if (f[(size_t) (y * cw + x)] != 100) { x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y); }
        const double drawn = x1 > x0 ? (double) (x1 - x0 + 1) / (double) (y1 - y0 + 1) : 0.0;
        const double own = withOwn.getHeight() > 0 ? (double) withOwn.getWidth() / withOwn.getHeight() : 0.0;
        check(std::abs(own - 16.0 / 9.0) < 0.08 && std::abs(drawn - 16.0 / 9.0) < 0.15,
              "BOX SHAPE: a 16:9 box in a wide preview is " + juce::String(own, 2) + " in the video; drawn with another window shape at saving: "
                  + juce::String(drawn, 2) + " (16:9 = 1.78)");
    }

    // PROJECTS (owner 2026-12-09): the player's whole state saved as a file and opened again - in a new player (as
    // after a restart) and after NEW PROJECT the same backing, clips, levels and video edits come back; a missing file
    // is named
    {
        const auto wav = writeWav(tmp.getChildFile("project_take.wav"), 48000, clicks(48000, 3.0));
        juce::ValueTree t("AMPSURD_PROJECT");
        t.setProperty("rate", 48000.0, nullptr);
        t.setProperty("backing", wav.getFullPathName(), nullptr);
        t.setProperty("backingGainDb", -3.0, nullptr);
        t.setProperty("backingPan", 0.25, nullptr);
        juce::ValueTree tr("TRACK");
        tr.setProperty("index", 0, nullptr);
        tr.setProperty("gainDb", -7.5, nullptr);
        juce::ValueTree c("CLIP");
        c.setProperty("file", wav.getFullPathName(), nullptr);
        c.setProperty("fileStart", "24000", nullptr);
        c.setProperty("fileLength", "144000", nullptr);
        c.setProperty("in", "48000", nullptr);
        c.setProperty("out", "120000", nullptr);
        tr.appendChild(c, nullptr);
        t.appendChild(tr, nullptr);
        juce::ValueTree cut("CUT");
        cut.setProperty("from", 1.0, nullptr);
        cut.setProperty("to", 1.5, nullptr);
        cut.setProperty("withSound", false, nullptr);
        t.appendChild(cut, nullptr);
        PlayerRecorder a;
        a.prepare(96000.0, 512); // another rate than the project's: the positions are converted
        const auto err = a.openProject(t);
        a.renderNow();
        const auto& cl = a.getClips(0);
        const bool opened = err.isEmpty() && a.hasBacking() && cl.size() == 1 && cl[0].fileStart == 48000 && cl[0].in == 96000 && cl[0].out == 240000
                            && std::abs(a.getTakeGainDb(0) + 7.5f) < 1e-4f && std::abs(a.getBackingPan() - 0.25f) < 1e-4f && a.hasTake();
        const auto xml = a.getProject().toXmlString();
        a.newProject();
        const bool emptied = a.isEmptyProject();
        auto parsed = juce::parseXML(xml);
        const auto err2 = parsed != nullptr ? a.openProject(juce::ValueTree::fromXml(*parsed)) : juce::String("not parsed");
        a.renderNow();
        const bool same = err2.isEmpty() && a.getProject().toXmlString() == xml;
        const bool undo = a.undo() && a.isEmptyProject();
        auto broken = t.createCopy();
        broken.getChildWithName("TRACK").getChild(0).setProperty("file", tmp.getChildFile("gone.wav").getFullPathName(), nullptr);
        PlayerRecorder b;
        b.prepare(48000.0, 512);
        const auto err3 = b.openProject(broken);
        b.renderNow();
        const bool named = err3.contains("gone.wav") && b.getClips(0).empty() && b.hasBacking();
        const auto files = PlayerRecorder::projectFiles(t);
        check(opened && emptied && same && undo && named && files.size() == 1,
              "PROJECTS: opened in a new player (48 kHz project at 96 kHz: clip at 1.0-2.5 s kept its times), VOL -7.5 dB, balance 25 %; "
              "NEW PROJECT emptied it, opened again identical, Ctrl+Z goes back; a missing take is named (\"" + err3 + "\") and the rest opens");
    }
    proc.reset();
    tmp.deleteRecursively();
    // CAMERA PICTURE CHECK (owner 2026-12-07): one flat colour = no video (DroidCam green, covered lens black); a real
    // scene - even a dark room or a green backdrop - has noise and is not flat
    {
        juce::Random rnd(7);
        auto make = [&](juce::Colour base, int noise) {
            juce::Image im(juce::Image::ARGB, 640, 480, false, juce::SoftwareImageType());
            juce::Image::BitmapData bd(im, juce::Image::BitmapData::writeOnly);
            for (int y = 0; y < 480; ++y)
                for (int x = 0; x < 640; ++x)
                {
                    auto v = [&](juce::uint8 c) { return (juce::uint8) juce::jlimit(0, 255, (int) c + (noise > 0 ? rnd.nextInt(2 * noise + 1) - noise : 0)); };
                    bd.setPixelColour(x, y, juce::Colour(v(base.getRed()), v(base.getGreen()), v(base.getBlue())));
                }
            return im;
        };
        juce::Colour c;
        const bool green = ampsurd::video::isFlatPicture(make(juce::Colour(0, 135, 0), 0), c) && ampsurd::video::flatColourName(c) == "green";
        const bool black = ampsurd::video::isFlatPicture(make(juce::Colour(16, 16, 16), 1), c) && ampsurd::video::flatColourName(c) == "black";
        const bool dark = !ampsurd::video::isFlatPicture(make(juce::Colour(20, 18, 22), 12), c);
        const bool backdrop = !ampsurd::video::isFlatPicture(make(juce::Colour(40, 170, 60), 10), c);
        check(green && black && dark && backdrop, "CAMERA PICTURE CHECK: flat green " + juce::String((int) green) + ", flat black "
              + juce::String((int) black) + ", dark noisy room not flat " + juce::String((int) dark) + ", green backdrop not flat "
              + juce::String((int) backdrop));
    }

    // SAVED VIDEO SOUND (owner 2026-12-09): a video's sound read piece by piece (the decoder jumps only to whole
    // pieces, like a real one to a key point) comes out sample-exact at any position, and plays through the player
    {
        struct Ramp final : ampsurd::video::StreamedSoundReader
        {
            Ramp() : StreamedSoundReader(48000.0, 2, 20.0) {}
            juce::int64 pos = 0;
            int jumps = 0;
            bool jumpTo(double t) override { pos = (juce::int64) (t * 48000.0) / 1000 * 1000; ++jumps; return true; }
            bool decodeMore(std::vector<float>& out, double& t) override
            {
                if (pos >= lengthInSamples) return false;
                t = (double) pos / 48000.0;
                out.resize(2000);
                for (int i = 0; i < 1000; ++i) { out[(size_t) i * 2] = (float) (pos + i) * 1.0e-6f; out[(size_t) i * 2 + 1] = -(float) (pos + i) * 1.0e-6f; }
                pos += 1000;
                return true;
            }
        };
        Ramp r;
        juce::AudioBuffer<float> b(2, 512);
        bool exact = true;
        for (juce::int64 at : { (juce::int64) 0, (juce::int64) 512, (juce::int64) 100037, (juce::int64) 50, (juce::int64) 562 })
        {
            r.read(&b, 0, 512, at, true, true);
            for (int i = 0; i < 512; ++i)
                exact = exact && std::abs(b.getSample(0, i) - (float) (at + i) * 1.0e-6f) < 1e-7f && std::abs(b.getSample(1, i) + (float) (at + i) * 1.0e-6f) < 1e-7f; // a sample off is 1e-6
        }
        PlayerRecorder pr;
        pr.prepare(48000.0, 512);
        const bool started = pr.playFileSound(std::make_unique<Ramp>(), 1.0).isEmpty() && pr.isFileSoundPlaying();
        std::vector<double> L(512), R(512);
        double worst = 0.0;
        const int lat = pr.getLimiterLatency();
        for (int blk = 0; blk < 20; ++blk)
        {
            std::fill(L.begin(), L.end(), 0.0);
            std::fill(R.begin(), R.end(), 0.0);
            pr.process(L.data(), R.data(), 512, 0);
            for (int i = 0; i < 512; ++i)
            {
                const juce::int64 k = (juce::int64) blk * 512 + i - lat; // the limiter's look-ahead delays it
                if (k < 0) continue;
                worst = std::max(worst, std::abs(L[(size_t) i] - (48000.0 + (double) k) * 1.0e-6));
            }
        }
        const double pos = pr.getFileSoundSeconds();
        pr.stopFileSound();
        double after = 0.0;
        for (int blk = 0; blk < 4; ++blk)
        {
            std::fill(L.begin(), L.end(), 0.0);
            std::fill(R.begin(), R.end(), 0.0);
            pr.process(L.data(), R.data(), 512, 0);
            if (blk >= 1) for (auto x : L) after = std::max(after, std::abs(x));
        }
        check(exact && started && worst < 1e-6 && std::abs(pos - (1.0 + 20.0 * 512.0 / 48000.0)) < 1e-6 && after < 1e-9,
              "SAVED VIDEO SOUND: read exactly at 0 / 512 / 100037 / back to 50 (" + juce::String(r.jumps) + " jumps); played from 1 s through the player (largest difference "
              + juce::String(worst, 9) + "), position " + juce::String(pos, 4) + " s, silent after STOP (" + juce::String(after, 9) + ")"
              + (exact ? "" : " [read not exact]") + (started ? "" : " [did not start]"));
    }
    // OWN VIDEO PLAYER: which file is shown when
    {
        std::vector<ampsurd::ui::VideoView::Segment> segs { { 0.0, 9.18, juce::File("/a.wmv"), 0.0 }, { 9.18, 2100.0, juce::File("/b.wmv"), 9.18 } };
        const auto* s1 = ampsurd::ui::VideoView::segmentAt(segs, 5.0);
        const auto* s2 = ampsurd::ui::VideoView::segmentAt(segs, 600.0);
        const auto* s3 = ampsurd::ui::VideoView::segmentAt(segs, 2200.0);
        check(s1 != nullptr && s1->file.getFileName() == "a.wmv" && s2 != nullptr && s2->file.getFileName() == "b.wmv" && 600.0 - s2->start > 590.0 && s3 == nullptr,
              "OWN VIDEO PLAYER: after a camera switch at 9.18 s, 10:00 shows the second camera at its 9:50.82");
    }


    // CLIPS (owner 2026-12-10, "like Clipchamp"): split with S, move linked or alone, trim, fades in 0.5 s steps
    {
        namespace ar = ampsurd::arrange;
        auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("ampsurd_clips_test");
        dir.deleteRecursively();
        dir.createDirectory();
        const auto fa = dir.getChildFile("a.mp4"), fb = dir.getChildFile("b.mp4");
        fa.replaceWithText("x");
        fb.replaceWithText("x");
        ar::Arrangement a;
        ar::addVideo(a, { fa, 10.0, true, true }, 0.0);
        const bool added = a.clips.size() == 2 && ar::isLinked(a, 0) && ar::group(a, 0).size() == 2 && std::abs(a.length() - 10.0) < 1e-9;
        // S with nothing selected: both lanes cut at 4 s; the left pair and the right pair each stay linked
        const int cut = ar::split(a, 4.0, -1);
        bool splitOk = cut == 2 && a.clips.size() == 4;
        int rightPic = -1, rightSnd = -1;
        for (int k = 0; k < (int) a.clips.size(); ++k)
            if (std::abs(a.clips[(size_t) k].at - 4.0) < 1e-9) (a.clips[(size_t) k].lane == ar::picture ? rightPic : rightSnd) = k;
        splitOk = splitOk && rightPic >= 0 && rightSnd >= 0 && std::abs(a.clips[(size_t) rightPic].in - 4.0) < 1e-9
                  && a.clips[(size_t) rightPic].link == a.clips[(size_t) rightSnd].link && a.clips[(size_t) rightPic].link != a.clips[0].link;
        // a split right at an edge does nothing
        splitOk = splitOk && ar::split(a, 4.0 + ar::kMinClip * 0.5, rightPic) == 0;
        // move the right picture: its sound comes along; past 0 it stops at 0
        ar::move(a, rightPic, 3.0, true);
        const bool movedTogether = std::abs(a.clips[(size_t) rightPic].at - 7.0) < 1e-9 && std::abs(a.clips[(size_t) rightSnd].at - 7.0) < 1e-9;
        ar::move(a, rightPic, -100.0, false); // alone (Alt): only the picture
        const bool movedAlone = std::abs(a.clips[(size_t) rightPic].at) < 1e-9 && std::abs(a.clips[(size_t) rightSnd].at - 7.0) < 1e-9;
        ar::move(a, rightPic, 7.0, false);
        // trim: the start cannot go before the video's start, the end not past its end, at least kMinClip long
        ar::trimStart(a, rightPic, 0.0, true); // wants 3 s more than there is before 4 s of the video... limited by in >= 0 and at >= 0
        const bool trimIn = std::abs(a.clips[(size_t) rightPic].in) < 1e-9 && std::abs(a.clips[(size_t) rightPic].at - 3.0) < 1e-9
                            && std::abs(a.clips[(size_t) rightSnd].at - 3.0) < 1e-9;
        ar::trimEnd(a, rightPic, 100.0, true);
        const bool trimOut = std::abs(a.clips[(size_t) rightPic].out - 10.0) < 1e-9;
        ar::trimEnd(a, rightPic, -5.0, true);
        const bool trimMin = std::abs(a.clips[(size_t) rightPic].length() - ar::kMinClip) < 1e-9;
        ar::trimEnd(a, rightPic, 100.0, true);
        // fades: 0.5 s steps (0.7 -> 0.5), level halfway through the fade 0.5
        ar::setFade(a, rightPic, true, 0.7, true);
        const auto& rp = a.clips[(size_t) rightPic];
        const bool fades = std::abs(rp.fadeIn - 0.5) < 1e-9 && std::abs(a.clips[(size_t) rightSnd].fadeIn - 0.5) < 1e-9
                           && std::abs(ar::level(rp, rp.at + 0.25) - 0.5) < 1e-9 && std::abs(ar::level(rp, rp.at + 2.0) - 1.0) < 1e-9;
        // overlap: the later clip is on top; bringToTop puts the first one over it
        const int topAt3_5 = ar::topPictureAt(a, 3.5);
        const int newIdx = ar::bringToTop(a, 0, true);
        const bool topOk = topAt3_5 == rightPic && ar::topPictureAt(a, 3.5) == newIdx && a.clips[(size_t) newIdx].lane == ar::picture
                           && std::abs(a.clips[(size_t) newIdx].at) < 1e-9;
        // the player's pieces cover the whole timeline
        const auto pieces = ar::pictureTimeline(a);
        const bool piecesOk = !pieces.empty() && std::abs(pieces.front().from) < 1e-9 && std::abs(pieces.back().to - a.length()) < 1e-9;
        // unlink / link, remove alone leaves the partner unlinked
        auto u = a;
        ar::unlink(u, newIdx);
        const bool unlinked = !ar::isLinked(u, newIdx) && ar::linkWithOther(u, newIdx) && ar::isLinked(u, newIdx);
        auto r = a;
        ar::remove(r, newIdx, false);
        bool partnerFree = r.clips.size() == 3;
        for (const auto& c : r.clips) if (std::abs(c.at) < 1e-9 && c.lane == ar::sound) partnerFree = partnerFree && c.link < 0;
        auto r2 = a;
        ar::remove(r2, newIdx, true);
        const bool removedGroup = r2.clips.size() == 2;
        // snapping: a clip dragged near another's edge lands on it
        const double snapped = ar::snapMove(a, rightPic, 0.04, 0.1, -1.0, true); // its start 3.0 -> near nothing; end 13 -> ...
        juce::ignoreUnused(snapped);
        ar::Arrangement s2;
        ar::addVideo(s2, { fa, 5.0, true, false }, 0.0);
        ar::addVideo(s2, { fb, 5.0, true, false }, 6.0);
        const double sn = ar::snapMove(s2, 1, -0.95, 0.1, -1.0, true); // 6 - 0.95 = 5.05 -> snaps to 5.0
        const bool snapOk = std::abs(sn + 1.0) < 1e-9;
        // project: back the same; a missing file is named and its clips left out
        const auto tree = ar::toTree(a);
        const bool round = ar::fromTree(tree) == a;
        fb.deleteFile();
        juce::StringArray missing;
        const auto back = ar::fromTree(ar::toTree(s2), &missing);
        const bool missOk = missing.contains("b.mp4") && back.clips.size() == 1;
        check(added && splitOk && movedTogether && movedAlone && trimIn && trimOut && trimMin && fades && topOk && piecesOk && unlinked && partnerFree
                  && removedGroup && snapOk && round && missOk,
              "CLIPS: S splits both lanes (pairs stay linked), move linked / alone (stops at 0), trim within the video (min 0.1 s), fade 0.7 -> 0.5 s, "
              "top clip, unlink / link, delete, snapping 5.05 -> 5.0, project round trip, missing file named"
                  + juce::String(added ? "" : " [add]") + (splitOk ? "" : " [split]") + (movedTogether ? "" : " [move]") + (movedAlone ? "" : " [alone]")
                  + (trimIn ? "" : " [trimIn]") + (trimOut ? "" : " [trimOut]") + (trimMin ? "" : " [trimMin]") + (fades ? "" : " [fades]")
                  + (topOk ? "" : " [top]") + (piecesOk ? "" : " [pieces]") + (unlinked ? "" : " [link]") + (partnerFree ? "" : " [partner]")
                  + (removedGroup ? "" : " [remove]") + (snapOk ? "" : " [snap]") + (round ? "" : " [tree]") + (missOk ? "" : " [missing]"));

        // THE TIMELINE'S SOUND: clips mixed, fades, gaps silent, another rate resampled
        struct Const final : juce::AudioFormatReader
        {
            Const(float v, double rate) : juce::AudioFormatReader(nullptr, "const"), value(v)
            {
                sampleRate = rate;
                numChannels = 1;
                bitsPerSample = 32;
                usesFloatingPointData = true;
                lengthInSamples = (juce::int64) (rate * 100.0);
            }
            bool readSamples(int* const* d, int nd, int off, juce::int64 start, int n) override
            {
                for (int c = 0; c < nd; ++c)
                    if (d[c] != nullptr)
                        for (int i = 0; i < n; ++i) reinterpret_cast<float*>(d[c])[off + i] = start + i < lengthInSamples ? value : 0.0f;
                return true;
            }
            float value;
        };
        fb.replaceWithText("x");
        ar::Arrangement m;
        ar::addVideo(m, { fa, 4.0, false, true }, 0.0);  // 0.25 at 48 kHz, 0..4 s
        ar::addVideo(m, { fb, 2.0, false, true }, 3.0);  // 0.5 at 44.1 kHz, 3..5 s (overlaps 3..4)
        ar::setFade(m, 0, false, 1.0, false);            // fade out 3..4
        ar::addVideo(m, { fa, 1.0, false, true }, 6.0);  // after a gap 5..6
        ar::SoundReader sr(m, [&](const juce::File& f) -> std::unique_ptr<juce::AudioFormatReader> {
            return f == fa ? std::make_unique<Const>(0.25f, 48000.0) : std::make_unique<Const>(0.5f, 44100.0);
        });
        juce::AudioBuffer<float> buf(2, (int) sr.lengthInSamples);
        sr.read(&buf, 0, buf.getNumSamples(), 0, true, true);
        auto at = [&](double t, int ch) { return buf.getSample(ch, (int) (t * 48000.0)); };
        const bool snd = std::abs(at(1.0, 0) - 0.25f) < 1e-6 && std::abs(at(1.0, 1) - 0.25f) < 1e-6 && std::abs(at(3.5, 0) - (0.125f + 0.5f)) < 1e-3
                         && std::abs(at(4.5, 0) - 0.5f) < 1e-4 && std::abs(at(5.5, 0)) < 1e-9 && std::abs(at(6.5, 0) - 0.25f) < 1e-6
                         && sr.lengthInSamples == (juce::int64) std::ceil(7.0 * 48000.0);
        check(snd, "CLIPS SOUND: 0.25 alone, 0.625 where it fades out (half) under a 44.1 kHz clip of 0.5, 0.5 after it, silent in the gap, "
                   "0.25 after the gap (" + juce::String(at(3.5, 0), 4) + ", " + juce::String(at(4.5, 0), 4) + ")");

        // SAVE MP4: the pictures put together (fade from black, blend over the clip below, black gap), all the sound
        struct Solid final : ar::Pictures
        {
            explicit Solid(juce::Colour c) : col(c) {}
            bool seek(double t) override { now = t; return true; }
            juce::Image next(double& t) override
            {
                if (now > 20.0) return {};
                juce::Image i(juce::Image::ARGB, 32, 18, true, juce::SoftwareImageType());
                i.clear(i.getBounds(), col);
                t = now;
                now += 1.0 / 30.0;
                return i;
            }
            int rotation() const override { return 0; }
            juce::Colour col;
            double now = 0.0;
        };
        struct Record
        {
            std::vector<juce::Colour> colours;
            juce::Point<int> size;
            juce::int64 samples = 0;
            bool finished = false;
        };
        struct Out final : ar::VideoOut
        {
            explicit Out(Record& r) : rec(r) {}
            bool picture(const juce::Image& f, double) override
            {
                rec.colours.push_back(f.getPixelAt(f.getWidth() / 2, f.getHeight() / 2));
                rec.size = { f.getWidth(), f.getHeight() };
                return true;
            }
            bool sound(const juce::AudioBuffer<float>&, int n) override { rec.samples += n; return true; }
            juce::String finish(const std::function<void(float)>&) override { rec.finished = true; return {}; }
            juce::String error() const override { return {}; }
            Record& rec;
        };
        Record record;
        ar::Arrangement v;
        ar::addVideo(v, { fa, 3.0, true, true }, 0.0);   // red 0..3, fades in 1 s
        ar::addVideo(v, { fb, 2.0, true, true }, 2.0);   // blue 2..4, fades in 1 s over the red
        ar::setFade(v, 0, true, 1.0, true);
        ar::setFade(v, 2, true, 1.0, true);
        ar::addVideo(v, { fa, 1.0, true, true }, 5.0);   // gap 4..5
        ar::RenderIO io;
        io.openPictures = [&](const juce::File& f) -> std::unique_ptr<ar::Pictures> { return std::make_unique<Solid>(f == fa ? juce::Colours::red : juce::Colours::blue); };
        io.openSound = [&](const juce::File&) -> std::unique_ptr<juce::AudioFormatReader> { return std::make_unique<Const>(0.1f, 48000.0); };
        io.openOut = [&](int, int) -> std::unique_ptr<ar::VideoOut> { return std::make_unique<Out>(record); };
        io.pictureSize = [](const juce::File&) { return juce::Point<int>(641, 361); };
        const auto rerr = ar::render(v, io, {}, nullptr);
        Record* outPtr = &record;
        auto colAt = [&](double t) { const auto i = (size_t) std::llround(t * 30.0); return i < record.colours.size() ? record.colours[i] : juce::Colour(); };
        const auto c0 = colAt(0.0), cHalf = colAt(0.5), c1 = colAt(1.5), cBlend = colAt(2.5), cBlue = colAt(3.5), cGap = colAt(4.5), cLast = colAt(5.5);
        const bool pics = rerr.isEmpty() && outPtr != nullptr && outPtr->finished && outPtr->colours.size() == 180 && outPtr->size == juce::Point<int>(640, 360)
                          && c0.getRed() < 10 && cHalf.getRed() > 100 && cHalf.getRed() < 160 && c1.getRed() > 250 && cBlend.getRed() > 100
                          && cBlend.getBlue() > 100 && cBlue.getBlue() > 250 && cBlue.getRed() < 5 && cGap.getRed() < 5 && cGap.getBlue() < 5
                          && cLast.getRed() > 250 && outPtr->samples == (juce::int64) std::ceil(6.0 * 48000.0);
        check(pics, "CLIPS SAVE MP4: 180 pictures at 30 a second (640 x 360), red from black, red, red + blue blended, blue, black gap, red; 6 s of sound "
                        + (outPtr != nullptr ? "(blend " + cBlend.toDisplayString(false) + ", half " + cHalf.toDisplayString(false) + ")" : juce::String("(no output)"))
                        + (rerr.isEmpty() ? juce::String() : " " + rerr));

        // in the player: part of the project and of UNDO
        PlayerRecorder pr;
        pr.prepare(48000.0, 512);
        const bool emptyBefore = pr.isEmptyProject();
        pr.setClipsTimeline(m);
        const bool inProject = !pr.isEmptyProject() && pr.getProject().getChildWithName("CLIPS").isValid()
                               && PlayerRecorder::projectFiles(pr.getProject()).contains(fb.getFullPathName());
        const auto saved = pr.getProject();
        const bool undone = pr.undo() && pr.getClipsTimeline().empty();
        const auto reopenErr = pr.openProject(saved);
        const bool reopened = reopenErr.isEmpty() && pr.getClipsTimeline() == m;
        check(emptyBefore && inProject && undone && reopened, "CLIPS in the project: saved with it, UNDO takes a change back, reopened the same" + (reopenErr.isEmpty() ? juce::String() : " " + reopenErr));
        dir.deleteRecursively();
    }


    // KEYFRAMES (owner 2026-12-10): saved videos had ONE keyframe for the whole video - editors froze. The MP4 reader
    // first (a hand-made MP4), then on Windows / macOS real files from AMPSURD's writers: a keyframe at least every 2 s
    {
        auto box = [](const char* type, const juce::MemoryBlock& payload) {
            juce::MemoryOutputStream o;
            o.writeIntBigEndian((int) (8 + payload.getSize()));
            o.write(type, 4);
            o.write(payload.getData(), payload.getSize());
            return o.getMemoryBlock();
        };
        auto bytes = [](std::initializer_list<int> v) {
            juce::MemoryOutputStream o;
            for (int x : v) o.writeIntBigEndian(x);
            return o.getMemoryBlock();
        };
        auto cat = [](std::initializer_list<juce::MemoryBlock> parts) {
            juce::MemoryBlock m;
            for (const auto& x : parts) m.append(x.getData(), x.getSize());
            return m;
        };
        juce::MemoryBlock hdlrV = bytes({ 0, 0 }), hdlrA = bytes({ 0, 0 });
        hdlrV.append("vide", 4);
        hdlrA.append("soun", 4);
        const auto stbl = box("stbl", cat({ box("stsz", bytes({ 0, 0, 300 })), box("stss", bytes({ 0, 5, 1, 61, 121, 181, 241 })) }));
        const auto vtrak = box("trak", box("mdia", cat({ box("hdlr", hdlrV), box("mdhd", bytes({ 0, 0, 0, 30, 300, 0 })), box("minf", stbl) })));
        const auto atrak = box("trak", box("mdia", cat({ box("hdlr", hdlrA), box("minf", box("stbl", box("stsz", bytes({ 0, 0, 99 })))) })));
        const auto file = cat({ box("ftyp", bytes({ 0 })), box("moov", cat({ atrak, vtrak })), box("mdat", bytes({ 1, 2, 3 })) });
        const auto f = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("ampsurd_keyframes_test.mp4");
        f.replaceWithData(file.getData(), file.getSize());
        const auto info = readMp4Video(f);
        f.deleteFile();
        check(info.found && info.samples == 300 && info.keyframeCount() == 5 && info.longestGap() == 60 && std::abs(info.seconds - 10.0) < 1e-9,
              "KEYFRAMES: the MP4 reader finds the video track (300 pictures, 5 keyframes, longest gap 60, 10 s)");
    }
#if JUCE_WINDOWS || JUCE_MAC
    {
        namespace ar = ampsurd::arrange;
        const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("ampsurd_keyframes");
        dir.deleteRecursively();
        dir.createDirectory();
        const auto src = dir.getChildFile("src.mp4"), clipsOut = dir.getChildFile("clips.mp4"), takeOut = dir.getChildFile("take.mp4");
        src.replaceWithText("x");
        struct Moving final : ar::Pictures
        {
            bool seek(double t) override { now = t; return true; }
            juce::Image next(double& t) override
            {
                if (now > 30.0) return {};
                juce::Image i(juce::Image::ARGB, 1280, 720, true, juce::SoftwareImageType());
                juce::Graphics g(i);
                g.fillAll(juce::Colour::fromHSV((float) std::fmod(now * 0.1, 1.0), 0.6f, 0.7f, 1.0f));
                g.setColour(juce::Colours::white);
                g.fillEllipse((float) std::fmod(now * 300.0, 1180.0), 300.0f, 100.0f, 100.0f);
                t = now;
                now += 1.0 / 30.0;
                return i;
            }
            int rotation() const override { return 0; }
            double now = 0.0;
        };
        struct Tone final : juce::AudioFormatReader
        {
            Tone() : juce::AudioFormatReader(nullptr, "tone")
            {
                sampleRate = 48000.0;
                numChannels = 2;
                bitsPerSample = 32;
                usesFloatingPointData = true;
                lengthInSamples = 48000 * 60;
            }
            bool readSamples(int* const* d, int nd, int off, juce::int64 start, int n) override
            {
                for (int c = 0; c < nd; ++c)
                    if (d[c] != nullptr)
                        for (int i = 0; i < n; ++i) reinterpret_cast<float*>(d[c])[off + i] = 0.2f * (float) std::sin(2.0 * 3.14159265 * 440.0 * (double) (start + i) / 48000.0);
                return true;
            }
        };
        ar::Arrangement a;
        ar::addVideo(a, { src, 12.0, true, true }, 0.0);
        auto io = ar::platformIO(clipsOut);
        io.openPictures = [](const juce::File&) -> std::unique_ptr<ar::Pictures> { return std::make_unique<Moving>(); };
        io.openSound = [](const juce::File&) -> std::unique_ptr<juce::AudioFormatReader> { return std::make_unique<Tone>(); };
        io.pictureSize = [](const juce::File&) { return juce::Point<int>(1280, 720); };
        const auto err1 = ar::render(a, io, {}, nullptr);
        const auto ci = readMp4Video(clipsOut);
        juce::AudioBuffer<float> mix(2, 48000 * 12);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < mix.getNumSamples(); ++i) mix.setSample(c, i, 0.2f * (float) std::sin(2.0 * 3.14159265 * 330.0 * i / 48000.0));
        const auto err2 = err1.isEmpty() ? muxVideoToMp4(clipsOut, mix, 48000.0, 0.0, takeOut, {}, nullptr, nullptr) : juce::String("(not run)");
        const auto ti = readMp4Video(takeOut);
        auto ok = [](const Mp4VideoInfo& i) {
            return i.found && i.seconds > 10.0 && (double) i.keyframeCount() >= i.seconds / 2.5 && (double) i.longestGap() <= 2.0 * 30.0 + 1.0;
        };
        auto describe = [](const Mp4VideoInfo& i) {
            return juce::String((int) i.samples) + " pictures, " + juce::String(i.seconds, 1) + " s, " + juce::String((int) i.keyframeCount())
                   + " keyframes, longest gap " + juce::String((int) i.longestGap()) + " pictures, profile " + juce::String(i.profile)
                   + (i.profile == 100 ? " (High)" : i.profile == 77 ? " (Main)" : i.profile == 66 ? " (Baseline)" : "");
        };
        if (err1.isNotEmpty() && !clipsOut.existsAsFile())
            std::cout << "[SKIP] KEYFRAMES: no H.264 encoder on this machine (" << err1 << ")\n";
        else
        {
            check(err1.isEmpty() && ok(ci), "KEYFRAMES CLIPS SAVE MP4: " + describe(ci) + (err1.isEmpty() ? juce::String() : " - " + err1));
            check(err2.isEmpty() && ok(ti), "KEYFRAMES TAKE SAVE MP4 (VideoMux): " + describe(ti) + (err2.isEmpty() ? juce::String() : " - " + err2));
            // JUMPS (owner 2026-12-24: a jump in the player showed the pictures from the keyframe before rushing by, then
            // froze): after a seek nextFrom gives the picture at the jump's time - forward, back and near the end - and
            // the pictures after it follow on one by one
            ampsurd::video::FrameReader fr(takeOut);
            juce::String jumps;
            bool jumpsOk = fr.isOk();
            double slowest = 0.0;
            for (double to : { 7.3, 2.6, 11.4, 0.5, 9.9 })
            {
                if (!jumpsOk) break;
                const double t0 = juce::Time::getMillisecondCounterHiRes();
                double t = -1.0, t2 = -1.0;
                fr.seek(to);
                const auto img = fr.nextFrom(to, t, 10000.0); // (a slow test machine: the picture time is what counts here)
                const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
                slowest = juce::jmax(slowest, ms);
                const auto after = fr.next(t2);
                const bool here = img.isValid() && img.getWidth() == 1280 && t >= to - 0.02 && t <= to + 1.5 / 30.0;
                const bool follows = after.isValid() && t2 > t + 0.5 / 30.0 && t2 < t + 1.5 / 30.0;
                jumps << juce::String(to, 1) << "->" << juce::String(t, 3) << "/" << juce::String(t2, 3) << " (" << juce::String((int) ms) << " ms) ";
                jumpsOk = here && follows;
            }
            check(jumpsOk && slowest < 3000.0, "VIDEO JUMPS (FrameReader seek + nextFrom, then next): " + jumps);
        }
        dir.deleteRecursively();
    }
#endif


    // CLOCKS (owner 2026-12-24, review of the video): the camera and screen files run on the computer's clock, the take's
    // sound on the audio interface's - over a long take they drift apart. The difference is measured while recording,
    // saved with the project and the video times are stretched by it; nonsense measurements are not used
    {
        juce::String why;
        const double hour = PlayerRecorder::clockRateFrom(3600.0, 3600.36, &why);                // the interface 100 ppm slow
        const bool hourOk = std::abs((hour - 1.0) * 1.0e6 + 100.0) < 0.5 && why.contains("ppm");
        const bool shortOne = juce::exactlyEqual(PlayerRecorder::clockRateFrom(30.0, 30.1), 1.0);  // under a minute
        const bool stalled = juce::exactlyEqual(PlayerRecorder::clockRateFrom(600.0, 612.0), 1.0); // 2 %: not the clocks
        const bool nothing = juce::exactlyEqual(PlayerRecorder::clockRateFrom(0.0, 0.0), 1.0);
        PlayerRecorder fresh;
        fresh.prepare(48000.0, 512);
        const bool freshOne = juce::exactlyEqual(fresh.measuredClockRate(), 1.0);
        const auto camFile = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("ampsurd_clock_cam.mp4");
        camFile.replaceWithText("x"); // (only has to exist: nothing is decoded here)
        auto withRate = [&camFile](double r)
        {
            juce::ValueTree p("AMPSURD_PROJECT");
            p.setProperty("rate", 48000.0, nullptr);
            p.setProperty("video", camFile.getFullPathName(), nullptr);
            juce::ValueTree sc("SCREEN");
            sc.setProperty("clockRate", r, nullptr);
            p.appendChild(sc, nullptr);
            return p;
        };
        PlayerRecorder a;
        a.prepare(48000.0, 512);
        a.openProject(withRate(0.9996));
        const double loaded = a.getTakeScreen().clockRate;
        const bool saved = std::abs((double) a.getProject().getChildWithName("SCREEN").getProperty("clockRate", 1.0) - 0.9996) < 1e-9;
        a.openProject(withRate(1.5));
        const double limited = a.getTakeScreen().clockRate;
        auto o1 = a.getTakeScreen(), o2 = o1;
        o2.clockRate = 1.0002;
        camFile.deleteFile();
        check(hourOk && shortOne && stalled && nothing && freshOne && std::abs(loaded - 0.9996) < 1e-9 && saved
                  && juce::exactlyEqual(limited, 1.001) && !(o1 == o2),
              "CLOCKS: 1 h with the interface 100 ppm slow -> " + why + "; under a minute, 2 % off and nothing -> 1; saved and "
              "opened with the project (0.9996), a wrong value limited to 1.001, part of the undo state");
    }

    // CAMERA SHORTER THAN THE SOUND (owner 2026-12-10: the camera stopped after 597 s of a 33-minute take and the saved
    // video was cut there): the video lasts as long as the recorded sound
    {
        PlayerRecorder pr;
        pr.prepare(48000.0, 512);
        const bool none = pr.videoTakeEndSeconds() == 0.0;
        juce::ValueTree p("AMPSURD_PROJECT");
        p.setProperty("rate", 48000.0, nullptr);
        const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("ampsurd_takeend");
        dir.createDirectory();
        juce::AudioBuffer<float> b(1, 48000);
        b.clear();
        const auto wav = writeWav(dir.getChildFile("t.wav"), 48000.0, b);
        juce::ValueTree tr("TRACK");
        tr.setProperty("index", 0, nullptr);
        for (auto [from, to] : { std::pair<int, int> { 0, 48000 * 10 }, std::pair<int, int> { 48000 * 10, 48000 * 2016 } })
        {
            juce::ValueTree c("CLIP");
            c.setProperty("file", wav.getFullPathName(), nullptr);
            c.setProperty("fileStart", juce::String(from), nullptr);
            c.setProperty("fileLength", juce::String(to - from), nullptr);
            c.setProperty("in", juce::String(from), nullptr);
            c.setProperty("out", juce::String(to), nullptr);
            tr.appendChild(c, nullptr);
        }
        p.appendChild(tr, nullptr);
        pr.openProject(p);
        const double end = pr.videoTakeEndSeconds();
        check(none && std::abs(end - pr.videoTimeOfSong(2016.0)) < 1e-6 && end > 2000.0,
              "CAMERA SHORTER: the saved video's length = the end of the recorded sound (" + juce::String(end, 1) + " s for a 33:36 take)");
        dir.deleteRecursively();
    }
#if JUCE_WINDOWS || JUCE_MAC
    {
        namespace ar = ampsurd::arrange;
        const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("ampsurd_camshort");
        dir.deleteRecursively();
        dir.createDirectory();
        struct Flat final : ar::Pictures
        {
            explicit Flat(juce::Colour c) : col(c) {}
            bool seek(double t) override { now = t; return true; }
            juce::Image next(double& t) override
            {
                if (now > 60.0) return {};
                juce::Image i(juce::Image::ARGB, 640, 360, true, juce::SoftwareImageType());
                i.clear(i.getBounds(), col);
                t = now;
                now += 1.0 / 30.0;
                return i;
            }
            int rotation() const override { return 0; }
            juce::Colour col;
            double now = 0.0;
        };
        auto make = [&](const juce::File& out, juce::Colour c, double seconds) {
            const auto fake = dir.getChildFile("fake.mp4");
            fake.replaceWithText("x");
            ar::Arrangement a;
            ar::addVideo(a, { fake, seconds, true, false }, 0.0);
            auto io = ar::platformIO(out);
            io.openPictures = [c](const juce::File&) -> std::unique_ptr<ar::Pictures> { return std::make_unique<Flat>(c); };
            io.openSound = {};
            io.pictureSize = [](const juce::File&) { return juce::Point<int>(640, 360); };
            return ar::render(a, io, {}, nullptr);
        };
        const auto cam = dir.getChildFile("camera.mp4"), scr = dir.getChildFile("screen.mp4"), out = dir.getChildFile("saved.mp4");
        const auto e1 = make(cam, juce::Colours::red, 4.0), e2 = make(scr, juce::Colours::blue, 8.0);
        if (e1.isNotEmpty() && !cam.existsAsFile())
            std::cout << "[SKIP] CAMERA SHORTER: no H.264 encoder on this machine (" << e1 << ")\n";
        else
        {
            ampsurd::screen::Overlay ov;
            ov.file = scr; // (its box never shown: the screen comes in full size where the camera has no picture)
            juce::AudioBuffer<float> mix(2, 48000 * 10);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < mix.getNumSamples(); ++i) mix.setSample(c, i, 0.2f * (float) std::sin(2.0 * 3.14159265 * 220.0 * i / 48000.0));
            const auto e3 = muxVideoToMp4(cam, mix, 48000.0, 0.0, out, {}, &ov, nullptr, 10.0);
            const auto info = readMp4Video(out);
            ampsurd::video::FrameGrabber g(out);
            const auto at2 = g.grab(2.0, 64, 36), at6 = g.grab(6.0, 64, 36);
            const auto c2 = at2.isValid() ? at2.getPixelAt(at2.getWidth() / 2, at2.getHeight() / 2) : juce::Colour();
            const auto c6 = at6.isValid() ? at6.getPixelAt(at6.getWidth() / 2, at6.getHeight() / 2) : juce::Colour();
            const bool ok = e1.isEmpty() && e2.isEmpty() && e3.isEmpty() && info.seconds > 9.8 && c2.getRed() > 150 && c2.getBlue() < 90
                            && c6.getBlue() > 150 && c6.getRed() < 90;
            check(ok, "CAMERA SHORTER: a 4 s camera, an 8 s screen, 10 s of sound -> a " + juce::String(info.seconds, 2) + " s video, the camera at 2 s ("
                          + c2.toDisplayString(false) + "), the screen full size at 6 s (" + c6.toDisplayString(false) + ")"
                          + (e3.isEmpty() ? juce::String() : " - " + e3) + (e2.isEmpty() ? juce::String() : " - " + e2));
        }
        dir.deleteRecursively();
    }
#endif

    // LONG PATHS (owner 2026-12-12, Windows): "Export pack" failed for a 249-character pack path - JUCE's TemporaryFile put
    // "<name>_temp<8 hex>.ampsurdpack" next to it (262 characters > Windows' 259). Saving now goes through a short
    // temporary file and a long-path move, and failures say why.
    {
        namespace sf = ampsurd::files;
        const auto lpBase = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("ampsurd_long_paths");
        lpBase.deleteRecursively();
        lpBase.createDirectory();
        AmpsurdProcessor packProc; // a fresh rig: the pack holds the preset + README only
        auto readZip = [](const juce::File& f, juce::StringArray& names) {
            juce::MemoryBlock data;
            if (!sf::readLong(f, data) || data.getSize() == 0) return false;
            juce::MemoryInputStream stream(data, false);
            juce::ZipFile z(stream);
            for (int i = 0; i < z.getNumEntries(); ++i) names.add(z.getEntry(i)->filename);
            return z.getNumEntries() > 0;
        };
        auto leftovers = [](const juce::File& dir) {
            int n = 0;
            for (const auto& e : juce::RangedDirectoryIterator(dir, false, "*", juce::File::findFiles))
                n += e.getFile().getFileName().startsWith(".~ampsurd-") ? 1 : 0;
            return n;
        };
        // 1) the owner's shape: a 158-character folder, a 249-character pack path
        {
            auto dir = lpBase;
            while (dir.getFullPathName().length() < 150) dir = dir.getChildFile("AMPSURD Metal Pack");
            dir = juce::File(dir.getFullPathName().substring(0, 158).trimEnd());
            const bool made = dir.createDirectory().wasOk();
            const juce::String ext = ".ampsurdpack";
            const int nameLen = 249 - dir.getFullPathName().length() - 1 - ext.length();
            const auto pack = dir.getChildFile(juce::String::repeatedString("p", nameLen) + ext);
            juce::String err;
            const bool ok = packProc.exportPack(pack, err);
            juce::StringArray names;
            const bool zipOk = ok && readZip(pack, names);
            check(made && pack.getFullPathName().length() == 249 && ok && zipOk && names.size() == 2 && leftovers(dir) == 0,
                  "LONG PATHS: a pack at a " + juce::String(pack.getFullPathName().length()) + "-character path (folder "
                      + juce::String(dir.getFullPathName().length()) + ") is written, holds " + names.joinIntoString(" + ")
                      + ", no temporary file left" + (err.isEmpty() ? juce::String() : " - " + err));
        }
        // 2) far beyond 260: folders of 300+ characters and a 120-character name (Windows: only with the long-path form)
        {
            auto dir = lpBase;
            for (int i = 0; dir.getFullPathName().length() < 320; ++i)
                dir = dir.getChildFile("A very long folder name for AMPSURD packs " + juce::String(i));
            const bool made = sf::createDirectoryLong(dir) && sf::existsLong(dir);
            const auto pack = dir.getChildFile(juce::String::repeatedString("Artists tone pick ", 6).trim() + ".ampsurdpack");
            juce::String err;
            const bool ok1 = packProc.exportPack(pack, err);
            const auto size1 = sf::sizeLong(pack);
            const bool ok2 = packProc.exportPack(pack, err); // over the existing file
            juce::StringArray names;
            const bool zipOk = ok2 && readZip(pack, names);
            juce::String presetErr;
            const auto preset = dir.getChildFile(juce::String::repeatedString("Preset ", 15).trim() + ".ampsurd");
            const bool presetOk = packProc.savePreset(preset, &presetErr) && sf::sizeLong(preset) > 100;
            check(made && ok1 && size1 > 0 && ok2 && zipOk && names.contains("README.txt") && presetOk,
                  "LONG PATHS: a " + juce::String(pack.getFullPathName().length()) + "-character pack path written and replaced, a "
                      + juce::String(preset.getFullPathName().length()) + "-character preset saved"
                      + (err.isEmpty() ? juce::String() : " - " + err) + (presetErr.isEmpty() ? juce::String() : " - " + presetErr));
            sf::deleteLong(pack);
            sf::deleteLong(preset);
            for (auto d = dir; d != lpBase && d.getFullPathName().length() > lpBase.getFullPathName().length(); d = d.getParentDirectory())
                sf::deleteLong(d);
        }
        // 3) the messages: a missing folder, a name over 255 characters, in use (Windows), the code texts
        {
            juce::String e1, e2;
            const bool missing = !packProc.exportPack(lpBase.getChildFile("not here").getChildFile("x.ampsurdpack"), e1)
                                 && e1.contains("the folder does not exist") && e1.contains("not here");
            const bool tooLong = !packProc.exportPack(lpBase.getChildFile(juce::String::repeatedString("n", 300) + ".ampsurdpack"), e2)
                                 && e2.contains("too long") && e2.contains("255");
            bool inUse = true;
            juce::String e3;
#if JUCE_WINDOWS
            {
                const auto busy = lpBase.getChildFile("busy.ampsurdpack");
                busy.replaceWithText("old");
                juce::FileOutputStream holder(busy); // JUCE opens it for writing, shared for reading only - like an app writing it
                inUse = holder.openedOk() && !packProc.exportPack(busy, e3) && e3.contains("open in another program");
            }
            const int codeLong = 206, codeDenied = 5;
#else
            const int codeLong = ENAMETOOLONG, codeDenied = EACCES;
#endif
            const auto t1 = sf::explainWriteError(lpBase.getChildFile("x.ampsurdpack"), codeLong, "the pack");
            const auto t2 = sf::explainWriteError(lpBase.getChildFile("x.ampsurdpack"), codeDenied, "the pack");
            const bool texts = t1.startsWith("Could not save the pack: the path is too long")
                               && (t2.contains("write in this folder") || t2.contains("permission"));
            check(missing && tooLong && inUse && texts && leftovers(lpBase) == 0,
                  "LONG PATHS: errors say why - \"" + e1.upToFirstOccurrenceOf("\n", false, false) + "\", \""
                      + e2.upToFirstOccurrenceOf("\n", false, false) + "\""
                      + (e3.isEmpty() ? juce::String() : ", \"" + e3.upToFirstOccurrenceOf("\n", false, false) + "\"")
                      + ", no temporary file left");
        }
        lpBase.deleteRecursively();
    }

    std::cout << (failures == 0 ? "\nALL PASS\n" : "\n" + juce::String(failures) + " FAILURE(S)\n");
    return failures == 0 ? 0 : 1;
}
