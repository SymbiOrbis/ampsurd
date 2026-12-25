// match_test: MATCH TONE (core/ToneMatch) - a reference made from a known chain must be found again.
//   match_test <dir with .nam files> [the capture used for the reference = the first argument's A2.nam]
// A synthetic guitar DI (plucked strings: single notes, chords, palm mutes, soft / hard) is played through A2.nam at
// +4 dB with an AMPSURD IR and an EQ; MATCH TONE gets that as the reference with all the captures in the folder.
// Checks: the onsets line up the DI against the reference delayed by 0.37 s; A2.nam wins, at +4 dB, with the same
// speaker x mic within 15 mm, and the fitted IR EQ brings it within 1.5 dB; other playing (another DI): A2 still in
// the top two; refit with a darker / quieter "other guitar" keeps the chain and changes the EQ; cancel works.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <random>
#include <string>
#include <vector>

#include "ampsurd/CabIrModel.h"
#include "ampsurd/CaptureModel.h"
#include "ampsurd/Convolver.h"
#include "ampsurd/ParametricEq.h"
#include "ampsurd/ToneMatch.h"

namespace fs = std::filesystem;
namespace m = ampsurd::match;

static int failures = 0;
static void check(bool ok, const std::string& what)
{
    std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", what.c_str());
    if (!ok) ++failures;
}

// a plucked-string guitar DI (Karplus-Strong), `seconds` long
static std::vector<double> guitarDi(double sr, double seconds, unsigned seed, double brightness = 0.5)
{
    std::mt19937 rng(seed);
    std::uniform_real_distribution<double> u(0.0, 1.0);
    std::vector<double> y((size_t) (sr * seconds), 0.0);
    const double strings[6] { 82.41, 110.0, 146.83, 196.0, 246.94, 329.63 };
    double t = 0.2;
    while (t < seconds - 1.0)
    {
        const bool chord = u(rng) < 0.3, mute = u(rng) < 0.3;
        const double vel = 0.15 + 0.85 * u(rng), dur = mute ? 0.18 : 0.3 + 0.9 * u(rng);
        const int count = chord ? 3 : 1;
        const int s0 = (int) (u(rng) * 4.0);
        const int fret = (int) (u(rng) * 8.0);
        for (int c = 0; c < count; ++c)
        {
            const double f = strings[std::min(5, s0 + c)] * std::pow(2.0, (fret + (c == 1 ? 2 : c == 2 ? 2 : 0)) / 12.0);
            const int period = std::max(2, (int) std::lround(sr / f));
            std::vector<double> line((size_t) period);
            for (auto& v : line) v = (u(rng) * 2.0 - 1.0) * vel * 0.3;
            const double damp = mute ? 0.93 : 0.996 - 0.004 * (1.0 - brightness);
            const size_t start = (size_t) ((t + c * 0.012) * sr), len = (size_t) (dur * sr);
            double prev = 0.0;
            for (size_t i = 0; i < len && start + i < y.size(); ++i)
            {
                const size_t k = i % (size_t) period;
                const double cur = line[k];
                const double a = 0.5 + 0.45 * brightness;
                line[k] = damp * (a * cur + (1.0 - a) * prev);
                prev = cur;
                y[start + i] += cur * std::min(1.0, (double) (len - i) / (0.01 * sr));
            }
        }
        t += dur + 0.05 * u(rng);
    }
    return y;
}

static std::vector<double> through(const fs::path& nam, const std::vector<double>& x, double sr, double driveDb)
{
    auto r = ampsurd::CaptureModel::load(nam, sr, 512);
    if (!r.model) return {};
    std::vector<double> in(512), out(512), y;
    const double g = std::pow(10.0, driveDb / 20.0);
    const int lat = r.model->getLatencySamples();
    for (size_t i = 0; i < x.size() + (size_t) lat; i += 512)
    {
        const int n = (int) std::min<size_t>(512, x.size() + (size_t) lat - i);
        for (int k = 0; k < n; ++k) in[(size_t) k] = i + (size_t) k < x.size() ? x[i + (size_t) k] * g : 0.0;
        r.model->process(in.data(), out.data(), n, true);
        y.insert(y.end(), out.begin(), out.begin() + n);
    }
    y.erase(y.begin(), y.begin() + lat);
    return y;
}

