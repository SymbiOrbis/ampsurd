#pragma once

// Engine: AMPSURD's five fixed capture paths and the mixer.
//
//   in ─┬─ slot 1: capture → [IR → IR EQ] → align (time/polarity/phase) → EQ → mix gain ─┐
//       ├─ slot 2 ...                                                    ├─ Σ (blend or
//       └─ slot 5 ...                                                    ┘   Frankenstein) → GLOBAL EQ → out L/R
//
// PAN (per amp, stereo output): constant power with the centre at 0 dB (a centred amp is exactly as
// before, both channels identical); hard left/right = +3 dB on one channel, nothing on the other.
//
// MIX LAW (see docs/REVIEW.md §5 and tools/mix_experiment):
//   1. Percentages: p_i = w_i / Σ w_j over audible loaded slots (mute/solo aware), Σ p_i = 1.
//      Stored fader values w_i are never modified by mute/solo.
//   2. Loudness compensation G keeps the mix as loud as the percentage-weighted average of
//      the individual captures:   G = sqrt( Σ p_i C_ii / Σ_ij p_i p_j C_ij )
//      where C is the measured, loudness-weighted (ITU-R BS.1770 K-weighting) covariance of
//      the aligned, level-matched capture outputs for a guitar-like test signal. G is a STATIC gain that only changes when the
//      mix, the captures or the alignment change - it never reacts to the playing, so
//      dynamics are untouched. Limited to [-6, +7] dB; until a capture has been measured it
//      is treated as fully coherent (G = 1, i.e. never louder than expected).
//   3. Path gain = p_i * G * levelGain_i, smoothed (no zipper noise, no clicks on mute/solo).
//   4. TONE of the blend (BlendToneEq.h): the same law per frequency band, G_b; the blend gets a smoothed
//      EQ of G_b / G so every band has the weighted average power of its amps (without it a 50:50 blend of
//      two different amps was 2-4 dB darker in the highs). First from the test-signal covariance, then from
//      the covariance learned while playing (BlendToneTracker: includes the amps' EQs and your playing;
//      averaged over ~6 s, so it never follows single notes). One amp alone: no EQ at all.
//
// Threading: prepare() non-RT with audio stopped; setCovariance() from any thread;
// process() on the audio thread only (lock-free, allocation-free).

#include <array>
#include <atomic>
#include <vector>

#include "ampsurd/BlendToneEq.h"
#include "ampsurd/CaptureSlot.h"
#include "ampsurd/Frankenstein.h"
#include "ampsurd/IrSlot.h"
#include "ampsurd/NoiseGate.h"
#include "ampsurd/ParallelRunner.h"
#include "ampsurd/ParametricEq.h"
#include "ampsurd/PathAligner.h"

