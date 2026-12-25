#include "ampsurd/TightLow.h"

#include <algorithm>
#include <cmath>

namespace ampsurd
{
namespace
{
constexpr double kPi = 3.14159265358979323846;
}

void Lr4Split::setup(double f, double sr) noexcept
{
    f = std::clamp(f, 20.0, 0.45 * sr);
    if (f == freq && sr == fs) return;
    freq = f;
    fs = sr;
    // RBJ 2nd-order Butterworth (Q = 1/sqrt(2)); two in a row = LR4. The states stay (smooth when FREQ moves).
    const double w = 2.0 * kPi * f / sr, c = std::cos(w), sn = std::sin(w), alpha = sn / (2.0 * 0.7071067811865476);
    const double a0 = 1.0 + alpha;
    auto set = [&](Biquad& b, bool low) {
        const double k0 = low ? (1.0 - c) * 0.5 : (1.0 + c) * 0.5, k1 = low ? 1.0 - c : -(1.0 + c);
        b.b0 = k0 / a0;
        b.b1 = k1 / a0;
        b.b2 = k0 / a0;
        b.a1 = -2.0 * c / a0;
        b.a2 = (1.0 - alpha) / a0;
    };
    set(lp1, true); set(lp2, true); set(hp1, false); set(hp2, false);
}

void Lr4Split::reset() noexcept
{
    for (auto* b : { &lp1, &lp2, &hp1, &hp2 }) b->z1 = b->z2 = 0.0;
}

void Lr4Split::process(double x, double& low, double& high) noexcept
{
    low = lp2.run(lp1.run(x));
    // LR4: the high band is 360 degrees from the low band at the crossover - low + high is an allpass (flat level)
    high = hp2.run(hp1.run(x));
}

// ---------------------------------------------------------------------------------------------
void TightLow::prepare(double sr) noexcept
{
    fs = sr;
    attack = 1.0 - std::exp(-1.0 / (0.005 * sr));
    release = 1.0 - std::exp(-1.0 / (0.100 * sr));
    grSmooth = 1.0 - std::exp(-1.0 / (0.002 * sr));
    mixStep = 1.0 / (0.020 * sr);
    lastFreq = -1.0f;
    reset();
}

void TightLow::reset() noexcept
{
    splitL.reset();
    splitR.reset();
    env = 0.0;
    grDb = 0.0;
    mix = 0.0;
}

float TightLow::getAndResetMaxReductionDb() noexcept
{
    return maxGr.exchange(0.0f, std::memory_order_relaxed);
}

void TightLow::process(double* L, double* R, int n, const TightLowSettings& s) noexcept
{
    const double target = s.on ? 1.0 : 0.0;
    if (target == 0.0 && mix == 0.0)
    {
        if (env != 0.0 || grDb != 0.0) reset(); // off: bit-exact, starts fresh next time
        return;
    }
    if (s.freqHz != lastFreq)
    {
        lastFreq = s.freqHz;
        splitL.setup(std::clamp((double) s.freqHz, 100.0, 250.0), fs);
        splitR.setup(std::clamp((double) s.freqHz, 100.0, 250.0), fs);
    }
    const double thr = TightLowSettings::thresholdDb(std::clamp(s.sens, 0.0f, 100.0f));
    const double amount = std::clamp((double) s.amountDb, 0.0, 6.0);
    constexpr double knee = 6.0, slope = 0.75; // 4:1 above the threshold, a 6 dB soft knee
    for (int i = 0; i < n; ++i)
    {
        double lowL, highL, lowR = 0.0, highR = 0.0;
        splitL.process(L[i], lowL, highL);
        if (R != nullptr) splitR.process(R[i], lowR, highR);
        const double m = R != nullptr ? 0.5 * (lowL + lowR) : lowL;
        const double p = m * m * 2.0; // (a sine's RMS -> its level in dBFS)
        env += (p - env) * (p > env ? attack : release);
        const double over = 10.0 * std::log10(env + 1e-24) - thr;
        double want = over <= -knee * 0.5 ? 0.0 : over < knee * 0.5 ? slope * (over + knee * 0.5) * (over + knee * 0.5) / (2.0 * knee) : slope * over;
        want = std::min(want, amount);
        grDb += (want - grDb) * grSmooth;
        const double g = std::pow(10.0, -grDb / 20.0);
        mix = target > mix ? std::min(target, mix + mixStep) : std::max(target, mix - mixStep);
        const double outL = lowL * g + highL;
        L[i] = mix * outL + (1.0 - mix) * L[i];
        if (R != nullptr)
        {
            const double outR = lowR * g + highR;
            R[i] = mix * outR + (1.0 - mix) * R[i];
        }
        if ((float) (grDb * mix) > maxGr.load(std::memory_order_relaxed)) maxGr.store((float) (grDb * mix), std::memory_order_relaxed);
    }
}

// ---------------------------------------------------------------------------------------------
void LowMono::prepare(double sr) noexcept
{
    fs = sr;
    mixStep = 1.0 / (0.020 * sr);
    lastFreq = -1.0f;
    reset();
}

void LowMono::reset() noexcept
{
    splitL.reset();
    splitR.reset();
    mix = 0.0;
}

void LowMono::process(double* L, double* R, int n, const LowMonoSettings& s) noexcept
{
    const double target = s.on ? 1.0 : 0.0;
    if (R == nullptr || (target == 0.0 && mix == 0.0)) return;
    if (s.freqHz != lastFreq)
    {
        lastFreq = s.freqHz;
        splitL.setup(std::clamp((double) s.freqHz, 80.0, 200.0), fs);
        splitR.setup(std::clamp((double) s.freqHz, 80.0, 200.0), fs);
    }
    for (int i = 0; i < n; ++i)
    {
        double lowL, highL, lowR, highR;
        splitL.process(L[i], lowL, highL);
        splitR.process(R[i], lowR, highR);
        const double lowM = 0.5 * (lowL + lowR);
        mix = target > mix ? std::min(target, mix + mixStep) : std::max(target, mix - mixStep);
        L[i] = mix * (lowM + highL) + (1.0 - mix) * L[i];
        R[i] = mix * (lowM + highR) + (1.0 - mix) * R[i];
        if (mix == 0.0 && target == 0.0)
        {
            splitL.reset();
            splitR.reset();
        }
    }
}
} // namespace ampsurd
