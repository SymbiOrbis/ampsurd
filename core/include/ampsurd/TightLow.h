#pragma once

// Low-end tools from the HiMMP study (Heaviness in Metal Music Production, University of Huddersfield, owner
// 2026-12-25):
//
// TightLow: dynamic control of the low band for palm mutes. Most producers in the study used multiband compression /
//   dynamic EQ below ~200 Hz on rhythm guitars (about 2-3 dB on chugging parts): palm mutes stop booming, open chords
//   stay full. The signal is split with a Linkwitz-Riley crossover (LR4: the two bands add up flat, no latency); only
//   the low band is turned down, by at most AMOUNT, when its level goes over the threshold set by SENS (detector on
//   the low band of both sides, ~5 ms attack, ~100 ms release, a smooth knee - no pumping, no clicks).
//
// LowMono: everything below FREQ summed to mono (LR4 split, no latency), above it stays stereo - the lows centred,
//   the width from the highs (amps panned L100 / R100).
//
// Both: off = bit-exact bypass; switching on / off crossfades (20 ms) between the dry and the processed signal.
// prepare(): non-RT. process(): audio thread, no allocation.

#include <atomic>

namespace ampsurd
{
// a 4th-order Linkwitz-Riley crossover for one channel: two 2nd-order Butterworth sections per band
class Lr4Split
{
public:
    void setup(double frequencyHz, double sampleRate) noexcept;
    void reset() noexcept;
    void process(double x, double& low, double& high) noexcept;

private:
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        double run(double x) noexcept
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };
    Biquad lp1, lp2, hp1, hp2;
    double freq = 0.0, fs = 0.0;
};

struct TightLowSettings
{
    bool on = false;
    float amountDb = 3.0f;   // the most the low band is turned down, 0 .. 6 dB
    float freqHz = 180.0f;   // crossover, 100 .. 250 Hz
    float sens = 50.0f;      // 0 .. 100 %: the threshold from -10 dBFS (0 %) to -40 dBFS (100 %) of the low band
    static double thresholdDb(float sens) noexcept { return -10.0 - 0.3 * (double) sens; }
};

class TightLow
{
public:
    void prepare(double sampleRate) noexcept;
    void reset() noexcept;
    void process(double* L, double* R, int n, const TightLowSettings& s) noexcept; // R may be nullptr (mono)
    // the largest reduction since the last call (dB, >= 0) - the meter
    float getAndResetMaxReductionDb() noexcept;
    float getCurrentReductionDb() const noexcept { return (float) grDb; }

private:
    Lr4Split splitL, splitR;
    double fs = 48000.0, env = 0.0, grDb = 0.0, mix = 0.0, attack = 0.0, release = 0.0, grSmooth = 0.0, mixStep = 0.0;
    std::atomic<float> maxGr { 0.0f }; // read by the UI
    float lastFreq = -1.0f;
};

struct LowMonoSettings
{
    bool on = false;
    float freqHz = 120.0f; // 80 .. 200 Hz
};

class LowMono
{
public:
    void prepare(double sampleRate) noexcept;
    void reset() noexcept;
    void process(double* L, double* R, int n, const LowMonoSettings& s) noexcept;

private:
    Lr4Split splitL, splitR;
    double fs = 48000.0, mix = 0.0, mixStep = 0.0;
    float lastFreq = -1.0f;
};
} // namespace ampsurd
