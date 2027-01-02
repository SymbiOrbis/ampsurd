#pragma once

// PlayerRecorder: backing track + guitar recording, standalone app only.
//
//   AMPSURD guitar output (L/R) ─ GUITAR PAN ─┬──► record (the take, 32-bit float WAV, session rate)
//                                 └─► + backing × vol + take × vol ─► safety limiter (stereo, -1 dBFS) ─► out
//
// Timing: the take is placed on the song timeline so that it lines up with the backing you HEARD
// while playing:  shift = AMPSURD latency + audio device input + output latency + 1 ms (the sum
// limiter's look-ahead) + the user's OFFSET (ms).
// The live guitar is always audible (also while the take plays back). BOUNCE renders backing + take
// into a new backing track, so further takes can be layered on top.
//
// The guitar track = a list of CLIPS (recorded passes), later ones on top of earlier ones:
//   - the first REC records the take; REC while a take exists = PUNCH-IN (a correction) from the
//     current position, REC again (or STOP / PAUSE...CONTINUE keeps it running) = PUNCH-OUT;
//   - every pass is recorded from the moment PLAY starts, so a correction's start edge can later be
//     dragged earlier (to before the punch-in point) or later (to cut a quiet start);
//   - the clips are rendered into one composite take in the background with 10 ms equal-power
//     crossfades at every edge, so the joins never click. UNDO restores the previous clip list.
//
// TWO RECORDING TRACKS (owner 2026-11-12): track 0 = GUITAR (AMPSURD's output, as above), track 1 = INPUT 2
// (a second input of the audio interface - a mic, a keyboard... - recorded as it comes in, without AMPSURD).
// Each track has an ARM switch: REC records the armed tracks (GUITAR is armed by default, INPUT 2 is armed by
// hand). Both armed = recorded together; GUITAR off + INPUT 2 on = INPUT 2 is recorded to the guitar take
// (one after the other). An armed INPUT 2 is heard (monitored) at its VOL / PAN. Each track has its own clips,
// punch-ins, composite, VOL and PAN; INPUT 2 is lined up without AMPSURD's latency (it does not pass through it).
//
// Threads: process() = audio thread (no allocation; short locks shared with transport changes, as in
// JUCE's own transport/recorder classes). Everything else = message thread; exports and bounces run
// on a background thread.

#include <array>
#include <atomic>
#include <limits>
#include <vector>
#include <functional>
#include <memory>

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include "ampsurd/Engine.h"
#include "ampsurd/SafetyLimiter.h"
#include "ScreenOverlay.h"
#include "VideoEdit.h"
#include "Arrange.h"
#include "Drums.h"

class PlayerRecorder
{
public:
    // the disk could not keep up during a take (message thread, after the pass): shown and logged (2026-12-24)
    std::function<void(const juce::String&)> onDiskProblem;
    enum class State { stopped, playing, recording, pausedPlay, pausedRec };
    struct ExportOptions
    {
        int format = 0;          // index into formatNames()
        double rate = 44100.0;   // 44100 / 48000 / 96000
        bool withBacking = true; // false: guitar only (aligned to the backing's start)
        bool withClick = true;   // the CLICK track when it is switched into saved files (BOUNCE: never - it stays its own track)
        bool withDrums = true;   // the DRUMS track when it is switched into saved files (BOUNCE: never - it stays its own track)
        bool diOnly = false;     // the DI (dry guitar) of the player tracks instead of the mix (aligned to the backing's start)
    };
    static juce::StringArray formatNames();   // WAV 16-bit (CD) ... FLAC 24-bit
    static juce::Array<double> exportRates(); // 44.1, 48, 96 kHz

    PlayerRecorder();
    ~PlayerRecorder();

    // non-RT, audio stopped
    void prepare(double sampleRate, int maxBlockSize);
    int getLimiterLatency() const { return limiter.getLatencySamples(); }

    // audio thread: L/R = AMPSURD's guitar output; adds the tracks and limits the sum (in place)
    // offline = rendering faster than real time (tests, DAW bounce): wait for disk reads instead of
    // playing silence when the read-ahead is late. input2 = the second interface input (nullptr: none)
    // TWO PLAYERS (owner 2026-11-12): player2L / R = player 2's sound as AMPSURD made it (their amps + effects).
    // It is then the INPUT 2 track's live source instead of input2: recorded with INPUT 2 PAN, heard always (like
    // the guitar; LISTEN off = not heard), at INPUT 2 VOL while recording, lined up like the guitar.
    // di1 / di2: the raw guitar of player 1 / 2 as it came in (before INPUT) - recorded with every take as its DI
    void process(double* L, double* R, int n, int ampsurdLatencySamples, bool offline = false, const float* input2 = nullptr,
                 double* player2L = nullptr, double* player2R = nullptr, const float* di1 = nullptr, const float* di2 = nullptr) noexcept;