namespace ampsurd
{

constexpr int kNumSlots = 5;
constexpr int kNumPedals = 2; // capture blocks BEFORE each amp (serial chain, owner 2026-10-28): e.g. boost -> amp
static_assert(BlendToneTracker::kSlots == kNumSlots, "tracker size");

struct SlotSettings
{
    float mix = 20.0f;          // stored fader value (relative weight), 0..100
    bool mute = false;
    bool solo = false;
    bool eqEnabled = true;
    float eqOutDb = 0.0f;       // the EQ's VOLUME (owner 2026-12-16): the whole curve up / down
    std::array<EqBand, ParametricEq::kNumBands> eq = ParametricEq::defaultBands();
    double delaySamples = 0.0;  // total alignment delay applied to this path (>= 0)
    double polarity = 1.0;      // +1 / -1
    double phaseRadians = 0.0;  // frequency-independent phase rotation
    double levelGain = 1.0;     // level match (from the capture's measured loudness), linear
    float pan = 0.0f;           // -1 = hard left, 0 = centre, +1 = hard right
    double inputTrim = 1.0;     // input calibration: drives this capture at the level it was recorded at (linear)
    bool irEnabled = true;      // IR ON / BYPASS (only matters when an IR is loaded)
    bool irEqEnabled = true;    // the IR's own EQ (bypassed together with the IR)
    float irEqOutDb = 0.0f;     // its VOLUME
    std::array<EqBand, ParametricEq::kNumBands> irEq = ParametricEq::defaultBands();
    double ampGain = -1.0;      // AMPSURD amp: its GAIN knob (0..10); -1 = a plain capture
    std::array<bool, kNumPedals> pedalOn {};          // a pedal capture before the amp (only if one is loaded)
    std::array<double, kNumPedals> pedalLevel { 1.0, 1.0 }; // its output level into the next block (linear)
    // this amp's own noise gate (owner 2026-11-12), in addition to the global one: listens to the guitar going into
    // this amp, silences this amp's sound after its chain
    bool gateOn = false;
    float gateThresholdDb = NoiseGate::kDefaultThresholdDb;
    float gateDecayMs = NoiseGate::kDefaultDecayMs;
    // TWO PLAYERS (owner 2026-11-12): whose amp this is - 0 = player 1 (the guitar input), 1 = player 2 (input 2)
    int player = 0;
};

struct EngineSettings
{
    std::array<SlotSettings, kNumSlots> slots {};
    FrankensteinSettings frankenstein {};   // frequency-split blending replaces the fader blend when enabled
    bool globalEqEnabled = false;           // final tone-shaping EQ on the blended signal
    float globalEqOutDb = 0.0f;             // its VOLUME
    std::array<EqBand, ParametricEq::kNumBands> globalEq = ParametricEq::defaultBands();
    bool rotationActive = false; // true when any path uses phase rotation
    // TWO PLAYERS: each amp plays its player's guitar (SlotSettings::player); each player's amps are mixed on their
    // own (mix law, solo, blend tone per player) into that player's output. Frankenstein is off meanwhile.
    bool twoPlayers = false;
};

class Engine
{
public:
    static constexpr double kMaxCompensationDb = 7.0;
    static constexpr double kMinCompensationDb = -6.0;

    Engine();

    // Non-RT, audio stopped. maxDelayMs: largest alignment delay that will ever be requested.
    void prepare(double sampleRate, int maxBlockSize, double maxDelayMs);

    CaptureSlot& getSlot(int i) noexcept { return slots[(size_t) i]; }
    // audio thread: ms the audio thread has waited for helper cores so far (the log tells a paused helper apart)
    double helperWaitMsTotal() const noexcept { return runner.waitedMsTotal(); }
    // audio thread, after process(): where the last block's time went (ms, wall clock) - the log shows it for a
    // dropout (owner 2026-11-09: "which part took how long"). Paths on helper cores run at the same time, so
    // the parts of all paths can add up to more than `paths`.
    struct BlockTimes
    {
        enum Part { pedals, amp, cabinet, eq, kParts }; // cabinet = tone stack + IR + IR EQ; eq = input trim, align, EQ
        std::array<std::array<float, kParts>, kNumSlots> path {};
        std::array<bool, kNumSlots> ran {};
        float paths = 0.0f; // all paths together (step 2)
        float mix = 0.0f;   // splitting, mix law, blend tone, Frankenstein, global EQ
    };
    const BlockTimes& lastTimes() const noexcept { return times; }
    // pedal k of amp i: a capture played BEFORE the amp (its own sample rate / resampling like any capture).
    // Bypassed or empty = the amp gets the guitar straight (20 ms crossfade); a bypassed pedal does not run.
    CaptureSlot& getPedal(int i, int k) noexcept { return pedals[(size_t) i][(size_t) k]; }
    IrSlot& getIrSlot(int i) noexcept { return irSlots[(size_t) i]; }
    // AMPSURD amp: its tone controls (BASS / MID / TREBLE) as a short minimum-phase filter after the amp, before the
    // cabinet IR. Empty (all knobs at noon, or a plain capture) = the signal passes untouched.
    IrSlot& getToneStack(int i) noexcept { return toneStacks[(size_t) i]; }

    // Any thread. C[i][j] = covariance of aligned capture outputs; valid[i] = slot i measured.
    // This form has no band data: the blend's tone is not corrected.
    void setCovariance(const std::array<std::array<double, kNumSlots>, kNumSlots>& C,
                       const std::array<bool, kNumSlots>& valid) noexcept;
    using Matrix = std::array<std::array<double, kNumSlots>, kNumSlots>;
    // With the covariance split into the BlendToneEq bands: the blend's tone is corrected too.
    void setCovariance(const Matrix& C, const std::array<bool, kNumSlots>& valid,
                       const std::array<Matrix, BlendToneEq::kBands>& bands) noexcept;

