#include "Drums.h"

#include <cmath>

namespace ampsurd::drums
{
juce::String instrumentName(int i)
{
    static const char* names[] = { "KICK", "SNARE", "HI-HAT", "OPEN HAT", "TOM HIGH", "TOM LOW", "CRASH", "RIDE" };
    return juce::isPositiveAndBelow(i, (int) kNumInstruments) ? juce::String(names[i]) : juce::String();
}

float velocityGain(int v)
{
    switch (v)
    {
        case soft: return 0.45f;
        case normal: return 0.75f;
        case accent: return 1.0f;
        default: return 0.0f;
    }
}

bool Pattern::isEmpty() const
{
    for (const auto& row : hits)
        for (auto h : row)
            if (h != off) return false;
    return true;
}

bool Song::isEmpty() const { return lastSoundingBar() < 0; }

int Song::lastSoundingBar() const
{
    for (int b = (int) bars.size() - 1; b >= 0; --b)
    {
        const int p = bars[(size_t) b];
        if (juce::isPositiveAndBelow(p, kMaxPatterns) && !patterns[(size_t) p].isEmpty()) return b;
    }
    return -1;
}

int Song::patternBarAt(int bar) const
{
    if (!juce::isPositiveAndBelow(bar, (int) bars.size())) return 0;
    const int p = bars[(size_t) bar];
    int run = 0;
    for (int b = bar - 1; b >= 0 && bars[(size_t) b] == p; --b) ++run;
    const int len = juce::isPositiveAndBelow(p, kMaxPatterns) ? juce::jlimit(1, kMaxBars, patterns[(size_t) p].bars) : 1;
    return run % len;
}

// ---------------------------------------------------------------------------------------------
// saving
// ---------------------------------------------------------------------------------------------
juce::ValueTree toTree(const Song& s)
{
    juce::ValueTree t("DRUMS");
    t.setProperty("gain", s.gainDb, nullptr);
    juce::StringArray b;
    for (auto x : s.bars) b.add(juce::String(x));
    t.setProperty("bars", b.joinIntoString(","), nullptr);
    for (int p = 0; p < kMaxPatterns; ++p)
    {
        const auto& pat = s.patterns[(size_t) p];
        if (pat.isEmpty() && pat.bars == 1 && juce::exactlyEqual(pat.swing, 0.0f)) continue;
        juce::ValueTree c("PATTERN");
        c.setProperty("index", p, nullptr);
        c.setProperty("bars", pat.bars, nullptr);
        c.setProperty("swing", pat.swing, nullptr);
        c.setProperty("swing8", pat.swing8, nullptr);
        for (int i = 0; i < kNumInstruments; ++i)
        {
            juce::String row;
            for (auto h : pat.hits[(size_t) i]) row << (char) ('0' + juce::jlimit(0, 3, (int) h));
            c.setProperty("i" + juce::String(i), row.trimCharactersAtEnd("0"), nullptr);
        }
        t.appendChild(c, nullptr);
    }
    return t;
}

Song fromTree(const juce::ValueTree& t)
{
    Song s;
    if (!t.isValid()) return s;
    s.gainDb = (float) (double) t.getProperty("gain", -8.0);
    for (auto& x : juce::StringArray::fromTokens(t["bars"].toString(), ",", ""))
        if (x.isNotEmpty() && (int) s.bars.size() < kMaxSongBars) s.bars.push_back(juce::jlimit(-1, kMaxPatterns - 1, x.getIntValue()));
    for (const auto& c : t)
    {
        if (!c.hasType("PATTERN")) continue;
        const int p = (int) c.getProperty("index", -1);
        if (!juce::isPositiveAndBelow(p, kMaxPatterns)) continue;
        auto& pat = s.patterns[(size_t) p];
        pat.bars = juce::jlimit(1, kMaxBars, (int) c.getProperty("bars", 1));
        pat.swing = juce::jlimit(0.0f, 1.0f, (float) (double) c.getProperty("swing", 0.0));
        pat.swing8 = (bool) c.getProperty("swing8", false);
        for (int i = 0; i < kNumInstruments; ++i)
        {
            const auto row = c["i" + juce::String(i)].toString();
            for (int k = 0; k < juce::jmin(row.length(), kMaxBars * kMaxStepsPerBar); ++k)
                pat.hits[(size_t) i][(size_t) k] = (juce::uint8) juce::jlimit(0, 3, (int) (row[k] - '0'));
        }
    }
    return s;
}

// ---------------------------------------------------------------------------------------------
// factory grooves ('x' normal, 'X' accent, 'o' soft, '.' nothing; one character per 16th)
// ---------------------------------------------------------------------------------------------
namespace
{
Pattern groove(std::initializer_list<std::pair<int, const char*>> rows, float swing = 0.0f, bool swing8 = false)
{
    Pattern p;
    p.swing = swing;
    p.swing8 = swing8;
    for (const auto& [inst, str] : rows)
    {
        const juce::String s(str);
        for (int k = 0; k < juce::jmin(s.length(), kMaxBars * kMaxStepsPerBar); ++k)
        {
            const auto c = s[k];
            p.hits[(size_t) inst][(size_t) k] = c == 'X' ? accent : c == 'x' ? normal : c == 'o' ? soft : off;
        }
        p.bars = juce::jmax(p.bars, (s.length() + 15) / 16);
    }
    p.bars = juce::jlimit(1, kMaxBars, p.bars);
    return p;
}
} // namespace

const std::vector<Groove>& factoryGrooves()
{
    static const std::vector<Groove> g {
        { "ROCK", groove({ { kick, "X.....x.x.x....." }, { snare, "....X.......X..." }, { hatClosed, "X.x.X.x.X.x.X.x." } }) },
        { "ROCK - RIDE", groove({ { kick, "X.......x.x....." }, { snare, "....X.......X..." }, { ride, "X.x.X.x.X.x.X.x." } }) },
        { "HALF-TIME", groove({ { kick, "X.........x....." }, { snare, "........X......." }, { hatClosed, "X.x.x.x.X.x.x.x." } }) },
        { "METAL - DOUBLE KICK", groove({ { kick, "xxxxxxxxxxxxxxxx" }, { snare, "....X.......X..." }, { crash, "X...x...x...x..." } }) },
        { "METAL - GALLOP", groove({ { kick, "x.xxx.xxx.xxx.xx" }, { snare, "....X.......X..." }, { ride, "X...x...X...x..." } }) },
        { "BLAST BEAT", groove({ { kick, "x.x.x.x.x.x.x.x." }, { snare, ".x.x.x.x.x.x.x.x" }, { crash, "x.x.x.x.x.x.x.x." } }) },
        { "PUNK", groove({ { kick, "X...x...X...x..." }, { snare, "..X...X...X...X." }, { hatClosed, "x.x.x.x.x.x.x.x." } }) },
        { "FOUR ON THE FLOOR", groove({ { kick, "X...x...X...x..." }, { snare, "....X.......X..." }, { hatClosed, "x...x...x...x..." }, { hatOpen, "..x...x...x...x." } }) },
        { "SHUFFLE", groove({ { kick, "X.......x......." }, { snare, "....X.......X..." }, { hatClosed, "x.x.x.x.x.x.x.x." } }, 1.0f, true) },
        { "FUNK 16THS", groove({ { kick, "X.....x...x...x." }, { snare, "....X..o.o..X..o" }, { hatClosed, "xoxoxoxoxoxoxoxo" } }) },
        { "6/8 BALLAD (metronome at 6/8)", groove({ { kick, "X..........." }, { snare, "......X....." }, { hatClosed, "x.x.x.x.x.x." } }) },
        { "FILL - TOMS", groove({ { snare, "x.x.x.x........." }, { tomHigh, "........x.x....." }, { tomLow, "............x.x." }, { kick, "X..............." } }) },
    };
    return g;
}

// ---------------------------------------------------------------------------------------------
// the sounds
// ---------------------------------------------------------------------------------------------
namespace
{
struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    static Biquad make(int type, double f, double q, double sr) // 0 low pass, 1 high pass, 2 band pass
    {
        const double w = 2.0 * juce::MathConstants<double>::pi * juce::jlimit(10.0, sr * 0.45, f) / sr;
        const double c = std::cos(w), al = std::sin(w) / (2.0 * q);
        double b0 = 0, b1 = 0, b2 = 0;
        if (type == 0) { b0 = (1 - c) / 2; b1 = 1 - c; b2 = (1 - c) / 2; }
        else if (type == 1) { b0 = (1 + c) / 2; b1 = -(1 + c); b2 = (1 + c) / 2; }
        else { b0 = al; b1 = 0; b2 = -al; }
        const double a0 = 1 + al;
        Biquad bq;
        bq.b0 = b0 / a0; bq.b1 = b1 / a0; bq.b2 = b2 / a0; bq.a1 = -2 * c / a0; bq.a2 = (1 - al) / a0;
        return bq;
    }
    double operator()(double x)
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
};

// six detuned square waves (the classic analogue-drum-machine cymbal), scaled by k
struct Metal
{
    std::array<double, 6> ph {};
    double operator()(double k, double sr)
    {
        static constexpr double f[] = { 205.3, 304.4, 369.6, 522.7, 540.0, 800.0 };
        double s = 0.0;
        for (size_t i = 0; i < ph.size(); ++i)
        {
            ph[i] += f[i] * k / sr;
            ph[i] -= std::floor(ph[i]);
            s += ph[i] < 0.5 ? 1.0 : -1.0;
        }
        return s / 6.0;
    }
};

void finish(std::vector<float>& v, float level, double sr)
{
    float pk = 0.0f;
    for (auto x : v) pk = std::max(pk, std::abs(x));
    if (pk > 0.0f)
        for (auto& x : v) x *= level / pk;
    const int fade = std::min((int) v.size(), (int) (0.01 * sr)); // the end: no click
    for (int i = 0; i < fade; ++i) v[v.size() - 1 - (size_t) i] *= (float) i / (float) fade;
    const int in = std::min((int) v.size(), (int) (0.0005 * sr)); // a 0.5 ms start
    for (int i = 0; i < in; ++i) v[(size_t) i] *= (float) i / (float) in;
}
} // namespace