    // --- SESSION RECORDING (owner 2027-01-01): a screen / camera video of a whole session with exactly what AMPSURD
    // plays - live playing, REAMP, jumps, tone changes - until it is stopped; the tracks untouched. The player's output
    // (after its limiter, as heard) is written to a WAV every block.
    juce::String startDemoSound(const juce::File& wav);   // message thread; "" = started
    struct DemoSound { juce::File file; juce::int64 firstSampleWallMs = 0; juce::int64 samples = 0; };
    DemoSound stopDemoSound();                           // message thread; closes the file
    bool isDemoSoundRecording() const { return demoOn.load(); }
    // + = the sound starts after the camera's first picture (seconds), for muxVideoToMp4
    double demoAudioLeadSeconds(juce::int64 firstSampleWallMs, juce::int64 cameraFirstFrameMs) const;
    // --- REPEAT (owner 2027-01-02, REAPER's "toggle repeat"): while PLAY runs, the chosen part plays over and over.
    // The audio thread notices the end (the rest of that block is silent) and the jump back happens at once on the
    // message thread, like a click on the timeline. Recording is never looped.
    void setLoop(double fromSeconds, double toSeconds);   // to <= from = no part
    void clearLoop() { setLoop(0.0, 0.0); }
    bool hasLoop() const { return loopTo.load() > loopFrom.load(); }
    double getLoopFromSeconds() const { return (double) loopFrom.load() / sampleRate; }
    double getLoopToSeconds() const { return (double) loopTo.load() / sampleRate; }
    void setRepeat(bool on);
    bool isRepeat() const { return repeatOn.load(); }
    bool anyReamping() const { for (int t = 0; t < kTracks; ++t) if (isReamping(t)) return true; return false; }

    // --- DI and REAMP (owner 2026-12-30) ---
    // Every take of the guitar (and of player 2 with TWO PLAYERS) keeps its DI - the dry guitar as it came in - in
    // the same place on the timeline. REAMP: playback sends a track's DI into AMPSURD instead of the live guitar
    // (the take itself is silent) - change the sound and hear the take with it. PRINT: the DI played through the
    // current sound once into a new take of the whole track (the old one stays under it: UNDO).
    bool hasDi(int track) const { return validTrack(track) && lanes[(size_t) track].diReady.load(); }
    bool canHaveDi(int track) const { return track == 0 || (track == 1 && twoPlayers.load()); }
    void setReamp(int track, bool on);
    bool isReamp(int track) const { return validTrack(track) && lanes[(size_t) track].reamp.load(); }
    bool isReamping(int track) const { return isReamp(track) && hasDi(track); }
    /** true once after REC switched a track's REAMP off (REC records the live guitar); the UI says so. */
    bool takeReampSwitchedOffByRec() { return reampChangedByRec.exchange(false); }
    // audio thread, before AMPSURD's processing of this block: the DI to play instead of the live input (n samples);
    // false = the live input (not playing, REAMP off, no DI)
    bool readReamp(int track, float* dst, int n, bool offline = false) noexcept;
    juce::String print(int track); // message thread; "" = started (the song plays from just before the track)
    std::function<void(int track)> onPrinted; // message thread (poll): PRINT finished
    bool isPrinting() const { return printTrack.load() >= 0; }
    int getPrintTrack() const { return printTrack.load(); }
    double getPrintProgress() const;
    void setTwoPlayers(bool on) { twoPlayers.store(on); }
    bool isTwoPlayers() const { return twoPlayers.load(); }

    // --- the recording tracks ---
    static constexpr int kTracks = 2;   // 0 = GUITAR, 1 = INPUT 2
    static juce::String trackName(int t, bool twoPlayers = false) { return twoPlayers ? (t == 0 ? "PLAYER 1" : "PLAYER 2") : (t == 0 ? "GUITAR" : "INPUT 2"); }
    // ARM (message thread): REC records the armed tracks. Not while recording (false = not changed).
    bool setArmed(int track, bool on);
    bool isArmed(int track) const { return validTrack(track) && lanes[(size_t) track].armed.load(); }
    bool anyArmed() const { return isArmed(0) || isArmed(1); }
    bool isTrackRecording(int track) const { return validTrack(track) && lanes[(size_t) track].rec.load(); }
    // INPUT 2 exists (the app has a second interface input selected for it); without it, INPUT 2 records silence
    void setInput2Available(bool yes) { input2Available.store(yes); }
    bool isInput2Available() const { return input2Available.load(); }

    // --- message thread ---
    juce::String loadBacking(const juce::File&); // empty = ok, otherwise an error to show
    void removeBacking();
    void play();
    void pause();   // pause / resume
    void stop();    // stop; a running recording is finished; back to the start
    void record();  // no take: record it; take: punch in (or out, while recording) at the current position
    void toStart();
    void setPositionSeconds(double s); // navigate (not while recording)
    void poll();    // ~30 Hz: stops at the end of the material

    State getState() const { return (State) state.load(); }
    double getPositionSeconds() const;
    double getLengthSeconds() const;   // backing or take end, whichever is later
    bool hasBacking() const { return backingReady.load(); }
    bool hasTake(int track = 0) const { return validTrack(track) && lanes[(size_t) track].takeReady.load(); }
    bool hasAnyTake() const { return hasTake(0) || hasTake(1); }
    bool hasMaterial(int track) const { return hasTake(track) || !getClips(track).empty(); } // a take, or one being rendered
    juce::String getBackingName() const { return backingFile.getFileNameWithoutExtension(); }
    double getBackingLengthSeconds() const;
    double getTakeLengthSeconds(int track = 0) const;
    juce::File getTakeFile(int track = 0) const { return lanes[(size_t) track].takeFile; }
    double getTakeStartSeconds(int track = 0) const { return (double) lanes[(size_t) track].takeStart.load() / sampleRate; }
    double getSampleRate() const { return sampleRate; }

