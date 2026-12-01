// cab_ir_test: the AMPSURD IR model (core/CabIrModel) against the owner's generated IR set (AMPSURD_IRs v6).
//   cab_ir_test [dir]   dir = a folder with the set's "48k" / "44.1k" sub-folders (or the WAVs directly);
//                       default: tests/data/ampsurd_irs (a few reference files from the set, in CI)
// Checks: every file = the model at its row / position (shape, after unit-energy normalisation, as AMPSURD
// uses IRs); points between grid points lie between their neighbours; any sample rate; speed.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <regex>
#include <string>
#include <vector>

#include "ToolUtils.h"
#include "ampsurd/CabIrModel.h"

using ampsurd::CabIrModel;
using ampsurd::CabPoint;
namespace fs = std::filesystem;

static int failures = 0;
static void check(bool ok, const std::string& what)
{
    std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", what.c_str());
    if (!ok) ++failures;
}

static std::vector<double> unitEnergy(std::vector<double> x)
{
    double e = 0.0;
    for (double v : x) e += v * v;
    const double g = e > 0.0 ? 1.0 / std::sqrt(e) : 0.0;
    for (auto& v : x) v *= g;
    return x;
}

// magnitude (dB) at frequency f of an IR
static double magDb(const std::vector<double>& ir, double f, double sr)
{
    double re = 0.0, im = 0.0;
    for (size_t n = 0; n < ir.size(); ++n)
    {
        re += ir[n] * std::cos(2.0 * M_PI * f * (double) n / sr);
        im -= ir[n] * std::sin(2.0 * M_PI * f * (double) n / sr);
    }
    return 10.0 * std::log10(re * re + im * im + 1e-30);
}

