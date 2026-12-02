#include "ampsurd/Enhancer.h"

#include <algorithm>
#include <cmath>

namespace ampsurd
{

namespace
{
constexpr double kPi = 3.14159265358979323846;
constexpr double kButterQ = 0.70710678118654752;
inline double onePole(double seconds, double sr) noexcept { return 1.0 - std::exp(-1.0 / (seconds * sr)); }
inline double clamp01(double v) noexcept { return std::clamp(v, 0.0, 1.0); }

constexpr double kSparkleHz = 2000.0;  // the band driven for SPARKLE (24 dB/oct): its 2nd / 3rd harmonics land at 4 - 12 kHz
constexpr double kSparkleOutHz = 3000.0; // what is added stays above this (24 dB/oct): the mids are never touched
constexpr double kSparkleDrive = 1.6;  // curve: tanh(1.6 u) / 1.6, u = the band divided by its own level
constexpr double kSparkleEven = 0.35;  // a little u^2 (even harmonics, warmer than odd ones alone)
constexpr double kAirHz = 4500.0;
constexpr double kPickHz = 2500.0, kPickQ = 0.8;
constexpr double kMudHz = 300.0, kMudQ = 1.0;
constexpr double kDetHpHz = 80.0;      // the MUD detector ignores what is below (palm-mute thump, rumble)
constexpr double kPickDetHz = 1000.0;  // PICK listens above this: a pick attack is clearest there, also in high gain
} // namespace

// ---------------------------------------------------------------------------------------------
// biquads (RBJ cookbook), transposed direct form II

void Enhancer::Biquad::setHighPass(double f, double q, double s) noexcept
{
    const double w = 2.0 * kPi * f / s, c = std::cos(w), al = std::sin(w) / (2.0 * q), a0 = 1.0 + al;
    b0 = (1.0 + c) * 0.5 / a0; b1 = -(1.0 + c) / a0; b2 = b0;
    a1 = -2.0 * c / a0; a2 = (1.0 - al) / a0;
}

void Enhancer::Biquad::setBandPass(double f, double q, double s) noexcept
{
    const double w = 2.0 * kPi * f / s, c = std::cos(w), al = std::sin(w) / (2.0 * q), a0 = 1.0 + al;
    b0 = al / a0; b1 = 0.0; b2 = -al / a0;
    a1 = -2.0 * c / a0; a2 = (1.0 - al) / a0;
}

void Enhancer::Biquad::setHighShelf(double f, double gainDb, double s) noexcept
{
    const double A = std::pow(10.0, gainDb / 40.0), w = 2.0 * kPi * f / s, c = std::cos(w), sn = std::sin(w);
    const double al = sn / 2.0 * std::sqrt(2.0), sq = 2.0 * std::sqrt(A) * al; // shelf slope S = 1
    const double a0 = (A + 1) - (A - 1) * c + sq;
    b0 = A * ((A + 1) + (A - 1) * c + sq) / a0;
    b1 = -2 * A * ((A - 1) + (A + 1) * c) / a0;
    b2 = A * ((A + 1) + (A - 1) * c - sq) / a0;
    a1 = 2 * ((A - 1) - (A + 1) * c) / a0;
    a2 = ((A + 1) - (A - 1) * c - sq) / a0;
}

// ---------------------------------------------------------------------------------------------

void Enhancer::prepare(double sampleRate, int)
{
    sr = sampleRate;
    const double nyq = 0.45 * sr;
    for (auto& c : ch)
    {
        c.sparkHp1.setHighPass(std::min(kSparkleHz, nyq), kButterQ, sr);
        c.sparkHp2 = c.sparkHp1;
        c.sparkOutHp1.setHighPass(std::min(kSparkleOutHz, nyq), kButterQ, sr);
        c.sparkOutHp2 = c.sparkOutHp1;
        c.air.setHighShelf(std::min(kAirHz, nyq), kAirMaxDb, sr);
        c.pickBp.setBandPass(std::min(kPickHz, nyq), kPickQ, sr);
        c.mudBp.setBandPass(kMudHz, kMudQ, sr);
    }
    detHp.setHighPass(kDetHpHz, kButterQ, sr);
    detMud.setBandPass(kMudHz, kMudQ, sr);
    detPick.setHighPass(std::min(kPickDetHz, nyq), kButterQ, sr);
    smooth = onePole(0.02, sr);
    sparkEnvAtt = onePole(0.005, sr);
    sparkEnvRel = onePole(0.050, sr);
    fastAtt = onePole(0.001, sr);
    fastRel = onePole(0.020, sr);
    slowAtt = onePole(0.050, sr);
    slowRel = onePole(0.300, sr);
    pickSmoothAtt = onePole(0.0005, sr);
    pickSmoothRel = onePole(0.040, sr);
    powCoef = onePole(0.060, sr);
    longCoef = onePole(3.0, sr);
    mudSmooth = onePole(0.015, sr);
    reset();
}

void Enhancer::reset() noexcept
{
    for (auto& c : ch) c.clear();
    detHp.clear();
    detMud.clear();
    detPick.clear();
    sparkEnv = fastEnv = slowEnv = mudPow = fullPow = 0.0;
    pickGain = mudGain = 1.0;
    longShareDb = kMudThresholdDb;
    onGain = sparkNow = pickNow = mudNow = 0.0;
    active = false;
}

void Enhancer::process(double* L, double* R, int n, const EnhancerSettings& s) noexcept
{
    if (L == nullptr || n <= 0) return;
    if (!s.on && !active) return; // off and faded out: untouched, nothing runs
    if (!active)
    {
        // waking up: start from silence in every filter / follower (the fade-in hides the start)
        for (auto& c : ch) c.clear();
        detHp.clear();
        detMud.clear();
        detPick.clear();
        sparkEnv = fastEnv = slowEnv = mudPow = fullPow = 0.0;
        pickGain = mudGain = 1.0;
        longShareDb = kMudThresholdDb;
        active = true;
    }

    const double amount = clamp01(s.amount);
    const double tOn = s.on ? 1.0 : 0.0;
    const double tSpark = s.sparkleOn ? clamp01(s.sparkle) * amount : 0.0;
    const double tPick = s.pickOn ? clamp01(s.pick) * amount : 0.0;
    const double tMud = s.mudOn ? clamp01(s.mud) * amount : 0.0;
    const int nch = R != nullptr ? 2 : 1;
    double* io[2] = { L, R };

    double sumH = 0.0, sumX = 0.0, maxPickDb = 0.0, maxMudDb = 0.0;
    for (int i = 0; i < n; ++i)
    {
        onGain += (tOn - onGain) * smooth;
        sparkNow += (tSpark - sparkNow) * smooth;
        pickNow += (tPick - pickNow) * smooth;
        mudNow += (tMud - mudNow) * smooth;

        const double m = nch == 2 ? 0.5 * (L[i] + R[i]) : L[i];

        // PICK: fast vs. slow power of the sound above 1 kHz - well above 0 dB only at the start of a note
        const double hm = detHp.process(m);
        const double pk = detPick.process(m);
        const double a = pk * pk;
        fastEnv += (a - fastEnv) * (a > fastEnv ? fastAtt : fastRel);
        slowEnv += (a - slowEnv) * (a > slowEnv ? slowAtt : slowRel);
        double pickDbNow = 0.0;
        if (fastEnv > 1e-12)
        {
            const double ratioDb = 10.0 * std::log10(fastEnv / std::max(slowEnv, 1e-18));
            pickDbNow = pickNow * kPickMaxDb * clamp01((ratioDb - 1.5) / 4.5); // the small swings of a steady sound: nothing
        }
        const double pickTarget = std::pow(10.0, pickDbNow / 20.0);
        pickGain += (pickTarget - pickGain) * (pickTarget > pickGain ? pickSmoothAtt : pickSmoothRel);

        // MUD: the low-mid band's share of the sound above 80 Hz. A tone whose usual share (3 s average, while playing)
        // is high gets a steady gentle cut; a moment above the tone's own usual share (chords on the low strings) more.
        const double dm = detMud.process(hm);
        mudPow += (dm * dm - mudPow) * powCoef;
        fullPow += (hm * hm - fullPow) * powCoef;
        double mudCutDb = 0.0;
        if (fullPow > 1e-9) // playing (above -90 dBFS): silence and tails do not move the average
        {
            const double shareDb = 10.0 * std::log10(std::max(mudPow, 1e-30) / fullPow);
            longShareDb += (shareDb - longShareDb) * longCoef;
            const double steady = kMudSteadyMaxDb * clamp01((longShareDb - kMudThresholdDb) / 6.0);
            const double buildUp = kMudBuildUpMaxDb * clamp01((shareDb - longShareDb - 1.0) / 5.0);
            mudCutDb = mudNow * (steady + buildUp);
        }
        const double mudTarget = std::pow(10.0, -mudCutDb / 20.0);
        mudGain += (mudTarget - mudGain) * mudSmooth;

        // SPARKLE: the level of the band above 3 kHz (both channels), the curve's input normalised by it
        double hp[2] = { 0.0, 0.0 };
        double bandPow = 0.0;
        for (int c = 0; c < nch; ++c)
        {
            hp[c] = ch[c].sparkHp2.process(ch[c].sparkHp1.process(io[c][i]));
            bandPow += hp[c] * hp[c];
        }
        bandPow /= nch;
        sparkEnv += (bandPow - sparkEnv) * (bandPow > sparkEnv ? sparkEnvAtt : sparkEnvRel);
        const double e = std::sqrt(sparkEnv) + 1e-7;

        for (int c = 0; c < nch; ++c)
        {
            double& x = io[c][i];
            auto& st = ch[c];
            const double dry = x;
            // harmonics: the curve's distortion only (the linear part taken out), at the band's own level
            const double u = std::clamp(hp[c] / e, -4.0, 4.0);
            const double d = std::tanh(kSparkleDrive * u) / kSparkleDrive - u + kSparkleEven * u * u;
            const double h = st.sparkOutHp2.process(st.sparkOutHp1.process(e * d)) * kSparkleMaxGain * sparkNow;
            const double airDelta = (st.air.process(dry) - dry) * sparkNow;
            const double pickDelta = (pickGain - 1.0) * st.pickBp.process(dry);
            const double mudDelta = (mudGain - 1.0) * st.mudBp.process(dry);
            const double wet = dry + h + airDelta + pickDelta + mudDelta;
            x = dry + onGain * (wet - dry);
            sumH += h * h;
            sumX += dry * dry;
        }
        maxPickDb = std::max(maxPickDb, 20.0 * std::log10(pickGain));
        maxMudDb = std::max(maxMudDb, -20.0 * std::log10(mudGain));
    }

    // meters
    const float sp = sumX > 1e-12 && sumH > 0.0 ? (float) (10.0 * std::log10(sumH / sumX)) : -100.0f;
    if (sp > sparkleDb.load(std::memory_order_relaxed)) sparkleDb.store(sp, std::memory_order_relaxed);
    if ((float) maxPickDb > pickDb.load(std::memory_order_relaxed)) pickDb.store((float) maxPickDb, std::memory_order_relaxed);
    if ((float) maxMudDb > mudDb.load(std::memory_order_relaxed)) mudDb.store((float) maxMudDb, std::memory_order_relaxed);

    if (!s.on && onGain < 1e-6)
    {
        onGain = 0.0;
        active = false; // faded out: from the next block on untouched
    }
}

} // namespace ampsurd