    // --- the guitar track's clips (message thread). Positions in session samples on the timeline. ---
    struct Clip
    {
        bool operator==(const Clip& o) const { return file == o.file && fileStart == o.fileStart && fileLength == o.fileLength && in == o.in && out == o.out; }
        juce::File file;             // the recorded pass (32-bit float WAV, session rate)
        juce::int64 fileStart = 0;   // timeline position of the file's first sample
        juce::int64 fileLength = 0;  // samples in the file
        juce::int64 in = 0, out = 0; // the part that is heard: [in, out)
        juce::int64 fileEnd() const { return fileStart + fileLength; }
    };
    const std::vector<Clip>& getClips(int track = 0) const { return lanes[(size_t) track].clips; }
    // moves the edges of clip `index` (clamped to the recorded audio, at least 50 ms long); re-renders
    void setClipEdges(int index, juce::int64 in, juce::int64 out, int track = 0);
    void removeClip(int index, int track = 0);
    // History of the player's steps (recordings, edge moves, deleting a track, BOUNCE, loading a backing): one
    // snapshot (backing + VOL, the guitar track's clips, its video) per step. UNDO / REDO move through it.
    // Since 2026-10-24 the processor keeps ONE history for the sound and the player (Ctrl+Z / Ctrl+Y and the
    // header arrows undo whatever was done last); onNewStep tells it that the player made a step.
    bool canUndo() const { return !undoSnaps.empty(); }
    bool canRedo() const { return !redoSnaps.empty(); }
    bool nextUndoIsBounce() const; // the next UNDO brings another backing track back (takes back a BOUNCE / delete / load)
    bool undo();                   // false: nothing to undo, or recording
    bool redo();
    std::function<void()> onNewStep;
    void clearRedo() { redoSnaps.clear(); } // a newer step elsewhere (the sound) ends the redo branch
    juce::String loadBackingAsStep(const juce::File& f); // LOAD BACKING by the user: an undoable step
    void deleteBacking();                                // the X / REMOVE: an undoable step
    void clearTake(int track = -1);    // remove a whole track, -1 = both (files stay in Recordings/Takes)

    // PROJECTS (owner 2026-12-09: come back to any recording, also after AMPSURD was closed): the player's whole state
    // - backing, every track's clips, VOL / PAN, the video take with its screen box, camera switches, cuts and other
    // pictures - as a tree that is saved to a file (Recordings/Projects). The recorded files stay where they are.
    juce::ValueTree getProject() const;
    // back to a saved state (an undo step). Empty = everything was there; otherwise which files are missing (what is
    // there is opened)
    juce::String openProject(const juce::ValueTree& project);
    void newProject();                 // an empty player (an undo step)
    bool isEmptyProject() const;       // no backing, no recording
    static juce::StringArray projectFiles(const juce::ValueTree& project); // the files it uses

