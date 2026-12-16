#include "Drums.h"

#include "BinaryData.h"
#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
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

float Song::levelGain(int i) const
{
    return juce::isPositiveAndBelow(i, (int) kNumInstruments) ? juce::Decibels::decibelsToGain(levelDb[(size_t) i], -100.0f) : 1.0f;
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
    bool anyLevel = false;
    juce::StringArray lv;
    for (auto x : s.levelDb) { lv.add(juce::String(x, 1)); anyLevel = anyLevel || !juce::exactlyEqual(x, 0.0f); }
    if (anyLevel) t.setProperty("levels", lv.joinIntoString(","), nullptr); // each drum's level (older files: all 0 dB)
    juce::StringArray b;
    for (auto x : s.bars) b.add(juce::String(x));
    t.setProperty("bars", b.joinIntoString(","), nullptr);
    if (!s.tempo.empty())
    {
        juce::StringArray tc; // bar:bpm:beats:unit[:c]
        for (const auto& c : s.tempo)
            tc.add(juce::String(c.bar) + ":" + juce::String(c.bpm, 3) + ":" + juce::String(c.beats) + ":" + juce::String(c.unit) + (c.compound ? ":c" : ""));
        t.setProperty("tempo", tc.joinIntoString(";"), nullptr);
    }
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

juce::String meterText(int beats, bool compound, int unit)
{
    if (beats <= 1) return "EVEN";
    return juce::String(beats) + "/" + juce::String(compound ? 8 : unit);
}

std::vector<TempoChange> normalisedTempo(std::vector<TempoChange> v)
{
    for (auto& c : v)
    {
        c.bar = juce::jlimit(0, kMaxSongBars, c.bar);
        c.bpm = juce::jlimit(20.0, 400.0, c.bpm);
        c.beats = juce::jlimit(1, 16, c.beats);
        if (c.beats != 6) c.compound = false;
        if (c.compound) c.unit = 8;
        if (c.unit != 1 && c.unit != 2 && c.unit != 8 && c.unit != 16 && c.unit != 32) c.unit = 4;
    }
    std::stable_sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.bar < b.bar; });
    std::vector<TempoChange> out; // one per bar: the last one given for a bar wins
    for (const auto& c : v)
    {
        if (!out.empty() && out.back().bar == c.bar) out.back() = c;
        else out.push_back(c);
    }
    if ((int) out.size() > kMaxTempoChanges) out.resize((size_t) kMaxTempoChanges);
    return out;
}

void TempoMap::build(const Grid& base, const std::vector<TempoChange>& changes) noexcept
{
    count = 1;
    segs[0] = Segment {};
    segs[0].grid = base;
    auto apply = [&base](Grid& g, const TempoChange& c) {
        g = base;
        g.bpm = juce::jlimit(20.0, 400.0, c.bpm);
        g.beats = juce::jlimit(1, 16, c.beats);
        g.compound = c.compound && c.beats == 6;
    };
    for (const auto& c : changes)
    {
        if (c.bar <= 0) { apply(segs[0].grid, c); continue; } // replaces the metronome row
        if (count > kMaxTempoChanges) break;
        const auto& prev = segs[(size_t) (count - 1)];
        if (c.bar <= prev.bar) continue; // (normalised lists are sorted; be safe)
        Segment s;
        s.bar = c.bar;
        s.start = prev.start + (double) (c.bar - prev.bar) * prev.samplesPerBar();
        s.firstClick = prev.firstClick + (juce::int64) (c.bar - prev.bar) * prev.clicksPerBar();
        apply(s.grid, c);
        segs[(size_t) count++] = s;
    }
}

namespace
{
TempoChange stateAt(const Grid& base, const std::vector<TempoChange>& v, int bar)
{
    TempoChange c { 0, base.bpm, base.beats, base.compound && base.beats == 6, base.eighths() ? 8 : 4 };
    for (const auto& x : v)
        if (x.bar <= bar) c = x;
    c.bar = bar;
    return c;
}
bool sameState(const TempoChange& a, const TempoChange& b)
{
    return juce::exactlyEqual(a.bpm, b.bpm) && a.beats == b.beats && a.compound == b.compound && a.unit == b.unit;
}
} // namespace

int barBeatsRange(const Grid& g, int& minBeats)
{
    minBeats = 2; // 1 click a bar is EVEN (4 alike) in a tempo change
    int best = minBeats;
    for (int n = 2; n <= 16; ++n)
    {
        Grid t = g;
        t.beats = n;
        t.compound = g.compound && n == 6;
        if (t.clicksPerBar() * t.stepsPerClick() <= kMaxStepsPerBar) best = n;
    }
    return best;
}

