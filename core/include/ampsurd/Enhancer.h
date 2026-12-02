#pragma once

// ENHANCE (owner 2026-12-02): quick help for a dull tone - one button for players who do not want to work with EQs
// and IRs. Three parts, each can be switched off on its own; AMOUNT scales all of them:
//
//   SPARKLE  new high harmonics (an "exciter"): the band above ~2 kHz is driven through a soft curve and only the
//            distortion it makes is added above 3 kHz (plus a gentle air shelf at 4.5 kHz). The drive follows the band's own level,
//            so the added harmonics stay the same share of the sound at any playing strength.
//   PICK     the pick attack: at the start of each note the presence band (~2.5 kHz) is raised for a moment
//            (fast vs. slow level of the sound above 1 kHz, like a transient shaper); sustained notes are left alone.
//   MUD      the boomy low-mids (~300 Hz) turned down: gently all the time when the tone is muddy as a whole (its
//            usual low-mid share above a limit), and more while they build up above the tone's own usual share
//            (e.g. chords on the low strings): a dynamic EQ.
//
// After the noise gate (silence stays silent), before DOUBLER / delays / reverb. No latency (IIR filters only).
// Off (and faded out): the output is bit-identical to the input and nothing is processed. Stereo-linked: the same
// gains on L and R (the image never moves).
// prepare(): non-RT. process(): audio thread, allocation- and lock-free.

#include <atomic>
#include <initializer_list>

namespace ampsurd
{

struct EnhancerSettings
{
    bool on = false;
    double amount = 0.7;    // AMOUNT: 0 .. 1 - scales the three parts (a part's strength = part x AMOUNT)
    bool sparkleOn = true;
    double sparkle = 0.7;   // 0 .. 1
    bool pickOn = true;
    double pick = 0.7;      // 0 .. 1
    bool mudOn = true;
    double mud = 0.7;       // 0 .. 1
};

class Enhancer
{
public:
    void prepare(double sampleRate, int maxBlock);
    void reset() noexcept;

    // L / R: the sound after the gate; R may be nullptr (mono)
    void process(double* L, double* R, int n, const EnhancerSettings& s) noexcept;

    bool isActive() const noexcept { return active; }

    // for the panel's meters (any thread): the largest values since the last call
    float getAndResetSparkleDb() noexcept { return sparkleDb.exchange(-100.0f); } // added harmonics vs. the sound, dB
    float getAndResetPickDb() noexcept { return pickDb.exchange(0.0f); }          // presence raised at the attack, dB
    float getAndResetMudDb() noexcept { return mudDb.exchange(0.0f); }            // low-mids turned down, dB (>= 0)

    // the parts at full strength (part 100 %, AMOUNT 100 %) (exposed for the tests)
    static constexpr double kSparkleMaxGain = 1.0;  // level of the added harmonics
    static constexpr double kAirMaxDb = 3.0;        // air shelf at 4.5 kHz
    static constexpr double kPickMaxDb = 9.0;       // presence raised at a hard attack
    static constexpr double kMudSteadyMaxDb = 4.0;  // steady low-mid cut of a tone that is muddy all the time
    static constexpr double kMudBuildUpMaxDb = 6.0; // more while the low-mids build up above the tone's usual share
    static constexpr double kMudThresholdDb = -7.0; // usual low-mid share (vs. the sound above 80 Hz) where the steady cut starts

    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        double process(double x) noexcept
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
        void clear() noexcept { z1 = z2 = 0.0; }
        void setHighPass(double f, double q, double sr) noexcept;
        void setBandPass(double f, double q, double sr) noexcept; // 0 dB at f
        void setHighShelf(double f, double gainDb, double sr) noexcept;
    };

private:
    struct Channel
    {
        Biquad sparkHp1, sparkHp2, sparkOutHp1, sparkOutHp2, air, pickBp, mudBp;
        void clear() noexcept
        {
            for (auto* b : { &sparkHp1, &sparkHp2, &sparkOutHp1, &sparkOutHp2, &air, &pickBp, &mudBp })
                b->clear();
        }
    };

    double sr = 48000.0;
    bool active = false;
    Channel ch[2];
    Biquad detHp, detMud, detPick; // detectors on the mono sum

    // smoothed controls (20 ms), so no setting change clicks
    double onGain = 0.0, sparkNow = 0.0, pickNow = 0.0, mudNow = 0.0, smooth = 0.0;
    // detectors
    double sparkEnv = 0.0, sparkEnvAtt = 0.0, sparkEnvRel = 0.0;
    double fastEnv = 0.0, slowEnv = 0.0, fastAtt = 0.0, fastRel = 0.0, slowAtt = 0.0, slowRel = 0.0;
    double pickGain = 1.0, pickSmoothAtt = 0.0, pickSmoothRel = 0.0;
    double mudPow = 0.0, fullPow = 0.0, powCoef = 0.0, mudGain = 1.0, mudSmooth = 0.0;
    double longShareDb = kMudThresholdDb, longCoef = 0.0;

    std::atomic<float> sparkleDb { -100.0f }, pickDb { 0.0f }, mudDb { 0.0f };
};

} // namespace ampsurd
