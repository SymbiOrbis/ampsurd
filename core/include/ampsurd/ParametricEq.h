#pragma once

// ParametricEq: 10 bands per capture path.
//   band 1      LOW CUT  (high-pass, 12 dB/octave, frequency + resonance Q). Off at 20 Hz.
//   bands 2-9   bells (frequency, gain, Q)
//   band 10     HIGH CUT (low-pass, 12 dB/octave, frequency + resonance Q). Off at 20 kHz.
//
// Uses Andrew Simper's trapezoidal state-variable filter, which stays stable and
// click-free while parameters move. Parameters are smoothed and coefficients are
// recomputed every 16 samples. A bell at exactly 0 dB, or a cut band at its end stop,
// costs nothing, and the whole EQ is bit-transparent when everything is at default.
//
// AUTO LEVEL (always on): the EQ output is compensated so that the overall loudness stays the same -
// boosting makes the EQ turn itself down (no clipping), cutting makes it turn up. The amount comes
// from the curve's average power over a typical guitar spectrum (autoLevelDb), recomputed only when
// the bands change, smoothed like the bands. A flat EQ is untouched (bit-identical).
//
// VOLUME (owner 2026-12-16): a deliberate gain after AUTO LEVEL that raises / lowers the whole curve
// (setOutputGainDb, -12 ... +12 dB, smoothed like AUTO LEVEL). 0 dB and flat = untouched.
//
// prepare(): non-RT. setBands()/setOutputGainDb()/process(): audio thread (no allocation).

#include <array>

namespace ampsurd
{

struct EqBand
{
    float freqHz = 1000.0f;
    float gainDb = 0.0f; // ignored by the two cut bands
    float q = 1.0f;
};

class ParametricEq
{
public:
    static constexpr int kNumBands = 10;
    static constexpr float kMinFreq = 20.0f, kMaxFreq = 20000.0f;
    static constexpr float kMinGain = -18.0f, kMaxGain = 18.0f;
    static constexpr float kMinQ = 0.3f, kMaxQ = 10.0f;
    static constexpr float kMinCutQ = 0.5f, kMaxCutQ = 2.0f; // resonance range of the cut bands

    enum class BandType { bell, lowCut, highCut };
    static BandType bandType(int band) noexcept
    {
        return band == 0 ? BandType::lowCut : band == kNumBands - 1 ? BandType::highCut : BandType::bell;
    }
    // A cut band at its end stop (20 Hz / 20 kHz) is switched off.
    static bool isCutActive(int band, float freqHz) noexcept
    {
        return bandType(band) == BandType::lowCut ? freqHz > 21.0f
             : bandType(band) == BandType::highCut ? freqHz < 19800.0f
                                                    : false;
    }

    static std::array<EqBand, kNumBands> defaultBands();

    // The same bands with every band switched off (bells at 0 dB, cuts at their end stops).
    // Used for "EQ OFF": the EQ glides to flat instead of jumping, so switching never clicks.
    static std::array<EqBand, kNumBands> neutralised(std::array<EqBand, kNumBands> bands) noexcept;

    // True if the bands have no effect at all (every bell at 0 dB, both cuts off).
    static bool isFlat(const std::array<EqBand, kNumBands>& bands) noexcept;

    void prepare(double sampleRate);
    void reset() noexcept;

    // Audio thread: targets for the next process() call.
    void setBands(const std::array<EqBand, kNumBands>& targets) noexcept;
    void setOutputGainDb(double db) noexcept; // VOLUME: the whole curve up / down
    static constexpr float kMinOutDb = -12.0f, kMaxOutDb = 12.0f;

    void process(double* x, int n) noexcept;

    // Magnitude response in dB of a set of bands (for drawing the curve, any thread).
    static double magnitudeDb(const std::array<EqBand, kNumBands>& bands, double freqHz, double sampleRate);

    // AUTO LEVEL: output gain in dB that keeps the loudness of a guitar signal unchanged (0 when flat).
    static double autoLevelDb(const std::array<EqBand, kNumBands>& bands, double sampleRate);
    static constexpr double kMaxAutoBoostDb = 12.0, kMaxAutoCutDb = 18.0;

private:
    struct State
    {
        BandType type = BandType::bell;
        int index = 0;
        // smoothed parameters (log-frequency, dB, log-Q)
        double logF = 0, gain = 0, logQ = 0;
        double tLogF = 0, tGain = 0, tLogQ = 0;
        // coefficients and state
        double a1 = 0, a2 = 0, a3 = 0, m1 = 0, k = 0;
        double ic1 = 0, ic2 = 0;
        bool active = false;
    };

    void updateCoefficients(State& s) noexcept;

    double fs = 48000.0;
    double smoothCoef = 0.0; // per 16-sample step
    std::array<EqBand, kNumBands> lastTargets {};
    bool haveTargets = false;
    double levelTarget = 1.0, level = 1.0, levelCoef = 0.0;
    double autoGain = 1.0, outDb = 0.0; // levelTarget = autoGain x VOLUME
    std::array<State, kNumBands> bands {};
};

} // namespace ampsurd