    // --- VIDEO takes (standalone; camera: VideoCapture). A video take is one continuous recording from
    //     STOP; its camera file is kept with the take. Sync: the audio thread notes the wall clock when the
    //     pass starts; with the camera's first-frame time this gives the timeline position of video frame 0.
    //     VIDEO OFFSET (ms, + = the sound later) fine-tunes it by hand. ---
    void attachVideo(const juce::File& videoFile, juce::int64 firstFrameEpochMs); // message thread, after stop
    void dropVideo() { takeVideo = juce::File(); takeScreen = {}; videoCuts.clear(); videoAngles.clear(); videoUses.clear(); }
    // SCREEN BOX: the take's screen recording and when / where its box is shown (times = camera video time).
    // Attached after a video take (with attachVideo); setTakeScreen after the take = the box moved (no undo step).
    void setTakeScreen(const ampsurd::screen::Overlay& o) { takeScreen = o; }
    // seconds of sound per second of the computer's clock during the take (camera and screen pictures run on the
    // computer's clock; 1.0 = no correction: under a minute, or implausible). `why` = for the log.
    double measuredClockRate(juce::String* why = nullptr) const;
    // the rule behind it: audio seconds per computer second, 1 under a minute or more than 500 ppm off
    static double clockRateFrom(double audioSeconds, double computerSeconds, juce::String* why = nullptr);
    const ampsurd::screen::Overlay& getTakeScreen() const { return takeScreen; }
    bool takeHasVideo() const { return takeVideo.existsAsFile() && hasAnyTake(); }
    juce::File getTakeVideo() const { return takeVideo; }
    void setVideoOffsetMs(float ms) { videoOffsetMs.store(ms); }
    float getVideoOffsetMs() const { return videoOffsetMs.load(); }
    // seconds from video frame 0 to the first sample of audio that starts at timeline position `audioStart`
    double videoAudioLeadSeconds(juce::int64 audioStart) const
    {
        return videoLeadSeconds(videoFrame0Timeline, audioStart, sampleRate, videoOffsetMs.load());
    }
    // pure function (tests): + = the audio starts after video frame 0
    static double videoLeadSeconds(double frame0TimelineSamples, juce::int64 audioStart, double sr, double offsetMs)
    {
        return ((double) audioStart - frame0TimelineSamples) / sr + offsetMs / 1000.0;
    }
    // VIDEO TRACK (owner 2026-12-04): cuts in the video take (camera video time, see VideoEdit.h). Kept with the take,
    // an undo step each; they are used when the video is saved (SAVE AS... MP4 VIDEO) and when it plays.
    const std::vector<ampsurd::video::Cut>& getVideoCuts() const { return videoCuts; }
    void setVideoCuts(std::vector<ampsurd::video::Cut> cuts); // message thread; normalised; an undo step when changed
    // OTHER PICTURES (phases 2 + 3): a second camera, re-filmed parts, imported videos (VideoEdit.h: Angle, Use).
    // Kept with the take like the cuts, an undo step each change.
    const std::vector<ampsurd::video::Angle>& getVideoAngles() const { return videoAngles; }
    const std::vector<ampsurd::video::Use>& getVideoUses() const { return videoUses; }
    // CLIPS (owner 2026-12-10): videos laid out as clips (Arrange.h). Part of the project and of UNDO.
    const ampsurd::arrange::Arrangement& getClipsTimeline() const { return clipsTimeline; }
    void setClipsTimeline(const ampsurd::arrange::Arrangement& a, bool undoStep = true);
    // a new angle, shown where `uses` say (their angle index is set to the new one); returns its index
    int addVideoAngle(const ampsurd::video::Angle& a, const std::vector<ampsurd::video::Use>& uses, bool undoStep = true);
    void setVideoPictures(std::vector<ampsurd::video::Angle> angles, std::vector<ampsurd::video::Use> uses); // an undo step when changed
    ampsurd::video::Edit getVideoEdit() const { return { videoCuts, videoAngles, videoUses }; }
    // camera video time of a wall clock moment (epoch ms) while the song plays / records (the last PLAY / REC start;
    // the same sync as a video take's first frame)
    double cameraTimeOfWallClock(juce::int64 epochMs) const;
    // song time (seconds) <-> camera video time (seconds)
    double videoTimeOfSong(double songSeconds) const { return songSeconds + videoAudioLeadSeconds(0); }
    // where the recorded sound ends, in video time (the end of the last clip on any track; 0 = nothing recorded).
    // The saved video lasts at least this long, also when the camera stopped earlier (owner 2026-12-10).
    double videoTakeEndSeconds() const;
    double songTimeOfVideo(double videoSeconds) const { return videoSeconds - videoAudioLeadSeconds(0); }
    // the song position where video frame 0 is (seconds; can be < 0)
    double videoStartSongSeconds() const { return songTimeOfVideo(0.0); }
    bool isRendering() const { return adoptedGeneration.load() != renderGeneration.load(); }
    juce::String getRenderError() const { return renderError; }
    juce::String renderNow();          // blocking (tests): waits for the composite
    static constexpr double kCrossfadeSeconds = 0.010;

    // live recording: where the current pass starts and where the punch-in is (timeline samples, -1 = none)
    juce::int64 getPassStart(int track = 0) const { const auto& l = lanes[(size_t) track]; return l.passActive.load() ? l.passStart.load() : -1; }
    juce::int64 getPunchIn(int track = 0) const { return getState() == State::recording && isTrackRecording(track) ? lanes[(size_t) track].punchIn : -1; }

    // waveforms (message thread)
    juce::AudioThumbnail& getBackingThumbnail() { return backingThumb; }
    juce::AudioThumbnail& getTakeThumbnail(int track = 0) { return *lanes[(size_t) track].takeThumb; }
    juce::AudioThumbnail& getPassThumbnail(int track = 0) { return *lanes[(size_t) track].passThumb; }

    void setBackingGainDb(float db) { backingGainDb.store(db); }
    // the backing's balance (owner 2026-11-12: knobs on every track): -1 = left only .. 0 = as it is .. +1 = right only
    void setBackingPan(float p) { backingPan.store(juce::jlimit(-1.0f, 1.0f, p)); }
    float getBackingPan() const { return backingPan.load(); }
    static std::pair<double, double> balanceGains(float p) { return { p > 0.0f ? 1.0 - p : 1.0, p < 0.0f ? 1.0 + p : 1.0 }; }
    void setTakeGainDb(float db, int track = 0) { lanes[(size_t) track].gainDb.store(db); }
    // GUITAR PAN (-1 = left .. +1 = right; same law as the amps' PAN): where your guitar sits, always, and
    // it is RECORDED with it (panned left -> the take is in the left channel; for stereo layering with
    // BOUNCE). The take plays back as recorded. GUITAR VOL: the take's playback level, and the live guitar
    // on the monitors while recording; never changes the recorded file.
    // INPUT 2 PAN / VOL work the same way for the second input (PAN recorded, VOL = playback and monitoring)
    void setTakePan(float p, int track = 0) { lanes[(size_t) track].pan.store(juce::jlimit(-1.0f, 1.0f, p)); }
    float getTakePan(int track = 0) const { return lanes[(size_t) track].pan.load(); }
    float getBackingGainDb() const { return backingGainDb.load(); }
    float getTakeGainDb(int track = 0) const { return lanes[(size_t) track].gainDb.load(); }
    float getAndResetBackingPeak() { return backingPeak.exchange(0.0f); }
    float getAndResetTakePeak(int track = 0) { return lanes[(size_t) track].peak.exchange(0.0f); }
    float getAndResetInput2Peak() { return input2Peak.exchange(0.0f); } // the live INPUT 2 (raw), for its meter
    // INPUT 2 LISTEN (owner 2026-11-12): off = the live INPUT 2 is not on the speakers (a microphone would feed back);
    // it is still recorded when armed. On (default) = heard while armed, as before.
    void setInput2Listen(bool on) { input2Listen.store(on); }
    bool isInput2Listen() const { return input2Listen.load(); }