std::vector<TempoChange> withBarBeats(const Grid& base, std::vector<TempoChange> v, int bar, int beats)
{
    v = normalisedTempo(std::move(v));
    bar = juce::jlimit(0, kMaxSongBars, bar);
    const auto here = stateAt(base, v, bar), next = stateAt(base, v, bar + 1);
    auto c = here;
    c.beats = juce::jlimit(1, 16, beats);
    c.compound = here.compound && c.beats == 6;
    if (here.compound && !c.compound) c.unit = 8;
    v.push_back(c);
    if (std::none_of(v.begin(), v.end(), [bar](const TempoChange& x) { return x.bar == bar + 1; }))
        v.push_back(next);
    v = normalisedTempo(std::move(v));
    // drop changes that repeat what was already playing (also a bar-0 change equal to the metronome row)
    std::vector<TempoChange> out;
    TempoChange prev { 0, base.bpm, base.beats, base.compound && base.beats == 6, base.eighths() ? 8 : 4 };
    for (const auto& x : v)
    {
        if (sameState(x, prev)) continue;
        out.push_back(x);
        prev = x;
    }
    return out;
}

TempoMap TempoMap::single(const Grid& g, double anchor) noexcept
{
    TempoMap m;
    m.segs[0].grid = g;
    m.segs[0].start = anchor;
    return m;
}

int TempoMap::segmentAtSample(double s) const noexcept
{
    int lo = 0, hi = count - 1; // the last segment whose start <= s
    while (lo < hi)
    {
        const int mid = (lo + hi + 1) / 2;
        if (segs[(size_t) mid].start <= s + 1e-6) lo = mid; else hi = mid - 1;
    }
    return lo;
}

int TempoMap::segmentAtBar(int bar) const noexcept
{
    int lo = 0, hi = count - 1;
    while (lo < hi)
    {
        const int mid = (lo + hi + 1) / 2;
        if (segs[(size_t) mid].bar <= bar) lo = mid; else hi = mid - 1;
    }
    return lo;
}

double TempoMap::barStart(int bar) const noexcept
{
    const auto& s = segs[(size_t) segmentAtBar(bar)];
    return s.start + (double) (bar - s.bar) * s.samplesPerBar();
}

double TempoMap::barAt(double sample) const noexcept
{
    const auto& s = segs[(size_t) segmentAtSample(sample)];
    return (double) s.bar + (sample - s.start) / s.samplesPerBar();
}

std::vector<TempoChange> tempoFromMidi(const juce::MidiFile& f, juce::String& report)
{
    const int tpq = f.getTimeFormat();
    if (tpq <= 0) { report = "This MIDI file counts in SMPTE time code (no beats) - AMPSURD needs a file with beats."; return {}; }
    struct Ev { double tick; bool tempo; double qbpm; int num, den; };
    std::vector<Ev> evs;
    juce::MidiMessageSequence tempos, sigs;
    f.findAllTempoEvents(tempos);
    f.findAllTimeSigEvents(sigs);
    for (const auto* e : tempos)
        if (const double spq = e->message.getTempoSecondsPerQuarterNote(); spq > 0.0) evs.push_back({ e->message.getTimeStamp(), true, 60.0 / spq, 0, 0 });
    for (const auto* e : sigs)
    {
        int n = 4, d = 4;
        e->message.getTimeSignatureInfo(n, d);
        if (n > 0 && d > 0) evs.push_back({ e->message.getTimeStamp(), false, 0.0, n, d });
    }
    std::stable_sort(evs.begin(), evs.end(), [](const Ev& a, const Ev& b) { return a.tick < b.tick; });

    double qbpm = 120.0;
    int num = 4, den = 4, moved = 0, cut = 0;
    std::vector<TempoChange> out;
    size_t next = 0;
    double barTick = 0.0;
    for (int bar = 0; bar <= kMaxSongBars; ++bar)
    {
        // a time signature at (or close to) this bar's start, tempo events in the first half of the bar: this bar
        for (bool again = true; again && next < evs.size();)
        {
            const double len = num * tpq * 4.0 / den;
            const auto& e = evs[next];
            again = e.tick < barTick + len * 0.5 - 1e-9;
            if (!again) break;
            if (std::abs(e.tick - barTick) > 1e-6) ++moved;
            if (e.tempo) qbpm = e.qbpm; else { num = e.num; den = e.den; }
            ++next;
        }
        TempoChange c;
        c.bar = bar;
        c.bpm = qbpm * den / 4.0;       // the click = the denominator's note
        c.beats = juce::jlimit(1, 16, num);
        c.compound = num == 6 && den == 8;
        c.unit = den;
        if (num > 16 || c.bpm < 20.0 || c.bpm > 400.0) ++cut;
        c.bpm = juce::jlimit(20.0, 400.0, c.bpm);
        if (out.empty() || !(juce::exactlyEqual(out.back().bpm, c.bpm) && out.back().beats == c.beats && out.back().compound == c.compound
                             && out.back().unit == c.unit))
            out.push_back(c);
        if (next >= evs.size()) break;
        barTick += num * tpq * 4.0 / den;
    }
    out = normalisedTempo(std::move(out));
    const auto& first = out.front();
    report = "MIDI: " + juce::String(first.bpm, juce::exactlyEqual(first.bpm, std::round(first.bpm)) ? 0 : 1) + " BPM "
             + meterText(first.beats, first.compound, first.unit) + " at bar 1";
    if (out.size() > 1) report << ", " << (int) out.size() - 1 << (out.size() == 2 ? " change" : " changes") << " later";
    else report << ", no changes";
    if (evs.empty()) report = "The MIDI file has no tempo or time signature - nothing to take over.";
    if (moved > 0) report << ". " << moved << (moved == 1 ? " change inside a bar was" : " changes inside bars were") << " moved to the nearest bar start";
    if (cut > 0) report << ". Some values were out of range (max 16 beats, 20-400 clicks a minute) and were limited";
    return evs.empty() ? std::vector<TempoChange> {} : out;
}