std::shared_ptr<const Kit> Kit::make(double sr)
{
    auto kit = std::make_shared<Kit>();
    kit->rate = sr;
    const double twoPi = juce::MathConstants<double>::twoPi;
    auto buffer = [&](int inst, double seconds) -> std::vector<float>& {
        auto& v = kit->sounds[(size_t) inst];
        v.assign((size_t) (seconds * sr), 0.0f);
        return v;
    };
    // KICK: a sine falling from ~160 to 48 Hz, a short beater click, gently saturated
    {
        auto& v = buffer(kick, 0.55);
        juce::Random rnd(11);
        auto hp = Biquad::make(1, 1500.0, 0.7, sr);
        double ph = 0.0;
        for (size_t i = 0; i < v.size(); ++i)
        {
            const double t = (double) i / sr;
            ph += (48.0 + 115.0 * std::exp(-t / 0.032)) / sr;
            const double body = std::sin(twoPi * ph) * std::exp(-t / 0.26);
            const double click = hp(rnd.nextDouble() * 2.0 - 1.0) * std::exp(-t / 0.004) * 0.5;
            v[i] = (float) (std::tanh(1.6 * (body + click)) / std::tanh(1.6));
        }
        finish(v, 0.95f, sr);
    }
    // SNARE: two drum-head tones + bright noise (the wires)
    {
        auto& v = buffer(snare, 0.45);
        juce::Random rnd(23);
        auto bp = Biquad::make(2, 4200.0, 0.6, sr);
        auto hp = Biquad::make(1, 1200.0, 0.7, sr);
        for (size_t i = 0; i < v.size(); ++i)
        {
            const double t = (double) i / sr;
            const double tone = 0.55 * std::sin(twoPi * 190.0 * t) * std::exp(-t / 0.055) + 0.3 * std::sin(twoPi * 335.0 * t) * std::exp(-t / 0.04);
            const double noise = hp(bp(rnd.nextDouble() * 2.0 - 1.0)) * std::exp(-t / 0.12) * 2.2;
            v[i] = (float) (tone + noise);
        }
        finish(v, 0.85f, sr);
    }
    // HI-HATS: metal through high filters, short (closed) / long (open)
    for (int inst : { (int) hatClosed, (int) hatOpen })
    {
        const bool open = inst == hatOpen;
        auto& v = buffer(inst, open ? 0.9 : 0.16);
        juce::Random rnd(open ? 37 : 31);
        Metal m;
        auto bp = Biquad::make(2, 10000.0, 0.8, sr);
        auto hp = Biquad::make(1, 7000.0, 0.7, sr);
        auto hp2 = Biquad::make(1, 8000.0, 0.7, sr);
        for (size_t i = 0; i < v.size(); ++i)
        {
            const double t = (double) i / sr;
            const double env = std::exp(-t / (open ? 0.28 : 0.03));
            v[i] = (float) ((hp(bp(m(1.9, sr))) + 0.35 * hp2(rnd.nextDouble() * 2.0 - 1.0)) * env);
        }
        finish(v, 0.42f, sr);
    }
    // TOMS: a sine with a little pitch drop and a soft stick thump
    for (int inst : { (int) tomHigh, (int) tomLow })
    {
        const bool high = inst == tomHigh;
        auto& v = buffer(inst, high ? 0.5 : 0.65);
        juce::Random rnd(high ? 41 : 43);
        auto bp = Biquad::make(2, 1100.0, 0.8, sr);
        double ph = 0.0;
        const double f0 = high ? 196.0 : 118.0, drop = high ? 55.0 : 38.0, dec = high ? 0.2 : 0.27;
        for (size_t i = 0; i < v.size(); ++i)
        {
            const double t = (double) i / sr;
            ph += (f0 + drop * std::exp(-t / 0.05)) / sr;
            const double body = std::sin(twoPi * ph) * std::exp(-t / dec) + 0.25 * std::sin(twoPi * ph * 1.5) * std::exp(-t / (dec * 0.4));
            v[i] = (float) (body + bp(rnd.nextDouble() * 2.0 - 1.0) * std::exp(-t / 0.012) * 0.5);
        }
        finish(v, 0.8f, sr);
    }
    // CRASH: metal + noise, bright, a long wash
    {
        auto& v = buffer(crash, 2.2);
        juce::Random rnd(53);
        Metal m;
        auto hp = Biquad::make(1, 3500.0, 0.6, sr);
        auto hpN = Biquad::make(1, 5000.0, 0.6, sr);
        auto lp = Biquad::make(0, 13000.0, 0.7, sr);
        for (size_t i = 0; i < v.size(); ++i)
        {
            const double t = (double) i / sr;
            const double env = std::exp(-t / 0.65) * (0.7 + 0.3 * std::exp(-t / 0.05));
            v[i] = (float) (lp(hp(m(2.45, sr)) * 0.8 + hpN(rnd.nextDouble() * 2.0 - 1.0) * 0.7) * env);
        }
        finish(v, 0.5f, sr);
    }
    // RIDE: a quieter metal wash with a bell
    {
        auto& v = buffer(ride, 1.8);
        juce::Random rnd(59);
        Metal m;
        auto hp = Biquad::make(1, 4500.0, 0.6, sr);
        auto hpN = Biquad::make(1, 7000.0, 0.6, sr);
        for (size_t i = 0; i < v.size(); ++i)
        {
            const double t = (double) i / sr;
            const double wash = (hp(m(2.05, sr)) * 0.7 + hpN(rnd.nextDouble() * 2.0 - 1.0) * 0.25) * std::exp(-t / 0.5);
            const double bell = (std::sin(twoPi * 960.0 * t) + 0.6 * std::sin(twoPi * 1430.0 * t) + 0.4 * std::sin(twoPi * 2480.0 * t))
                                * std::exp(-t / 0.3) * 0.12;
            v[i] = (float) (wash + bell);
        }
        finish(v, 0.4f, sr);
    }
    return kit;
}