static std::vector<double> convolve(const std::vector<double>& x, const std::vector<double>& h)
{
    std::vector<double> y(x.size(), 0.0);
    for (size_t i = 0; i < x.size(); ++i)
        if (x[i] != 0.0)
            for (size_t k = 0; k < h.size() && i + k < y.size(); ++k) y[i + k] += x[i] * h[k];
    return y;
}

int main(int argc, char** argv)
{
    if (argc < 2) { std::printf("usage: match_test <dir with .nam files>\n"); return 2; }
    const fs::path dir = argv[1];
    const fs::path target = dir / "A2.nam";
    const double sr = 48000.0;
    std::vector<m::Candidate> cands;
    for (const auto& e : fs::directory_iterator(dir))
        if (e.path().extension() == ".nam") cands.push_back({ e.path().string(), e.path().stem().string(), "", -1.0 });
    std::sort(cands.begin(), cands.end(), [](const m::Candidate& a, const m::Candidate& b) { return a.name < b.name; });
    check(cands.size() >= 3 && fs::exists(target), "captures to try: " + std::to_string(cands.size()));

    // the reference: A2 at +4 dB through HEAVY 77 + RIBBON (row 4) at 55 mm; the second one also through an EQ
    // (+4 dB at 800 Hz, -5 dB at 5 kHz); both delayed by 0.37 s (a reference that starts earlier on the timeline)
    const auto di = guitarDi(sr, 24.0, 7);
    const auto amp = through(target, di, sr, 4.0);
    ampsurd::CabPoint cab;
    cab.row = 4;
    cab.mm = 55.0;
    auto ir = ampsurd::CabIrModel::make(cab, sr);
    double e = 0.0;
    for (double v : ir) e += v * v;
    for (auto& v : ir) v /= std::sqrt(e);
    const int delay = (int) (0.37 * sr);
    auto refIr = convolve(amp, ir);
    refIr.insert(refIr.begin(), (size_t) delay, 0.0);
    auto bands = ampsurd::ParametricEq::defaultBands();
    bands[4].freqHz = 800.0f; bands[4].gainDb = 4.0f; bands[4].q = 1.0f;
    bands[7].freqHz = 5000.0f; bands[7].gainDb = -5.0f; bands[7].q = 1.0f;
    auto ref = refIr;
    {
        ampsurd::ParametricEq eq;
        eq.prepare(sr);
        eq.setBands(bands);
        for (int i = 0; i < 20; ++i) { std::vector<double> warm(4800, 0.0); eq.process(warm.data(), (int) warm.size()); } // settled
        eq.process(ref.data(), (int) ref.size());
    }

    const auto al = m::align(di, ref, sr);
    check(al.ok && std::abs(al.lag - delay) <= 48, "ALIGN: lag " + std::to_string(al.lag) + " (want " + std::to_string(delay) + "), confidence "
                                                       + std::to_string(al.confidence));
    m::Options o;
    o.sampleRate = sr;
    auto show = [](const m::Report& rep, double secs) {
        std::printf("  %d tried in %.1f s, %zu failed\n", rep.tried, secs, rep.failed.size());
        for (const auto& f : rep.failed) std::printf("    failed: %s\n", f.c_str());
        for (const auto& r : rep.results)
            std::printf("    %-26s drive %+5.1f  %-34s score %5.2f (close %3d %%) spectrum %.2f eq-left %.2f eq %.2f dyn %.3f\n", r.candidate.name.c_str(),
                        r.driveDb, r.withIr ? ampsurd::CabIrModel::describe(r.ir).c_str() : "no IR", r.score, m::closeness(r.score), r.spectrumDb,
                        r.eq.residualDb, r.eq.amountDb, r.dynamicsDiff);
    };
    auto timed = [&](const std::vector<double>& d, const std::vector<double>& rf, const m::Options& op) {
        const auto t0 = std::chrono::steady_clock::now();
        auto rep = m::run(d, rf, cands, op);
        show(rep, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
        return rep;
    };
    // 1. amp + cabinet: the capture, its drive and the speaker x mic
    {
        const auto rep = timed(di, refIr, o);
        const bool found = rep.error.empty() && !rep.results.empty() && rep.results[0].candidate.name == "A2";
        check(found, "AMP + IR: A2 found (" + (rep.results.empty() ? rep.error : rep.results[0].candidate.name) + ")");
        if (found)
        {
            const auto& r = rep.results[0];
            check(std::abs(r.driveDb - 4.0) < 0.1, "  at its drive (+4 dB): " + std::to_string(r.driveDb));
            check(r.withIr && (int) r.ir.row == 4 && std::abs(r.ir.mm - 55.0) <= 15.0,
                  "  the same speaker x mic within 15 mm: " + (r.withIr ? ampsurd::CabIrModel::describe(r.ir) : std::string("none")));
            check(m::closeness(r.score) >= 85, "  closeness " + std::to_string(m::closeness(r.score)) + " %");
        }
    }
    // 2. + an EQ: the capture and drive again; the cabinet and EQ together sound like the ones used (an IR and an EQ
    //    can trade places - what counts is the sum)
    {
        const auto rep = timed(di, ref, o);
        const bool found = rep.error.empty() && !rep.results.empty() && rep.results[0].candidate.name == "A2";
        check(found, "AMP + IR + EQ: A2 found (" + (rep.results.empty() ? rep.error : rep.results[0].candidate.name) + ")");
        if (found)
        {
            const auto& r = rep.results[0];
            check(std::abs(r.driveDb - 4.0) <= 1.01, "  within 1 dB of its drive (+4 dB; a cabinet / EQ that trade places move it a little): "
                                                         + std::to_string(r.driveDb));
            const auto trueIr = m::irBands(cab, sr), gotIr = r.withIr ? m::irBands(r.ir, sr) : m::Bands {};
            m::Bands diff {};
            double mean = 0.0;
            for (int b = 0; b < m::kBands; ++b)
            {
                const double f = m::bandCentres()[(size_t) b];
                diff[(size_t) b] = (gotIr[(size_t) b] + r.eq.curveDb[(size_t) b]) - (trueIr[(size_t) b] + ampsurd::ParametricEq::magnitudeDb(bands, f, sr));
                mean += diff[(size_t) b] / m::kBands;
            }
            double sq = 0.0;
            for (double v : diff) sq += (v - mean) * (v - mean);
            const double off = std::sqrt(sq / m::kBands);
            check(off < 1.5 && m::closeness(r.score) >= 80, "  IR + IR EQ within " + std::to_string(off) + " dB of the cabinet + EQ used ("
                                                              + (r.withIr ? ampsurd::CabIrModel::describe(r.ir) : std::string("no IR")) + "), closeness "
                                                              + std::to_string(m::closeness(r.score)) + " %");
            // for my guitar: a darker, quieter guitar - the chain stays, louder INPUT, the EQ fitted again
            auto mine = guitarDi(sr, 20.0, 99, 0.1);
            for (auto& v : mine) v *= 0.5;
            auto r2 = r;
            std::string err;
            const double offset = rep.diRmsDb - m::activeRmsDb(mine, sr);
            const bool ok = m::refit(r2, mine, offset, ref, o, err);
            check(ok && std::abs(r2.driveDb - (r.driveDb + offset)) < 1e-9 && offset > 3.0 && r2.candidate.file == r.candidate.file,
                  "MY GUITAR: " + std::to_string(offset) + " dB quieter -> INPUT " + std::to_string(r2.driveDb) + " dB, closeness "
                      + std::to_string(m::closeness(r2.score)) + " % " + err);
        }
    }

    // other playing: another DI, the spectrum only
    {
        m::Options o2 = o;
        o2.mode = m::Mode::otherTake;
        const auto other = guitarDi(sr, 24.0, 1234);
        const auto rep2 = timed(other, ref, o2);
        bool top2 = false;
        for (size_t i = 0; i < rep2.results.size() && i < 2; ++i) top2 = top2 || rep2.results[i].candidate.name == "A2";
        check(rep2.error.empty() && top2, "OTHER PLAYING: A2 in the top two (" + (rep2.results.empty() ? rep2.error : rep2.results[0].candidate.name) + ")");
    }
    // a DI that is not this playing: refused with a reason
    {
        const auto other = guitarDi(sr, 24.0, 555);
        const auto rep3 = m::run(other, ref, cands, o);
        check(!rep3.error.empty() && rep3.results.empty(), "NOT THE SAME TAKE: refused (" + rep3.error.substr(0, 60) + "...)");
    }
    // cancel
    {
        m::Options o4 = o;
        int calls = 0;
        o4.progress = [&calls](double, const std::string&) { return ++calls < 3; };
        const auto rep4 = m::run(di, ref, cands, o4);
        check(rep4.cancelled && rep4.results.empty(), "CANCEL: stopped after " + std::to_string(calls) + " steps");
    }
    std::printf(failures == 0 ? "ALL PASS\n" : "%d FAILURE(S)\n", failures);
    return failures == 0 ? 0 : 1;
}