Song fromTree(const juce::ValueTree& t)
{
    Song s;
    if (!t.isValid()) return s;
    s.gainDb = (float) (double) t.getProperty("gain", -8.0);
    {
        const auto lv = juce::StringArray::fromTokens(t["levels"].toString(), ",", "");
        for (int i = 0; i < kNumInstruments && i < lv.size(); ++i)
            s.levelDb[(size_t) i] = juce::jlimit(kLevelMinDb, kLevelMaxDb, lv[i].getFloatValue());
    }
    for (auto& x : juce::StringArray::fromTokens(t["bars"].toString(), ",", ""))
        if (x.isNotEmpty() && (int) s.bars.size() < kMaxSongBars) s.bars.push_back(juce::jlimit(-1, kMaxPatterns - 1, x.getIntValue()));
    for (auto& x : juce::StringArray::fromTokens(t["tempo"].toString(), ";", ""))
    {
        const auto f = juce::StringArray::fromTokens(x, ":", "");
        if (f.size() < 3) continue;
        s.tempo.push_back({ f[0].getIntValue(), f[1].getDoubleValue(), f[2].getIntValue(), f.contains("c"), f.size() > 3 ? f[3].getIntValue() : 4 });
    }
    s.tempo = normalisedTempo(std::move(s.tempo));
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

std::shared_ptr<Kit> Kit::makeSynth(double sr)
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
    kit->soundsR = kit->sounds; // mono: the same in both channels
    return kit;
}