    // device input + output latency (from the audio device, in samples)
    void setDeviceLatencyProvider(std::function<int()> f) { deviceLatency = std::move(f); }
    void setOffsetMs(float ms) { offsetMs.store(ms); }
    float getOffsetMs() const { return offsetMs.load(); }
    double getCompensationMs(int track = 0) const; // what the next / current take is shifted by

    void exportAudio(const juce::File& dest, ExportOptions, std::function<void(const juce::String& error)> done);
    void bounce(std::function<void(const juce::String& error)> done);
    juce::String bounceNow(); // same, blocking (tests)
    bool isBusy() const { return busy.load(); }
    float getProgress() const { return progress.load(); }

    juce::File getRecordingsFolder() const;

    // SAVED VIDEO SOUND (owner 2026-12-09): a saved video's own sound while it is watched in the camera window - played
    // through AMPSURD (the song is stopped then), added before the safety limiter. Message thread.
    juce::String playFileSound(std::unique_ptr<juce::AudioFormatReader> reader, double fromSeconds); // empty = ok
    void seekFileSound(double seconds);
    void stopFileSound();
    bool isFileSoundPlaying() const { return fileSoundOn.load(); }
    double getFileSoundSeconds() const { return (double) fileSoundPos.load() / sampleRate; } // where it is in the file

    // for tests: render what an export would contain, at the session rate (no file)
    // `window` (timeline samples; empty = all): only that part, e.g. videoMixWindow() for a video's length
    juce::String renderMix(bool withBacking, juce::AudioBuffer<float>& out, int& startOffset, juce::Range<juce::int64> window = {});
    // the timeline part a video take of `videoSeconds` (from its frame 0) needs, with 2 s either side; empty for 0
    juce::Range<juce::int64> videoMixWindow(double videoSeconds) const;

    // ---- Metronome (heard, never recorded: added after the guitar is written to disk) ----
    // ON: clicks while stopped (free running), playing and recording; the grid starts at the song's
    // start (bar 1, beat 1 = 0:00). Count-in: REC from STOP first plays 1 or 2 bars of clicks.
    // Message thread (any time); the audio thread reads atomics.
    void setMetronome(bool on, double bpm, int beatsPerBar, bool compound, float volumeDb, int countInBars);
    // click sound: 0 = BEEP (short tone), 1 = HI-HAT (short bright noise: cuts through distorted guitar)
    void setClickSound(int s) { clickSound.store(juce::jlimit(0, 1, s)); }
    bool isCountingIn() const { return countInLeft.load(std::memory_order_relaxed) > 0; }
    int getCountInBeatsLeft() const;
    int getCurrentBeat() const { return currentBeat.load(std::memory_order_relaxed); } // 0-based in the bar, -1 = silent
    // CLICK track (owner 2026-12-14): the metronome as its own track above BACKING. In saved files: the clicks are
    // also in SAVE AS (audio, with or without backing) and in saved videos - only while the metronome is ON. Off by
    // default (the click is heard, never recorded). BOUNCE never takes it (the click stays its own track).
    void setClickInFiles(bool on) { clickInFiles.store(on); }
    bool isClickInFiles() const { return clickInFiles.load(); }
    bool isMetronomeOn() const { return clickOn.load(); }
    double getClickBpm() const { return clickBpm.load(); }
    int getClickBeats() const { return clickBeats.load(); }