    // Pure function: the blend EQ (dB per BlendToneEq band) on top of the broadband G. All 0 when fewer
    // than two measured amps are audible.
    static BlendToneEq::Gains computeToneCorrection(const std::array<double, kNumSlots>& p,
                                                    const std::array<Matrix, BlendToneEq::kBands>& bands,
                                                    const std::array<bool, kNumSlots>& valid,
                                                    const std::array<std::array<double, 2>, kNumSlots>& pan, double G) noexcept;
    // Any thread (diagnostics / tests): the blend EQ currently wanted for band b (dB).
    float getToneCorrectionDb(int b) const noexcept { return toneDb[(size_t) b].load(std::memory_order_relaxed); }
    // Any thread: 0 = the blend EQ comes from the test-signal measurement, 1 = from what was learned while playing.
    float getToneLearned() const noexcept { return toneConfidence.load(std::memory_order_relaxed); }

    // Audio thread. Outputs must not alias the input; n <= maxBlockSize.
    void process(const double* in, double* outL, double* outR, int n, const EngineSettings& settings) noexcept
    {
        process(in, outL, outR, n, settings, nullptr, nullptr, nullptr);
    }
    // TWO PLAYERS: in2 = player 2's guitar, out2L / out2R = player 2's amps (all three needed, else one player;
    // out2 is then silent). Player 1 = in -> outL / outR as always.
    void process(const double* in, double* outL, double* outR, int n, const EngineSettings& settings,
                 const double* in2, double* out2L, double* out2R) noexcept;
    // Pure function: the slots of player `g` only (TWO PLAYERS), as a "loaded" mask
    static std::array<bool, kNumSlots> playerMask(const EngineSettings& s, const std::array<bool, kNumSlots>& isLoaded, int g) noexcept;
    // Mono convenience (tests / tools): left channel only.
    void process(const double* in, double* out, int n, const EngineSettings& settings) noexcept
    {
        process(in, out, nullptr, n, settings);
    }

    // Non-RT (call before / instead of prepare, audio stopped): use several CPU cores for the amp
    // paths. workers = -1: as many as useful on this computer, 0: single core.
    void setMultiCore(int workers);
    int getNumWorkers() const noexcept { return runner.numWorkers(); }
    // Any thread (diagnostics): how many amp paths are currently processed (silent ones sleep).
    int getActivePaths() const noexcept { return activePaths.load(std::memory_order_relaxed); }

    // Pan gains {left, right}: constant power, centre = exactly {1, 1}.
    static std::array<double, 2> panGains(float pan) noexcept;

    // Any thread (diagnostics / UI).
    float getEffectivePercent(int i) const noexcept { return effectivePercent[(size_t) i].load(std::memory_order_relaxed); }
    bool isSlotLoaded(int i) const noexcept { return loaded[(size_t) i].load(std::memory_order_relaxed); }
    float getCompensationDb() const noexcept { return compensationDb.load(std::memory_order_relaxed); }

    // Pure function used by process() and by the tests / experiment tool.
    static double computeCompensation(const std::array<double, kNumSlots>& p,
                                      const std::array<std::array<double, kNumSlots>, kNumSlots>& C,
                                      const std::array<bool, kNumSlots>& valid) noexcept;
    // With PAN: loudness = sum of both channels' powers (as ITU-R BS.1770 does), so amps panned apart
    // (which add less coherently) are compensated too. All centred -> identical to the mono version.
    static double computeCompensation(const std::array<double, kNumSlots>& p,
                                      const std::array<std::array<double, kNumSlots>, kNumSlots>& C,
                                      const std::array<bool, kNumSlots>& valid,
                                      const std::array<std::array<double, 2>, kNumSlots>& pan) noexcept;

    // Pure function: loaded && !muted && (no solo || soloed).
    static std::array<bool, kNumSlots> computeAudible(const EngineSettings& s, const std::array<bool, kNumSlots>& isLoaded) noexcept;