// ---------------------------------------------------------------------------------------------
// the samples (owner 2026-12-16): "Big Rusty" drum one-shots, CC0 public domain (plugin/assets/drums/README.md)
// ---------------------------------------------------------------------------------------------
namespace
{
struct Decoded { double rate = 0.0; std::vector<float> l, r; };

// the samples decoded once (48 kHz stereo); empty when one cannot be read
const std::array<Decoded, kNumInstruments>& decodedSamples()
{
    static const std::array<Decoded, kNumInstruments> all = [] {
        std::array<Decoded, kNumInstruments> d {};
        static const char* names[] = { "drum_kick.flac", "drum_snare_edge.flac", "drum_closed_hat.flac", "drum_open_hat.flac",
                                       "drum_tom_15.flac", "drum_floor_tom_22.flac", "drum_crash.flac", "drum_ride_bell.flac" };
        juce::FlacAudioFormat flac;
        for (int i = 0; i < kNumInstruments; ++i)
        {
            const char* data = nullptr;
            int size = 0;
            for (int k = 0; k < BinaryData::namedResourceListSize && data == nullptr; ++k)
                if (juce::String(BinaryData::originalFilenames[k]) == names[i]) data = BinaryData::getNamedResource(BinaryData::namedResourceList[k], size);
            if (data == nullptr || size <= 0) return std::array<Decoded, kNumInstruments> {};
            std::unique_ptr<juce::AudioFormatReader> rd(flac.createReaderFor(new juce::MemoryInputStream(data, (size_t) size, false), true));
            if (rd == nullptr || rd->lengthInSamples <= 0 || rd->lengthInSamples > 48000 * 30) return std::array<Decoded, kNumInstruments> {};
            const int n = (int) rd->lengthInSamples;
            juce::AudioBuffer<float> b(2, n);
            if (!rd->read(&b, 0, n, 0, true, rd->numChannels > 1)) return std::array<Decoded, kNumInstruments> {};
            if (rd->numChannels < 2) b.copyFrom(1, 0, b, 0, 0, n);
            d[(size_t) i].rate = rd->sampleRate;
            d[(size_t) i].l.assign(b.getReadPointer(0), b.getReadPointer(0) + n);
            d[(size_t) i].r.assign(b.getReadPointer(1), b.getReadPointer(1) + n);
        }
        return d;
    }();
    return all;
}

// windowed-sinc resampling (offline, once per rate): low-passed below the lower of the two Nyquist frequencies
std::vector<float> resample(const std::vector<float>& x, double from, double to)
{
    if (juce::exactlyEqual(from, to) || x.empty() || from <= 0.0 || to <= 0.0) return x;
    const double ratio = to / from;
    const double fc = 0.5 * 0.95 * std::min(1.0, ratio); // cut-off in cycles per input sample (95 % of the lower Nyquist)
    const int taps = (int) std::ceil(32.0 * std::max(1.0, 1.0 / ratio)); // each side
    const int width = 2 * taps;
    // the kernel for 1024 fractional positions (+1), each row normalised (DC gain 1); between rows: linear
    constexpr int phases = 1024;
    const double pi = juce::MathConstants<double>::pi;
    std::vector<float> table((size_t) (phases + 1) * (size_t) width);
    for (int ph = 0; ph <= phases; ++ph)
    {
        const double frac = (double) ph / phases;
        float* row = table.data() + (size_t) ph * (size_t) width;
        double sum = 0.0;
        for (int m = 0; m < width; ++m)
        {
            const double d = frac + (double) (taps - 1 - m); // t - k, k = c - taps + 1 + m
            const double a = d / (double) taps;
            double h = 0.0;
            if (std::abs(a) < 1.0)
            {
                const double w = 0.42 + 0.5 * std::cos(pi * a) + 0.08 * std::cos(2.0 * pi * a); // Blackman window
                const double u = 2.0 * fc * d;
                h = (std::abs(u) < 1e-12 ? 1.0 : std::sin(pi * u) / (pi * u)) * w;
            }
            row[m] = (float) h;
            sum += h;
        }
        for (int m = 0; m < width; ++m) row[m] = (float) (row[m] / sum);
    }
    const size_t outLen = (size_t) std::floor((double) x.size() * ratio);
    std::vector<float> y(outLen, 0.0f);
    const int len = (int) x.size();
    for (size_t j = 0; j < outLen; ++j)
    {
        const double t = (double) j / ratio; // position in the input
        const int c = (int) std::floor(t);
        const double p = (t - (double) c) * phases;
        const int p0 = std::min(phases - 1, (int) p);
        const float f = (float) (p - (double) p0);
        const float* r0 = table.data() + (size_t) p0 * (size_t) width;
        const float* r1 = r0 + width;
        const int k0 = c - taps + 1;
        const int mFrom = std::max(0, -k0), mTo = std::min(width, len - k0);
        float acc = 0.0f;
        for (int m = mFrom; m < mTo; ++m) acc += (r0[m] + f * (r1[m] - r0[m])) * x[(size_t) (k0 + m)];
        y[j] = acc;
    }
    return y;
}
} // namespace