int main(int argc, char** argv)
{
    const fs::path dir = argc > 1 ? fs::path(argv[1]) : fs::path(AMPSURD_SOURCE_DIR) / "tests" / "data" / "ampsurd_irs";
    const std::regex nameRe("AMPSURD-412-(30|77|SWAMP)-(57|421|121)-P([0-9]+)mm\\.wav");
    int files = 0;
    double worst = 0.0;
    std::string worstName;
    if (fs::exists(dir))
        for (const auto& entry : fs::recursive_directory_iterator(dir))
        {
            std::smatch m;
            const auto name = entry.path().filename().string();
            if (!entry.is_regular_file() || !std::regex_match(name, m, nameRe)) continue;
            const int spk = m[1] == "30" ? 0 : m[1] == "77" ? 1 : 2;
            const int mic = m[2] == "57" ? 0 : m[2] == "421" ? 1 : 2;
            const double mm = std::stod(m[3]);
            std::vector<float> audio;
            double sr = 0.0;
            if (!tools::loadWav(entry.path().string(), audio, sr)) { check(false, "read " + name); continue; }
            const auto ref = unitEnergy(std::vector<double>(audio.begin(), audio.end()));
            const auto mine = unitEnergy(CabIrModel::make({ (double) CabIrModel::rowOf(spk, mic), mm }, sr));
            double d = ref.size() == mine.size() ? 0.0 : 1.0;
            for (size_t i = 0; i < std::min(ref.size(), mine.size()); ++i) d = std::max(d, std::abs(ref[i] - mine[i]));
            if (d > worst) { worst = d; worstName = name + " @ " + std::to_string((int) sr); }
            // the owner's files use the old tags (30/77/SWAMP x 57/421/121); exported files get AMPSURD's own names
            // (owner 2026-11-07: no trademarks): the same file name with the new tags
            static const char* spkNew[] { "BRIT30", "HEAVY77", "BAYOU" };
            static const char* micNew[] { "DYN", "DYNWIDE", "RIBBON" };
            const std::string expected = std::string("AMPSURD-412-") + spkNew[spk] + "-" + micNew[mic] + "-P" + m[3].str() + "mm.wav";
            if (CabIrModel::fileName({ (double) CabIrModel::rowOf(spk, mic), mm }) + ".wav" != expected)
                check(false, "file name for " + name + ": " + CabIrModel::fileName({ (double) CabIrModel::rowOf(spk, mic), mm }));
            ++files;
        }
    std::printf("compared %d files from %s, largest sample difference %.2e (%s)\n", files, dir.string().c_str(), worst, worstName.c_str());
    // 24-bit files: quantisation alone is ~1e-7 of full scale
    check(files > 0 && worst < 2e-5, "the model = the owner's IR files (" + std::to_string(files) + " files)");

    // between grid points: 47.5 mm lies between 45 and 50 mm; row 0.5 between V30 SM57 and V30 MD421 (at 5 kHz)
    {
        const double sr = 48000.0;
        auto at = [&](CabPoint p, double f) { return magDb(unitEnergy(CabIrModel::make(p, sr)), f, sr); };
        bool between = true;
        for (double f : { 120.0, 800.0, 3000.0, 5000.0, 8000.0 })
        {
            const double a = at({ 0, 45 }, f), b = at({ 0, 50 }, f), c = at({ 0, 47.5 }, f);
            const double x = at({ 0, 60 }, f), y = at({ 1, 60 }, f), z = at({ 0.5, 60 }, f);
            between = between && c >= std::min(a, b) - 0.05 && c <= std::max(a, b) + 0.05
                      && z >= std::min(x, y) - 0.05 && z <= std::max(x, y) + 0.05;
        }
        check(between, "points between the grid lie between their neighbours (position and mic blend)");
    }
    // any rate; finite; names / refs
    {
        bool ok = true;
        for (double sr : { 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 })
        {
            const auto ir = CabIrModel::make({ 4.3, 66.0 }, sr);
            double e = 0.0;
            for (double v : ir) ok = ok && std::isfinite(v), e += v * v;
            ok = ok && e > 1e-12 && ir.size() == (size_t) CabIrModel::kIrLength;
        }
        check(ok, "IRs at 44.1 / 48 / 88.2 / 96 / 192 kHz are finite and not silent");
        CabPoint p;
        const bool refOk = CabIrModel::fromRef(CabIrModel::toRef({ 3.25, 47.5 }), p) && std::abs(p.row - 3.25) < 1e-6
                           && std::abs(p.mm - 47.5) < 1e-6 && !CabIrModel::fromRef("C:/irs/x.wav", p);
        std::printf("  %s | %s | %s\n", CabIrModel::describe({ 0, 25 }).c_str(), CabIrModel::describe({ 0.3, 47.5 }).c_str(),
                    CabIrModel::describe({ 2.5, 100 }).c_str());
        check(refOk && CabIrModel::describe({ 0, 25 }) == "BRIT 30 + DYN, 25 mm"
                  && CabIrModel::describe({ 0.3, 47.5 }) == "BRIT 30 + 70 % DYN / 30 % RIBBON, 47.5 mm"
                  && CabIrModel::describe({ 1, 30 }) == "BRIT 30 + RIBBON, 30 mm" && CabIrModel::describe({ 2, 30 }) == "BRIT 30 + DYN WIDE, 30 mm"
                  && CabIrModel::fromRef("ampsurd-ir:1.0000,40.000", p) && p.row == 2.0, // old ref: V30 MD421 -> its new row
              "preset reference and names");
    }
    // the map with sliding rows (0.9.8)
    {
        using L = std::array<int, 9>;
        const L ident { 0, 1, 2, 3, 4, 5, 6, 7, 8 };
        // a row runs there and back: 0 .. 100 .. 0 (21 boxes, every 40), linear between box centres
        const bool tri = CabIrModel::mmOnMap(0, 0) == 0.0 && CabIrModel::mmOnMap(0, 5) == 25.0 && CabIrModel::mmOnMap(0, 20) == 100.0
                         && CabIrModel::mmOnMap(0, 21) == 95.0 && CabIrModel::mmOnMap(3, 3) == 0.0 && CabIrModel::mmOnMap(3, 2) == 5.0
                         && CabIrModel::mmOnMap(-2, 0) == 10.0 && CabIrModel::mmOnMap(0, 2.5) == 12.5
                         && CabIrModel::mmOnMap(40, 4) == CabIrModel::mmOnMap(0, 4);
        check(tri, "MAP: a slid row runs there and back (0 .. 100 .. 0), positions in between are in between");
        // on the default map every point sounds exactly like the old simple point
        double worst = 0.0;
        for (const CabPoint sp : { CabPoint { 0, 25 }, CabPoint { 3.0, 45.0 }, CabPoint { 4.3, 66.0 }, CabPoint { 7.5, 80 } })
        {
            const auto m = CabIrModel::onDefaultMap(sp);
            const auto a = CabIrModel::make(sp, 48000.0), b = CabIrModel::make(m, 48000.0);
            for (size_t i = 0; i < a.size(); ++i) worst = std::max(worst, std::abs(a[i] - b[i]));
        }
        check(worst < 1e-9, "MAP: old presets on the default map sound the same (difference " + std::to_string(worst) + ")");
        // a box centre = that IR alone; rows reordered and slid
        L order { 0, 2, 1, 3, 4, 5, 6, 7, 8 }, off {};
        off[1] = 4; // V30 + MD421 slid 4 boxes right
        const auto centre = CabIrModel::atMap(order, off, 11.0, 1.0); // display row 1 = V30 MD421, box 11 -> index 7 = 35 mm
        const auto pure = CabIrModel::make({ (double) CabIrModel::rowOf(0, 1), 35.0 }, 48000.0), got = CabIrModel::make(centre, 48000.0);
        double dc = 0.0;
        for (size_t i = 0; i < pure.size(); ++i) dc = std::max(dc, std::abs(pure[i] - got[i]));
        // between rows: V30 SM57 at 55 mm (box 11, not slid) with V30 MD421 at 35 mm
        const auto mid = CabIrModel::atMap(order, off, 11.0, 0.5);
        const bool midOk = mid.row == 0 && mid.mm == 55.0 && mid.rowB == 2 && mid.mmB == 35.0 && std::abs(mid.t - 0.5) < 1e-12;
        std::printf("  %s | %s\n", CabIrModel::describe(mid).c_str(), CabIrModel::fileName(mid).c_str());
        check(dc < 1e-9 && midOk && CabIrModel::describe(mid) == "50 % BRIT 30 + DYN 55 mm / 50 % BRIT 30 + DYN WIDE 35 mm",
              "MAP: a box centre = that IR alone; between rows = each row at its own position, blended");
        // the reference keeps the sound and the map; old references still load
        CabPoint back;
        const bool refOk = CabIrModel::fromRef(CabIrModel::toRef(mid), back) && back == mid
                           && CabIrModel::toRef(CabPoint { 3.25, 47.5 }).rfind("ampsurd-ir2:", 0) == 0
                           && !CabIrModel::fromRef("ampsurd-ir3:1,2,3", back);
        L bad { 0, 0, 1, 2, 3, 4, 5, 6, 7 };
        const auto fixed = CabIrModel::atMap(bad, off, 0, 0);
        check(refOk && fixed.order == ident, "MAP: the preset reference keeps the point and the map; a broken row order is reset");
        // a 0.9.8 .. 0.9.30 reference (16-box map, 25 .. 100 mm): same sound, and on the new map the point shows the
        // same positions - its row slid 4, the other unslid; the point at old box 6.0 (and a fractional one)
        bool v3Ok = true;
        for (const double ox : { 6.0, 13.4, 0.0, 15.0 })
            for (const double oy : { 1.0, 0.5, 0.25 })
            {
                // the old map's positions at that point (period 30, 25 + 5 x index)
                auto oldMm = [](int o, double x) { double q = std::fmod(std::fmod(x - o, 30.0) + 30.0, 30.0); return 25.0 + 5.0 * (q <= 15.0 ? q : 30.0 - q); };
                const int d0 = (int) std::floor(oy), d1 = std::min(d0 + 1, 8);
                const double t = oy - d0;
                char ref[400];
                std::snprintf(ref, sizeof ref, "ampsurd-ir3:%d,%.3f,%d,%.3f,%.4f;%.4f,%.4f;0,2,1,3,4,5,6,7,8;0,4,0,0,0,0,0,0,7", order[(size_t) d0],
                              oldMm(off[(size_t) d0], ox), order[(size_t) d1], oldMm(off[(size_t) d1], ox), t, ox, oy);
                CabPoint q;
                if (!CabIrModel::fromRef(ref, q)) { v3Ok = false; continue; }
                const auto onNew = CabIrModel::atMap(q.order, q.offset, q.x, q.y);
                v3Ok = v3Ok && q.sameSound(onNew) && std::abs(q.x - (ox + 5.0)) < 1e-9 && std::abs(q.mm - oldMm(off[(size_t) d0], ox)) < 1e-9
                       && CabIrModel::toRef(q).rfind("ampsurd-ir4:", 0) == 0;
                if (!v3Ok) { std::printf("  v3 %s -> %s / %s\n", ref, CabIrModel::toRef(q).c_str(), CabIrModel::toRef(onNew).c_str()); break; }
            }
        check(v3Ok, "MAP: an old 16-box map reference loads with the same sound and shows the same positions on the 21-box map");
    }
    // 0 .. 20 mm (owner 2026-12-01): the dust cap, from the same position formula - brighter towards the centre;
    // 25 .. 100 mm unchanged (checked above against the owner's 144 files)
    {
        auto band = [](const std::vector<double>& ir, double f) { return magDb(ir, f, 48000.0); };
        const auto a0 = CabIrModel::make({ 0, 0 }, 48000.0), a25 = CabIrModel::make({ 0, 25 }, 48000.0);
        bool finite = true;
        for (double mm = 0.0; mm <= 20.0; mm += 2.5)
            for (double v : CabIrModel::make({ 4.0, mm }, 48000.0)) finite = finite && std::isfinite(v);
        const double d5k = band(a0, 5000.0) - band(a25, 5000.0), d300 = band(a0, 300.0) - band(a25, 300.0);
        std::printf("  0 mm vs 25 mm: 5 kHz %+.1f dB, 300 Hz %+.1f dB | %s\n", d5k, d300, CabIrModel::fileName({ 0, 0 }).c_str());
        check(finite && d5k > 1.0 && std::abs(d300) < 1.5 && CabIrModel::describe({ 0, 0 }) == "BRIT 30 + DYN, 0 mm"
                  && CabIrModel::fileName({ 0, 5 }) == "AMPSURD-412-BRIT30-DYN-P005mm",
              "0 .. 20 mm: calculated, brighter than 25 mm, named like the set");
    }
    // speed (a new point while dragging must be quick)
    {
        CabIrModel::make({ 0, 25 }, 48000.0); // cache
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < 20; ++i) CabIrModel::make({ i * 0.4, 25.0 + i * 3.7 }, 48000.0);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / 20.0;
        std::printf("one IR: %.1f ms\n", ms);
        check(ms < 60.0, "a new IR in well under 0.1 s");
    }
    std::printf(failures == 0 ? "ALL PASS\n" : "%d FAILED\n", failures);
    return failures == 0 ? 0 : 1;
}