    // DRUMS track (owner 2026-12-14): patterns + which pattern each bar plays (Drums.h). Tempo / beats = the
    // metronome's. Played with the song (before the limiter, like the backing); in saved files (SAVE AS, videos)
    // while IN SAVED FILES (on by default), never in BOUNCE. Every change by the user is an undo step (undoStep).
    const ampsurd::drums::Song& getDrums() const { return drums; }
    void setDrums(const ampsurd::drums::Song&, bool undoStep);
    void beginDrumsChange() { pushStep(); } // a slider drag: one undo step, then setDrums(..., false) while it moves
    void setDrumsInFiles(bool on) { drumsInFiles.store(on); }
    bool isDrumsInFiles() const { return drumsInFiles.load(); }
    void auditionDrum(int instrument, int velocity) { auditionReq.store(instrument * 4 + juce::jlimit(1, 3, velocity)); } // heard at once
    ampsurd::drums::Grid drumGrid() const; // at the session's sample rate: the metronome row (= the song's first bar)
    // TEMPO / METER CHANGES (owner 2026-12-15): part of the song (Drums.h TempoChange), an undo step each; the click,
    // the drums, the CLICK / DRUMS lanes and the saved files follow them. Before the first change: the metronome row.
    const std::vector<ampsurd::drums::TempoChange>& getTempoChanges() const { return drums.tempo; }
    void setTempoChanges(std::vector<ampsurd::drums::TempoChange>, bool undoStep);
    ampsurd::drums::TempoMap tempoMap() const; // message thread: the metronome row + the changes, at the session rate
    double getDrumsLengthSeconds() const;   // to the end of the last bar that plays something

    // the click's sound, one instance per grid (live; each saved file has its own)
    struct ClickParams { double sampleRate = 48000.0, bpm = 120.0; int beats = 4; bool compound = false; float volumeDb = -12.0f; int sound = 0; };
    struct ClickSynth
    {
        void restartGrid() noexcept { lastBeatIndex = std::numeric_limits<juce::int64>::min(); }
        // adds the clicks of samples [s0, s0 + n) of the beat grid (0 = the song's start) to out
        // (the tempo map gives where the clicks are: bpm / beats of ClickParams are not used)
        void render(double* out, int n, double s0, const ClickParams&, const ampsurd::drums::TempoMap&, std::atomic<int>* beatOut) noexcept;
        juce::int64 lastBeatIndex = std::numeric_limits<juce::int64>::min();
        int pos = -1, soundNow = 0;
        double freq = 1000.0, amp = 0.0;
        juce::uint32 hatSeed = 1;
        double hatX1 = 0.0, hatX2 = 0.0, hatDecay = 1.0;
    };
    // the click on top of limited music: soft-limited, only into the headroom left to -1 dBFS
    static void mixClickInto(double* L, double* R, const double* click, int n) noexcept;

    // Audio thread helper (public for tests): adds clicks for samples [s0, s0 + n) of the beat grid.
    void addClicks(double* L, double* R, int n, double s0, int source) noexcept; // source: 0 free, 1 song, 2 count-in

private:
    static bool validTrack(int t) { return t >= 0 && t < kTracks; }
    void startPass(int track);
    void startArmedPasses(bool onlyWithMaterial); // a pass for every armed track (only those with a take: false)
    // closes the passes (all tracks, or one) and adds their punched parts as clips - ONE undo step
    void endPasses(int onlyTrack = -1);
    void closePunches();
    void commitClips(int track, std::vector<Clip> next); // undo point + render
    void scheduleRender();
    juce::String renderComposite(int track, const std::vector<Clip>& list, juce::File& result, juce::int64& start, bool di = false);
    void adoptDi(int track, const juce::File& f, juce::int64 start);
    void loadDiForPlayback(int track);
    void seekDi(int track, juce::int64 pos);
public:
    static juce::File diFileFor(const juce::File& pass) { return pass.getSiblingFile(pass.getFileNameWithoutExtension() + " DI.wav"); }
private:
    void adoptComposite(int track, const juce::File& f, juce::int64 start);
    juce::int64 compensationSamples(int track) const;
    void loadTakeForPlayback(int track);
    void positionTransports(juce::int64 pos);
    juce::String runExport(const juce::File& dest, ExportOptions o);
    juce::File newBounceFile() const;
    juce::String adoptBounce(const juce::File& f);

    juce::AudioFormatManager formats;
    juce::TimeSliceThread readThread { "AMPSURD player" }, writeThread { "AMPSURD recorder" };

    // one playable file: reader -> read-ahead buffer (background thread) -> resampler (if needed)
    struct Track
    {
        std::unique_ptr<juce::BufferingAudioSource> buffering; // owns the reader source
        std::unique_ptr<juce::ResamplingAudioSource> resampler;
        double fileRate = 48000.0, ratio = 1.0;               // file samples per session sample
        juce::AudioSource& out() { return resampler ? (juce::AudioSource&) *resampler : (juce::AudioSource&) *buffering; }
    };
    std::unique_ptr<Track> makeTrack(const juce::File&, juce::String& error, juce::int64& sessionLength);
    std::unique_ptr<Track> makeTrack(std::unique_ptr<juce::AudioFormatReader>, juce::String& error, juce::int64& sessionLength);
    void seek(Track&, juce::int64 sessionPos);           // message thread, takes trackLock
    void waitReady(Track&, int timeoutMs);
    void readTrack(Track&, juce::AudioBuffer<float>&, int n, bool offline) noexcept; // audio thread, trackLock held
    void swapTrack(std::unique_ptr<Track>& slot, std::unique_ptr<Track> next);