std::pair<float, float> Kit::panGains(int inst)
{
    // -1 left .. +1 right (the drummer's view), constant power, centre = 1 / 1
    static constexpr float pan[] = { 0.0f, 0.0f, 0.25f, 0.25f, -0.2f, 0.25f, -0.35f, 0.35f };
    const float p = juce::isPositiveAndBelow(inst, (int) kNumInstruments) ? pan[inst] : 0.0f;
    const float a = (p + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
    return { std::cos(a) * juce::MathConstants<float>::sqrt2, std::sin(a) * juce::MathConstants<float>::sqrt2 };
}

// ---------------------------------------------------------------------------------------------
// playing
// ---------------------------------------------------------------------------------------------
void Sequencer::reset() noexcept
{
    for (auto& v : voices) v.instrument = -1;
    expected = -1;
}

void Sequencer::hit(const Kit& kit, int inst, int velocity, int offset) noexcept
{
    juce::ignoreUnused(kit);
    if (!juce::isPositiveAndBelow(inst, (int) kNumInstruments) || velocity == off) return;
    const float quick = 1.0f / (float) std::max(1.0, 0.003 * kit.getSampleRate());
    for (auto& v : voices)
        if (v.instrument >= 0 && (v.instrument == inst || (inst == hatClosed && v.instrument == hatOpen) || (inst == hatOpen && v.instrument == hatClosed)))
            if (v.fadeStep <= 0.0f) { v.fadeStep = quick; v.fadeFrom = std::max(0, offset); } // the same drum again / a hi-hat closing: the old hit stops (3 ms)
    Voice* slot = nullptr;
    for (auto& v : voices)
        if (v.instrument < 0) { slot = &v; break; }
    if (slot == nullptr) // all busy: the hit that has played longest gives way
    {
        slot = &voices[0];
        for (auto& v : voices)
            if (v.pos > slot->pos) slot = &v;
    }
    slot->instrument = inst;
    slot->pos = 0;
    slot->gain = velocityGain(velocity);
    slot->startIn = std::max(0, offset);
    slot->fade = 1.0f;
    slot->fadeStep = 0.0f;
}

void Sequencer::play(const Kit& kit, double gain, double* L, double* R, int n) noexcept
{
    for (auto& v : voices)
    {
        if (v.instrument < 0) continue;
        const auto& s = kit.sound(v.instrument);
        const auto [pl, pr] = Kit::panGains(v.instrument);
        const double gl = gain * v.gain * pl, gr = gain * v.gain * pr;
        for (int i = v.startIn; i < n; ++i)
        {
            if (v.pos >= (juce::int64) s.size() || v.fade <= 0.0f) { v.instrument = -1; break; }
            const double x = (double) s[(size_t) v.pos] * v.fade;
            L[i] += gl * x;
            R[i] += gr * x;
            ++v.pos;
            if (v.fadeStep > 0.0f && i >= v.fadeFrom) v.fade -= v.fadeStep;
        }
        v.startIn = 0;
        v.fadeFrom = 0;
    }
}

void Sequencer::tailsOnly(const Kit& kit, double gain, double* L, double* R, int n) noexcept
{
    expected = -1;
    play(kit, gain, L, R, n);
}

void Sequencer::render(const Song& song, const Kit& kit, const Grid& grid, double* L, double* R, int n, juce::int64 s0) noexcept
{
    if (s0 != expected) reset();
    expected = s0 + n;
    const double step = grid.samplesPerStep();
    const int spb = grid.stepsPerBar();
    const auto first = (juce::int64) std::floor((double) s0 / step) - 1; // a swung step of the step before can fall in here
    const auto last = (juce::int64) std::floor((double) (s0 + n) / step);
    for (auto k = std::max<juce::int64>(0, first); k <= last; ++k)
    {
        const int bar = (int) (k / spb), inBar = (int) (k % spb);
        if (bar >= (int) song.bars.size()) break;
        const int p = song.bars[(size_t) bar];
        if (!juce::isPositiveAndBelow(p, kMaxPatterns)) continue;
        const auto& pat = song.patterns[(size_t) p];
        double t = (double) k * step;
        if (pat.swing > 0.0f)
        {
            if (!pat.swing8 && (inBar & 1) == 1) t += pat.swing * step / 3.0;            // 16ths: the off-16th later
            else if (pat.swing8 && inBar % 4 == 2) t += pat.swing * 2.0 * step / 3.0;     // 8ths: the off-8th later
        }
        if (t < (double) s0 || t >= (double) (s0 + n)) continue;
        const int idx = song.patternBarAt(bar) % juce::jlimit(1, kMaxBars, pat.bars) * kMaxStepsPerBar + inBar;
        for (int i = 0; i < kNumInstruments; ++i)
            if (const int v = pat.hits[(size_t) i][(size_t) idx]; v != off) hit(kit, i, v, (int) (t - (double) s0));
    }
    play(kit, juce::Decibels::decibelsToGain((double) song.gainDb, -100.0), L, R, n);
}
} // namespace ampsurd::drums