std::shared_ptr<Kit> Kit::makeSampled(double sr)
{
    const auto& d = decodedSamples();
    for (const auto& s : d)
        if (s.l.empty()) return nullptr;
    auto kit = std::make_shared<Kit>();
    kit->rate = sr;
    kit->sampled = true;
    // one gain for the whole kit (the pack's own balance between the drums is kept): the kick's peak at 0.95 (as the
    // synthesised kick), so the drum track stays as loud as before
    float kickPk = 0.0f;
    for (size_t i = 0; i < d[kick].l.size(); ++i) kickPk = std::max(kickPk, std::max(std::abs(d[kick].l[i]), std::abs(d[kick].r[i])));
    const float g = kickPk > 0.0f ? 0.95f / kickPk : 1.0f;
    for (int i = 0; i < kNumInstruments; ++i)
    {
        auto& l = kit->sounds[(size_t) i];
        auto& r = kit->soundsR[(size_t) i];
        l = resample(d[(size_t) i].l, d[(size_t) i].rate, sr);
        r = resample(d[(size_t) i].r, d[(size_t) i].rate, sr);
        const size_t n = std::min(l.size(), r.size());
        l.resize(n);
        r.resize(n);
        float pk = 0.0f;
        for (size_t k = 0; k < n; ++k) { l[k] *= g; r[k] *= g; pk = std::max(pk, std::max(std::abs(l[k]), std::abs(r[k]))); }
        if (pk > 0.98f) // never above full scale (a cymbal louder than the kick)
            for (size_t k = 0; k < n; ++k) { l[k] *= 0.98f / pk; r[k] *= 0.98f / pk; }
        const int fade = std::min((int) n, (int) (0.01 * sr)); // the end: no click
        for (int k = 0; k < fade; ++k)
        {
            const float f = (float) k / (float) fade;
            l[n - 1 - (size_t) k] *= f;
            r[n - 1 - (size_t) k] *= f;
        }
    }
    return kit;
}

std::shared_ptr<const Kit> Kit::make(double sr, bool synthesised)
{
    if (!synthesised)
        if (auto k = makeSampled(sr)) return k;
    return makeSynth(sr);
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

void Sequencer::hit(const Kit& kit, int inst, int velocity, int offset, float level) noexcept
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
    slot->gain = velocityGain(velocity) * level;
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
        const auto& sR = kit.soundR(v.instrument);
        const auto [pl, pr] = Kit::panGains(v.instrument);
        const double gl = gain * v.gain * pl, gr = gain * v.gain * pr;
        for (int i = v.startIn; i < n; ++i)
        {
            if (v.pos >= (juce::int64) s.size() || v.fade <= 0.0f) { v.instrument = -1; break; }
            L[i] += gl * (double) s[(size_t) v.pos] * v.fade;
            R[i] += gr * (double) sR[(size_t) v.pos] * v.fade;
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

void Sequencer::render(const Song& song, const Kit& kit, const TempoMap& map, double* L, double* R, int n, juce::int64 s0) noexcept
{
    if (s0 != expected) reset();
    expected = s0 + n;
    const double end = (double) (s0 + n);
    // from the bar before the one at s0 (a swung last step of it can fall in here)
    for (int bar = std::max(0, (int) std::floor(map.barAt((double) s0)) - 1); bar < (int) song.bars.size(); ++bar)
    {
        const double barStart = map.barStart(bar);
        if (barStart >= end) break;
        const int p = song.bars[(size_t) bar];
        if (!juce::isPositiveAndBelow(p, kMaxPatterns)) continue;
        const auto& grid = map.gridAtBar(bar);
        const double step = grid.samplesPerStep();
        const int spb = grid.stepsPerBar();
        if (barStart + (double) (spb + 1) * step < (double) s0) continue;
        const auto& pat = song.patterns[(size_t) p];
        const int patBar = song.patternBarAt(bar) % juce::jlimit(1, kMaxBars, pat.bars);
        for (int inBar = 0; inBar < spb; ++inBar)
        {
            double t = barStart + (double) inBar * step;
            if (pat.swing > 0.0f)
            {
                if (!pat.swing8 && (inBar & 1) == 1) t += pat.swing * step / 3.0;            // 16ths: the off-16th later
                else if (pat.swing8 && inBar % 4 == 2) t += pat.swing * 2.0 * step / 3.0;     // 8ths: the off-8th later
            }
            // a step belongs to the block its (rounded down) sample is in, so every hit plays exactly once
            const double ts = std::floor(t + 1e-6);
            if (ts < (double) s0 || ts >= end) continue;
            const int idx = patBar * kMaxStepsPerBar + inBar;
            for (int i = 0; i < kNumInstruments; ++i)
                if (const int v = pat.hits[(size_t) i][(size_t) idx]; v != off) hit(kit, i, v, (int) (ts - (double) s0), song.levelGain(i));
        }
    }
    play(kit, juce::Decibels::decibelsToGain((double) song.gainDb, -100.0), L, R, n);
}
} // namespace ampsurd::drums