    juce::File backingFile;
    juce::CriticalSection trackLock;
    std::unique_ptr<Track> backing;
    std::atomic<bool> backingReady { false };
    std::atomic<juce::int64> backingLength { 0 }; // session samples
    std::unique_ptr<Track> fileSound;              // a saved video's sound (trackLock)
    std::atomic<bool> fileSoundOn { false };
    std::atomic<juce::int64> fileSoundPos { 0 }, fileSoundLength { 0 }; // session samples
    juce::AudioBuffer<float> bufC;
    juce::AudioBuffer<float> bufD; // REAMP: the DI read (audio thread, before AMPSURD's processing)

    juce::CriticalSection writerLock; // guards every lane's writer

    // one recording track (GUITAR / INPUT 2)
    struct Lane
    {
        // the composite take (what plays)
        juce::File takeFile;
        std::unique_ptr<Track> take;
        std::atomic<bool> takeReady { false };
        std::atomic<juce::int64> takeStart { 0 }, takeLength { 0 };
        std::vector<Clip> clips;
        std::vector<Clip> renderedClips;     // the clips the current composite was made of (unchanged = no new render)
        // the pass being recorded
        std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> writer; // writerLock
        juce::int64 owed = 0;                 // (audio thread, writerLock) samples the disk could not take yet: written as silence
        std::atomic<juce::int64> dropped { 0 }; // of this pass, for the message
        std::atomic<bool> passActive { false }, passStartPending { false };
        std::atomic<bool> rec { false };     // punched in now (REC)
        std::atomic<bool> armed { false };
        std::atomic<juce::int64> passStart { 0 };       // timeline position of the pass file's first sample
        std::atomic<int> pendingCompensation { 0 };
        juce::int64 recSkip = 0;
        juce::File passFile;
        juce::int64 punchIn = -1;                        // timeline; -1 = from the pass start (first take)
        std::vector<std::pair<juce::int64, juce::int64>> passPunches;
        std::atomic<juce::int64> muteTakeFrom { std::numeric_limits<juce::int64>::max() }; // song position
        // levels
        std::atomic<float> gainDb { 0.0f }, pan { 0.0f }, peak { 0.0f };
        double g = 1.0;
        std::unique_ptr<juce::AudioThumbnail> takeThumb, passThumb;
        // DI (owner 2026-12-30): the composite of the clips' DI files (mono, the same timeline as the take)
        juce::File diFile;
        std::unique_ptr<Track> diTake;
        std::atomic<bool> diReady { false }, reamp { false };
        std::atomic<juce::int64> diStart { 0 };
        std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> diWriter; // writerLock
        juce::File diPassFile;
        bool diBroken = false;                // (audio thread, writerLock) a DI block could not be written: the pass has no DI
        std::vector<float> diRing;            // the raw input of the last 0.68 s (audio thread): delayed by AMPSURD's latency
        int diRingPos = 0;
        juce::int64 diSeekLatency = -1;       // AMPSURD's latency the DI was positioned for (REAMP)
    };
    std::array<Lane, kTracks> lanes;
    std::atomic<bool> input2Available { false };
    std::atomic<float> input2Peak { 0.0f };
    std::atomic<bool> input2Listen { true };
    double mon2L = 0.0, mon2R = 0.0;     // smoothed monitor gains of the live INPUT 2
    double pan2LiveL = 1.0, pan2LiveR = 1.0; // TWO PLAYERS: smoothed INPUT 2 PAN on player 2's live sound
    std::atomic<bool> twoPlayers { false };
    std::atomic<int> printTrack { -1 };            // PRINT running on this track
    std::atomic<bool> reampChangedByRec { false };
    std::atomic<juce::int64> loopFrom { 0 }, loopTo { 0 };
    std::atomic<bool> repeatOn { false }, loopJumpPending { false };
    struct LoopJumper final : juce::AsyncUpdater
    {
        std::function<void()> fn;
        void handleAsyncUpdate() override { if (fn) fn(); }
    } loopJumper;
    void processImpl(double* L, double* R, int n, int ampsurdLatency, bool offline, const float* in2, double* p2L, double* p2R,
                     const float* di1, const float* di2) noexcept;
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> demoWriter; // writerLock
    juce::File demoFile;
    std::atomic<bool> demoOn { false };
    std::atomic<juce::int64> demoWallMs { 0 }, demoSamples { 0 };
    juce::AudioBuffer<float> demoBuf;
    void liveForRecording(int track);              // REC on a REAMPing track: REAMP off, live guitar recorded
    juce::int64 printIn = 0, printOut = 0;
    std::array<bool, kTracks> printArmed {};
    std::vector<float> diScratch;                  // (audio thread)

    std::atomic<int> state { (int) State::stopped };
    std::atomic<juce::int64> songPos { 0 };
    juce::int64 playStartPos = 0;       // STOP returns here