    // Pure function: effective percentages (sum to 1 over audible loaded slots).
    static std::array<double, kNumSlots> computeProportions(const EngineSettings& s,
                                                            const std::array<bool, kNumSlots>& isLoaded) noexcept;

private:
    std::array<CaptureSlot, kNumSlots> slots;
    std::array<std::array<CaptureSlot, kNumPedals>, kNumSlots> pedals;
    std::array<std::array<double, kNumPedals>, kNumSlots> pedalMix {}, pedalGain {}; // smoothed in / out, level
    std::vector<double> pedalBuf;                // one per slot
    std::array<IrSlot, kNumSlots> irSlots;
    std::array<IrSlot, kNumSlots> toneStacks;
    std::array<ParametricEq, kNumSlots> irEqs;
    std::array<PathAligner, kNumSlots> aligners;
    std::array<ParametricEq, kNumSlots> eqs;
    std::array<NoiseGate, kNumSlots> gates; // per-amp noise gates
    ParametricEq globalEq, globalEqR, globalEq2, globalEq2R; // 2: player 2 (TWO PLAYERS)
    std::array<double, kNumSlots> gains {}, gainsR {};

    std::array<std::array<std::atomic<double>, kNumSlots>, kNumSlots> cov;
    std::array<std::atomic<bool>, kNumSlots> covValid;
    std::array<std::array<std::array<std::atomic<double>, kNumSlots>, kNumSlots>, BlendToneEq::kBands> bandCov;
    std::atomic<bool> bandCovValid { false };
    BlendToneEq blendTone, blendTone2;
    BlendToneTracker toneTracker;                       // learns the blend's tone while you play
    std::array<std::array<double, 4>, kNumSlots> trackSig {}; // loaded / delay / polarity / phase seen by the tracker
    std::array<std::atomic<float>, BlendToneEq::kBands> toneDb {};
    std::atomic<float> toneConfidence { 0.0f };

    std::array<std::atomic<float>, kNumSlots> effectivePercent;
    std::array<std::atomic<bool>, kNumSlots> loaded;
    std::atomic<float> compensationDb { 0.0f };

    std::vector<double> scratch, frankOut, frankOutR, scratchR;
    FrankensteinMixer frankenstein;
    FrankensteinMixer splitter;       // Frankenstein NOTES mode: splits the guitar before the amps
    std::vector<double> splitIn;     // one input per slot (NOTES mode)
    bool notesRouting = false, splitterSnap = true;
    std::vector<double> trimBuf;                 // calibrated inputs (one per slot)
    std::array<double, kNumSlots> trimNow {};    // smoothed input trims (no zipper noise when changed)
    double trimCoef = 0.0;

    // Silent amps sleep: a path that cannot be heard (muted, 0 %, not in the Frankenstein layout)
    // stops being processed 0.5 s after it went silent; when it is needed again it runs 100 ms
    // unheard (fresh internal state) before it fades in, exactly like a newly loaded capture.
    std::array<bool, kNumSlots> asleep {};
    std::array<int, kNumSlots> holdLeft {}, warmLeft {};
    int holdSamples = 24000, warmSamples = 4800;
    std::atomic<int> activePaths { 0 };

    // parallel amp paths (one job per running path)
    ParallelRunner runner;
    int wantedWorkers = -1;
    struct PathJob
    {
        Engine* engine = nullptr;
        const EngineSettings* settings = nullptr;
        const double* in = nullptr;
        const double* in2 = nullptr; // TWO PLAYERS: player 2's guitar (nullptr = one player)
        int n = 0, stride = 0;
        double rotationMix = 0.0;
        std::array<int, kNumSlots> slot {};
    } job;
    static void runPathJob(void* context, int index) noexcept;
    void processPath(int i, const EngineSettings& s, const double* in, int n, int stride, double rotationMix) noexcept;
    double routeGain = 1.0, routeStep = 0.001; // short dip while switching TONE <-> NOTES
    double frankMix = 0.0, frankCoef = 0.0;
    double gainCoef = 0.0;
    double sampleRate = 48000.0;
    BlockTimes times;
};

} // namespace ampsurd