    std::atomic<juce::int64> passWallMs { 0 }, passWallPos { 0 }; // wall clock (epoch ms) and song position when the pass started
    // the interface clock against the computer clock since the take began (audio thread writes)
    std::atomic<juce::int64> clkSamples { 0 };
    std::atomic<double> clkHostMs { 0.0 };
    std::atomic<bool> clkResetPending { false };
    double clkLastMs = 0.0; // (audio thread)
    int clkLastN = 0;       // (audio thread)
    juce::File takeVideo;
    ampsurd::screen::Overlay takeScreen;
    std::vector<ampsurd::video::Cut> videoCuts;
    std::vector<ampsurd::video::Angle> videoAngles;
    std::vector<ampsurd::video::Use> videoUses;
    ampsurd::arrange::Arrangement clipsTimeline;
    std::atomic<bool> playWallPending { false };
    std::atomic<juce::int64> playWallMs { 0 }, playWallPos { 0 }; // wall clock and song position when PLAY / REC started
    double videoFrame0Timeline = 0.0;
    std::atomic<float> videoOffsetMs { 0.0f };

    // clips + composite
    struct Snapshot
    {
        juce::File backing;                    // none = no backing track
        float backingGainDb = 0.0f;
        std::array<std::vector<Clip>, kTracks> clips;
        juce::File video;
        double videoFrame0 = 0.0;
        ampsurd::screen::Overlay screen;
        std::vector<ampsurd::video::Cut> cuts;
        std::vector<ampsurd::video::Angle> angles;
        std::vector<ampsurd::video::Use> uses;
        ampsurd::arrange::Arrangement clipsTimeline; // CLIPS (owner 2026-12-10)
        ampsurd::drums::Song drums;                  // DRUMS (owner 2026-12-14)
    };
    std::vector<Snapshot> undoSnaps, redoSnaps;
    Snapshot snapshot() const;
    void restore(const Snapshot&);
    void pushStep();                           // before a change: remember the state, new branch (no redo)
    std::atomic<int> renderGeneration { 0 }, adoptedGeneration { 0 };
    juce::String renderError;
    juce::ThreadPool renderJobs { juce::ThreadPoolOptions {}.withThreadName("AMPSURD composite").withNumberOfThreads(1) };

    juce::AudioThumbnailCache thumbCache { 8 };
    juce::AudioThumbnail backingThumb { 256, formats, thumbCache };

    std::function<int()> deviceLatency;
    std::atomic<float> offsetMs { 0.0f }, backingGainDb { 0.0f }, backingPan { 0.0f };
    std::atomic<float> backingPeak { 0.0f };
    double gB = 1.0;
    double liveL = 1.0, liveR = 1.0;      // smoothed monitor gains of the live guitar (recording only)
    double panLiveL = 1.0, panLiveR = 1.0; // smoothed GUITAR PAN on the live guitar (before recording)
    // metronome
    std::atomic<bool> clickOn { false }, clickCompound { false };
    std::atomic<double> clickBpm { 120.0 };
    std::atomic<int> clickBeats { 4 }, countInBars { 0 }, currentBeat { -1 };
    std::atomic<float> clickVolDb { -12.0f };
    std::atomic<juce::int64> countInLeft { 0 };
    juce::int64 countInEnd = 0, freeClickPos = 0;
    int clickSource = -1;         // which grid the last clicks came from (a change restarts the grid)
    std::atomic<int> clickSound { 0 };
    std::atomic<bool> clickInFiles { false };
    // drums: edited here (message thread); published as an immutable copy the audio thread picks up (try-lock, no
    // allocation there; old copies are freed here once the audio thread let go of them)
    ampsurd::drums::Song drums;
    void publishDrums();
    juce::SpinLock drumsLock;
    std::shared_ptr<const ampsurd::drums::Song> drumsLive, drumsAudio;
    std::vector<std::shared_ptr<const ampsurd::drums::Song>> drumsOld;
    std::shared_ptr<const ampsurd::drums::Kit> drumKit;
    ampsurd::drums::Sequencer drumSeq;
    std::atomic<bool> drumsInFiles { true };
    std::atomic<int> auditionReq { -1 };
    ClickSynth clickSynth;
    // the tempo map on the audio thread (rebuilt when the metronome row / the song / the rate changed)
    ampsurd::drums::TempoMap tempoAudio;
    const ampsurd::drums::Song* tempoAudioSong = nullptr;
    double tempoAudioKey[4] {};
    void updateTempoAudio() noexcept;
    ampsurd::drums::TempoMap freeMap;    // the free-running click (stopped): the metronome row
    ampsurd::drums::TempoMap countInMap; // written before countInLeft is set (the audio thread reads it while > 0)
    ClickParams clickParams() const noexcept;

    double sampleRate = 48000.0;
    int maxBlock = 512;
    std::atomic<int> lastAmpsurdLatency { 0 };
    juce::AudioBuffer<float> bufA, bufB, recBuf, zeroBuf;
    ampsurd::SafetyLimiter limiter;
    // the metronome is mixed AFTER the limiter (owner 2026-10-29: a loud click made the limiter duck the guitar):
    // clicks of a block are made here, delayed by the limiter's look-ahead (timing unchanged) and added with the
    // headroom that is left - the guitar is never turned down for a click
    std::vector<double> clickBlock, clickDelay;
    int clickDelayPos = 0;
    void mixClicks(double* L, double* R, int n) noexcept;

    juce::ThreadPool jobs { juce::ThreadPoolOptions {}.withThreadName("AMPSURD export").withNumberOfThreads(1) };
    std::atomic<bool> busy { false };
    std::atomic<float> progress { 0.0f };
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>>(true);
};
