#include "ampsurd/Engine.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace ampsurd
{
namespace
{
// the log's timing (Engine::BlockTimes): a cheap monotonic clock in ms
inline double nowMs() noexcept
{
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
} // namespace

Engine::Engine()
{
    for (int i = 0; i < kNumSlots; ++i)
    {
        for (int j = 0; j < kNumSlots; ++j)
            cov[(size_t) i][(size_t) j].store(i == j ? 1.0 : 0.0);
        covValid[(size_t) i].store(false);
        effectivePercent[(size_t) i].store(0.0f);
        loaded[(size_t) i].store(false);
    }
}

void Engine::prepare(double sr, int maxBlockSize, double maxDelayMs)
{
    sampleRate = sr;
    const int maxBlock = std::max(1, maxBlockSize);
    const int maxDelay = (int) std::ceil(maxDelayMs * 0.001 * sr) + 2;
    scratch.assign((size_t) maxBlock * kNumSlots, 0.0);
    for (int i = 0; i < kNumSlots; ++i)
    {
        slots[(size_t) i].prepare(sr, maxBlock);
        for (auto& pd : pedals[(size_t) i]) pd.prepare(sr, maxBlock);
        pedalMix[(size_t) i].fill(0.0);
        pedalGain[(size_t) i].fill(1.0);
        irSlots[(size_t) i].prepare(sr, maxBlock);
        toneStacks[(size_t) i].prepare(sr, maxBlock);
        irEqs[(size_t) i].prepare(sr);
        aligners[(size_t) i].prepare(sr, maxDelay);
        eqs[(size_t) i].prepare(sr);
        gates[(size_t) i].prepare(sr);
        gains[(size_t) i] = 0.0;
        gainsR[(size_t) i] = 0.0;
    }
    gainCoef = 1.0 - std::exp(-1.0 / (0.025 * sr)); // 25 ms gain smoothing
    frankCoef = 1.0 - std::exp(-1.0 / (0.030 * sr)); // 30 ms crossfade blend <-> Frankenstein
    frankOut.assign((size_t) maxBlock, 0.0);
    frankOutR.assign((size_t) maxBlock, 0.0);
    scratchR.assign((size_t) maxBlock, 0.0);
    globalEq.prepare(sr);
    globalEqR.prepare(sr);
    globalEq2.prepare(sr);
    globalEq2R.prepare(sr);
    blendTone.prepare(sr);
    blendTone2.prepare(sr);
    toneTracker.prepare(sr);
    for (auto& sig : trackSig) sig = { -1.0, 0.0, 0.0, 0.0 };
    frankenstein.prepare(sr, maxBlock);
    frankMix = 0.0;
    splitter.prepare(sr, maxBlock);
    splitIn.assign((size_t) maxBlock * kNumSlots, 0.0);
    trimBuf.assign((size_t) maxBlock * kNumSlots, 0.0);
    pedalBuf.assign((size_t) maxBlock * kNumSlots, 0.0);
    asleep.fill(false);
    holdLeft.fill(0);
    warmLeft.fill(0);
    holdSamples = (int) std::lround(0.5 * sr);
    warmSamples = (int) std::lround(0.1 * sr);
    if (runner.numWorkers() == 0 && wantedWorkers != 0)
        runner.start(wantedWorkers < 0 ? ParallelRunner::recommendedWorkers(kNumSlots - 1) : wantedWorkers);
    trimNow.fill(-1.0); // snaps to the first requested trim
    trimCoef = 1.0 - std::exp(-1.0 / (0.020 * sr));
    notesRouting = false;
    splitterSnap = true;
    routeGain = 1.0;
    routeStep = 1.0 / (0.020 * sr);
}

void Engine::setCovariance(const std::array<std::array<double, kNumSlots>, kNumSlots>& C,
                           const std::array<bool, kNumSlots>& valid) noexcept
{
    for (int i = 0; i < kNumSlots; ++i)
    {
        for (int j = 0; j < kNumSlots; ++j)
            cov[(size_t) i][(size_t) j].store(C[(size_t) i][(size_t) j], std::memory_order_relaxed);
        covValid[(size_t) i].store(valid[(size_t) i], std::memory_order_release);
    }
    bandCovValid.store(false, std::memory_order_release);
}

void Engine::setCovariance(const Matrix& C, const std::array<bool, kNumSlots>& valid,
                           const std::array<Matrix, BlendToneEq::kBands>& bands) noexcept
{
    for (int b = 0; b < BlendToneEq::kBands; ++b)
        for (int i = 0; i < kNumSlots; ++i)
            for (int j = 0; j < kNumSlots; ++j)
                bandCov[(size_t) b][(size_t) i][(size_t) j].store(bands[(size_t) b][(size_t) i][(size_t) j], std::memory_order_relaxed);
    setCovariance(C, valid);
    bandCovValid.store(true, std::memory_order_release);
}

BlendToneEq::Gains Engine::computeToneCorrection(const std::array<double, kNumSlots>& p,
                                                 const std::array<Matrix, BlendToneEq::kBands>& bands,
                                                 const std::array<bool, kNumSlots>& valid,
                                                 const std::array<std::array<double, 2>, kNumSlots>& pan, double G) noexcept
{
    BlendToneEq::Gains out {};
    int audible = 0;
    for (int i = 0; i < kNumSlots; ++i)
        if (p[(size_t) i] > 0.0)
        {
            if (!valid[(size_t) i]) return out; // not measured yet: no tone correction
            ++audible;
        }
    if (audible < 2 || G <= 0.0) return out;
    double total = 0.0;
    std::array<double, BlendToneEq::kBands> e {};
    for (int b = 0; b < BlendToneEq::kBands; ++b)
    {
        for (int i = 0; i < kNumSlots; ++i)
            e[(size_t) b] += p[(size_t) i] * std::max(0.0, bands[(size_t) b][(size_t) i][(size_t) i]);
        total += e[(size_t) b];
    }
    for (int b = 0; b < BlendToneEq::kBands; ++b)
    {
        if (e[(size_t) b] <= 1e-5 * total) continue; // practically nothing in this band: leave it alone
        const double Gb = computeCompensation(p, bands[(size_t) b], valid, pan);
        out[(size_t) b] = std::clamp(20.0 * std::log10(Gb / G), -BlendToneEq::kMaxCorrectionDb, BlendToneEq::kMaxCorrectionDb);
    }
    return out;
}

std::array<bool, kNumSlots> Engine::computeAudible(const EngineSettings& s, const std::array<bool, kNumSlots>& isLoaded) noexcept
{
    bool anySolo = false;
    for (int i = 0; i < kNumSlots; ++i)
        anySolo = anySolo || (isLoaded[(size_t) i] && s.slots[(size_t) i].solo);
    std::array<bool, kNumSlots> a {};
    for (int i = 0; i < kNumSlots; ++i)
        a[(size_t) i] = isLoaded[(size_t) i] && !s.slots[(size_t) i].mute && (!anySolo || s.slots[(size_t) i].solo);
    return a;
}

std::array<double, kNumSlots> Engine::computeProportions(const EngineSettings& s,
                                                         const std::array<bool, kNumSlots>& isLoaded) noexcept
{
    bool anySolo = false;
    for (int i = 0; i < kNumSlots; ++i)
        anySolo = anySolo || (isLoaded[(size_t) i] && s.slots[(size_t) i].solo);

    std::array<bool, kNumSlots> audible {};
    double sum = 0.0;
    int count = 0;
    for (int i = 0; i < kNumSlots; ++i)
    {
        const auto& ss = s.slots[(size_t) i];
        audible[(size_t) i] = isLoaded[(size_t) i] && !ss.mute && (!anySolo || ss.solo);
        if (audible[(size_t) i])
        {
            sum += std::max(0.0f, ss.mix);
            ++count;
        }
    }

    std::array<double, kNumSlots> p {};
    for (int i = 0; i < kNumSlots; ++i)
    {
        if (!audible[(size_t) i])
            continue;
        p[(size_t) i] = sum > 1e-9 ? std::max(0.0f, s.slots[(size_t) i].mix) / sum : 1.0 / count;
    }
    return p;
}

std::array<double, 2> Engine::panGains(float pan) noexcept
{
    if (pan == 0.0f)
        return { 1.0, 1.0 }; // exactly unity: a centred amp sounds exactly as without PAN
    const double theta = (std::clamp((double) pan, -1.0, 1.0) + 1.0) * 0.25 * 3.14159265358979323846;
    return { std::sqrt(2.0) * std::cos(theta), std::sqrt(2.0) * std::sin(theta) };
}

double Engine::computeCompensation(const std::array<double, kNumSlots>& p,
                                   const std::array<std::array<double, kNumSlots>, kNumSlots>& C,
                                   const std::array<bool, kNumSlots>& valid) noexcept
{
    std::array<std::array<double, 2>, kNumSlots> centred {};
    for (auto& g : centred) g = { 1.0, 1.0 };
    return computeCompensation(p, C, valid, centred);
}

double Engine::computeCompensation(const std::array<double, kNumSlots>& p,
                                   const std::array<std::array<double, kNumSlots>, kNumSlots>& C,
                                   const std::array<bool, kNumSlots>& valid,
                                   const std::array<std::array<double, 2>, kNumSlots>& pan) noexcept
{
    // Unmeasured slots: unit power, fully coherent with everything (=> no boost).
    auto var = [&](int i) { return valid[(size_t) i] ? std::max(0.0, C[(size_t) i][(size_t) i]) : 1.0; };

    double num = 0.0, den = 0.0;
    for (int i = 0; i < kNumSlots; ++i)
    {
        if (p[(size_t) i] <= 0.0) continue;
        num += p[(size_t) i] * var(i);
        for (int j = 0; j < kNumSlots; ++j)
        {
            if (p[(size_t) j] <= 0.0) continue;
            const double cij = (i == j) ? var(i)
                             : (valid[(size_t) i] && valid[(size_t) j]) ? C[(size_t) i][(size_t) j]
                                                                        : std::sqrt(var(i) * var(j));
            // average over the two channels of the pan gains' products (centre: exactly 1)
            const double w = 0.5 * (pan[(size_t) i][0] * pan[(size_t) j][0] + pan[(size_t) i][1] * pan[(size_t) j][1]);
            den += p[(size_t) i] * p[(size_t) j] * cij * w;
        }
    }
    if (num <= 0.0)
        return 1.0;
    const double maxG = std::pow(10.0, kMaxCompensationDb / 20.0);
    const double minG = std::pow(10.0, kMinCompensationDb / 20.0);
    if (den <= num / (maxG * maxG))
        return maxG;
    return std::clamp(std::sqrt(num / den), minG, maxG);
}

void Engine::setMultiCore(int workers)
{
    wantedWorkers = workers;
    runner.stop();
    if (workers != 0)
        runner.start(workers < 0 ? ParallelRunner::recommendedWorkers(kNumSlots - 1) : workers);
}

void Engine::runPathJob(void* context, int index) noexcept
{
    const auto& j = *static_cast<const PathJob*>(context);
    const int i = j.slot[(size_t) index];
    const bool second = j.in2 != nullptr && j.settings->slots[(size_t) i].player == 1;
    j.engine->processPath(i, *j.settings, second ? j.in2 : j.in, j.n, j.stride, j.rotationMix);
}

void Engine::processPath(int i, const EngineSettings& s, const double* in, int n, int stride, double rotationMix) noexcept
{
    // Everything here belongs to path i only, so the five paths can run at the same time.
    const auto& ss = s.slots[(size_t) i];
    auto& tm = times.path[(size_t) i];
    times.ran[(size_t) i] = true;
    double t0 = nowMs();
    double* buf = scratch.data() + (size_t) i * (size_t) stride;
    const double* slotIn = notesRouting ? splitIn.data() + (size_t) i * (size_t) stride : in;
    const double* gateKey = slotIn; // the amp's own gate listens to the guitar as this amp receives it

    // input calibration (exactly 1.0 = untouched, bit-identical)
    const double trimTarget = std::clamp(ss.inputTrim, 0.01, 100.0);
    double& tg = trimNow[(size_t) i];
    if (tg < 0.0) tg = trimTarget;
    if (tg != 1.0 || trimTarget != 1.0)
    {
        double* t = trimBuf.data() + (size_t) i * (size_t) stride;
        for (int k = 0; k < n; ++k)
        {
            tg += (trimTarget - tg) * trimCoef;
            t[k] = slotIn[k] * tg;
        }
        if (std::abs(tg - trimTarget) < 1e-7 * trimTarget) tg = trimTarget;
        slotIn = t;
    }
    double t1 = nowMs();
    tm[BlockTimes::eq] = (float) (t1 - t0);
    // pedal captures before the amp (serial): out = in + mix * (level * pedal(in) - in), 20 ms crossfades
    for (int k = 0; k < kNumPedals; ++k)
    {
        auto& pd = pedals[(size_t) i][(size_t) k];
        const double target = ss.pedalOn[(size_t) k] && pd.hasActiveCapture() ? 1.0 : 0.0;
        double& m = pedalMix[(size_t) i][(size_t) k];
        double& lg = pedalGain[(size_t) i][(size_t) k];
        if (m == 0.0 && target == 0.0)
        {
            lg = std::clamp(ss.pedalLevel[(size_t) k], 0.0, 16.0);
            if (pd.hasPending()) pd.process(slotIn, pedalBuf.data() + (size_t) i * (size_t) stride, n, false); // adopt it
            continue; // bypassed: the pedal does not run
        }
        double* pb = pedalBuf.data() + (size_t) i * (size_t) stride;
        pd.process(slotIn, pb, n, false);
        const double levelTarget = std::clamp(ss.pedalLevel[(size_t) k], 0.0, 16.0);
        for (int s2 = 0; s2 < n; ++s2)
        {
            m += (target - m) * trimCoef;
            lg += (levelTarget - lg) * trimCoef;
            pb[s2] = slotIn[s2] + m * (lg * pb[s2] - slotIn[s2]);
        }
        if (std::abs(target - m) < 1e-6) m = target;
        // the next block reads this pedal's output (the trim buffer is free again: copy there)
        double* t = trimBuf.data() + (size_t) i * (size_t) stride;
        std::copy(pb, pb + n, t);
        slotIn = t;
    }
    double t2 = nowMs();
    tm[BlockTimes::pedals] = (float) (t2 - t1);
    slots[(size_t) i].setMorphPosition(ss.ampGain);
    slots[(size_t) i].process(slotIn, buf, n, false); // level match is applied as levelGain
    double t3 = nowMs();
    tm[BlockTimes::amp] = (float) (t3 - t2);
    toneStacks[(size_t) i].process(buf, n, true);       // AMPSURD amp: BASS / MID / TREBLE (nothing without a filter)

    // cabinet IR and its own EQ (both bypassed together; no CPU without an IR)
    auto& ir = irSlots[(size_t) i];
    ir.process(buf, n, ss.irEnabled);
    const bool irEqActive = ir.hasIr() && ss.irEnabled && ss.irEqEnabled;
    auto& ieq = irEqs[(size_t) i];
    ieq.setBands(irEqActive ? ss.irEq : ParametricEq::neutralised(ss.irEq));
    ieq.setOutputGainDb(irEqActive ? ss.irEqOutDb : 0.0);
    ieq.process(buf, n);
    double t4 = nowMs();
    tm[BlockTimes::cabinet] = (float) (t4 - t3);

    auto& al = aligners[(size_t) i];
    al.setTargets(ss.delaySamples, ss.polarity, ss.phaseRadians, rotationMix);
    al.process(buf, n);

    auto& eq = eqs[(size_t) i];
    eq.setBands(ss.eqEnabled ? ss.eq : ParametricEq::neutralised(ss.eq)); // OFF also releases the cuts
    eq.setOutputGainDb(ss.eqEnabled ? ss.eqOutDb : 0.0);
    eq.process(buf, n);

    // the amp's own noise gate (off: nothing runs once it is fully open)
    auto& gt = gates[(size_t) i];
    gt.setParameters(ss.gateOn, ss.gateThresholdDb, ss.gateDecayMs);
    if (ss.gateOn || gt.getCurrentGain() < 1.0) gt.process(gateKey, buf, n);
    tm[BlockTimes::eq] += (float) (nowMs() - t4);
}

std::array<bool, kNumSlots> Engine::playerMask(const EngineSettings& s, const std::array<bool, kNumSlots>& isLoaded, int g) noexcept
{
    std::array<bool, kNumSlots> m {};
    for (int i = 0; i < kNumSlots; ++i)
        m[(size_t) i] = isLoaded[(size_t) i] && (s.twoPlayers ? (s.slots[(size_t) i].player == 1 ? 1 : 0) : 0) == g;
    return m;
}

void Engine::process(const double* in, double* out, double* outR, int n, const EngineSettings& s,
                     const double* in2, double* out2, double* out2R) noexcept
{
    const int stride = (int) (scratch.size() / kNumSlots);
    // TWO PLAYERS: two groups of amps, each mixed on its own (one group = everything as before)
    const bool two = s.twoPlayers && in2 != nullptr && out2 != nullptr && out2R != nullptr;
    const int groups = two ? 2 : 1;
    auto groupOf = [&](int i) { return two && s.slots[(size_t) i].player == 1 ? 1 : 0; };
    auto maskOf = [&](const std::array<bool, kNumSlots>& l, int g) {
        std::array<bool, kNumSlots> m {};
        for (int i = 0; i < kNumSlots; ++i) m[(size_t) i] = l[(size_t) i] && groupOf(i) == g;
        return m;
    };
    // per group: proportions (sum to 1 within each player's amps) / audible (SOLO within the player)
    auto proportions = [&](const std::array<bool, kNumSlots>& l) {
        std::array<double, kNumSlots> p {};
        for (int g = 0; g < groups; ++g)
        {
            const auto pg = computeProportions(s, maskOf(l, g));
            for (int i = 0; i < kNumSlots; ++i) if (groupOf(i) == g) p[(size_t) i] = pg[(size_t) i];
        }
        return p;
    };
    auto audibleOf = [&](const std::array<bool, kNumSlots>& l) {
        std::array<bool, kNumSlots> a {};
        for (int g = 0; g < groups; ++g)
        {
            const auto ag = computeAudible(s, maskOf(l, g));
            for (int i = 0; i < kNumSlots; ++i) if (groupOf(i) == g) a[(size_t) i] = ag[(size_t) i];
        }
        return a;
    };
    auto onlyGroup = [&](const std::array<double, kNumSlots>& p, int g) {
        std::array<double, kNumSlots> r {};
        for (int i = 0; i < kNumSlots; ++i) if (groupOf(i) == g) r[(size_t) i] = p[(size_t) i];
        return r;
    };
    if (!two && out2 != nullptr) std::fill(out2, out2 + n, 0.0);
    if (!two && out2R != nullptr) std::fill(out2R, out2R + n, 0.0);
    const double tStart = nowMs();
    times.path = {};
    times.ran = {};
    times.paths = times.mix = 0.0f;
    if (n > stride)
    {
        std::fill(out, out + n, 0.0);
        if (outR != nullptr) std::fill(outR, outR + n, 0.0);
        if (out2 != nullptr) std::fill(out2, out2 + n, 0.0);
        if (out2R != nullptr) std::fill(out2R, out2R + n, 0.0);
        return;
    }

    // 0. Frankenstein NOTES mode: the guitar is split BEFORE the amps (each note range -> its amp).
    //    Switching between the modes changes what the amps receive, so the output dips for 20 ms.
    const bool frankAllowed = s.frankenstein.enabled && !two; // TWO PLAYERS: no Frankenstein
    const bool notesWanted = frankAllowed && s.frankenstein.beforeAmps;
    if (notesWanted != notesRouting && routeGain == 0.0)
    {
        notesRouting = notesWanted;
        if (notesRouting)
        {
            splitter.reset();
            splitterSnap = true;
            frankMix = 0.0;
        }
        else if (frankAllowed)
        {
            frankenstein.reset();
            frankMix = 1.0; // continue directly in TONE mode (while silent)
            const auto lay = computeFrankensteinLayout(s.frankenstein, [&] {
                std::array<bool, kNumSlots> l {};
                for (int i = 0; i < kNumSlots; ++i) l[(size_t) i] = loaded[(size_t) i].load(std::memory_order_relaxed);
                return computeAudible(s, l);
            }());
            frankenstein.setTarget(lay);
            frankenstein.snapToTarget();
        }
        else
            frankMix = 0.0;
    }
    FrankensteinLayout notesLayout;
    if (notesRouting)
    {
        std::array<bool, kNumSlots> prevLoaded {};
        for (int i = 0; i < kNumSlots; ++i) prevLoaded[(size_t) i] = loaded[(size_t) i].load(std::memory_order_relaxed);
        notesLayout = computeFrankensteinLayout(s.frankenstein, computeAudible(s, prevLoaded));
        splitter.setTarget(notesLayout);
        if (splitterSnap) { splitter.snapToTarget(); splitterSnap = false; }
        std::array<double*, kFrankMaxSlots> ptrs {};
        for (int i = 0; i < kNumSlots; ++i) ptrs[(size_t) i] = splitIn.data() + (size_t) i * (size_t) stride;
        splitter.processSplit(in, ptrs, n);
    }

    // 1. Which amp paths must run? Silent ones sleep (no CPU); see Engine.h.
    std::array<bool, kNumSlots> present {};
    for (int i = 0; i < kNumSlots; ++i)
        present[(size_t) i] = slots[(size_t) i].hasActiveCapture() || slots[(size_t) i].hasPending();
    {
        const auto audiblePre = audibleOf(present);
        const auto pPre = proportions(present);
        const bool splitting = notesRouting || frankAllowed || frankMix > 0.0;
        int count = 0;
        for (int i = 0; i < kNumSlots; ++i)
        {
            const bool wanted = slots[(size_t) i].hasPending()
                                || gains[(size_t) i] != 0.0 || gainsR[(size_t) i] != 0.0
                                || (present[(size_t) i] && audiblePre[(size_t) i] && (splitting || pPre[(size_t) i] > 0.0));
            int& hold = holdLeft[(size_t) i];
            hold = wanted ? holdSamples : std::max(0, hold - n);
            const bool run = wanted || hold > 0;
            if (run && asleep[(size_t) i])
            {
                asleep[(size_t) i] = false;
                // stale internal state from before the sleep: run unheard first (a capture that is
                // only now arriving fades in from silence anyway)
                warmLeft[(size_t) i] = slots[(size_t) i].hasActiveCapture() ? warmSamples : 0;
            }
            else if (!run && !asleep[(size_t) i])
            {
                asleep[(size_t) i] = true;
                std::fill(scratch.data() + (size_t) i * (size_t) stride, scratch.data() + (size_t) (i + 1) * (size_t) stride, 0.0);
            }
            if (run) job.slot[(size_t) count++] = i;
        }
        activePaths.store(count, std::memory_order_relaxed);

        // 2. Run the paths (capture -> IR -> IR EQ -> align -> EQ), on several cores when available.
        job.engine = this;
        job.settings = &s;
        job.in = in;
        job.in2 = two ? in2 : nullptr;
        job.n = n;
        job.stride = stride;
        job.rotationMix = s.rotationActive ? 1.0 : 0.0;
        // an AMPSURD amp may run its two GAIN captures on two cores (owner 2026-11-07): helpers that have no amp
        // of their own then watch for that work during the block
        bool sideWork = false;
        for (int k = 0; k < count; ++k) sideWork = sideWork || slots[(size_t) job.slot[(size_t) k]].activeIsMorph();
        const double tPaths = nowMs();
        runner.run(count, &Engine::runPathJob, &job, sideWork);
        times.paths = (float) (nowMs() - tPaths);
    }

    // a path that just woke up is treated like a capture that is still loading until it is warm
    std::array<bool, kNumSlots> isLoaded {};
    for (int i = 0; i < kNumSlots; ++i)
    {
        const bool active = slots[(size_t) i].hasActiveCapture();
        loaded[(size_t) i].store(active, std::memory_order_relaxed);
        int& warm = warmLeft[(size_t) i];
        if (warm > 0 && !asleep[(size_t) i]) warm = std::max(0, warm - n);
        isLoaded[(size_t) i] = active && !asleep[(size_t) i] && warm == 0;
    }

    // 3. Mix law (TWO PLAYERS: per player).
    const auto p = proportions(isLoaded);
    std::array<std::array<double, kNumSlots>, kNumSlots> C {};
    std::array<bool, kNumSlots> valid {};
    for (int i = 0; i < kNumSlots; ++i)
    {
        valid[(size_t) i] = covValid[(size_t) i].load(std::memory_order_acquire);
        for (int j = 0; j < kNumSlots; ++j)
            C[(size_t) i][(size_t) j] = cov[(size_t) i][(size_t) j].load(std::memory_order_relaxed);
    }
    std::array<std::array<double, 2>, kNumSlots> pan {};
    // Frankenstein is mono (owner 2026-11-24): while it plays (NOTES routing), every amp is centred - the
    // TONE split below uses centred gains too. The amps' PAN settings are kept for when it is switched off.
    for (int i = 0; i < kNumSlots; ++i) pan[(size_t) i] = notesRouting ? panGains(0.0f) : panGains(s.slots[(size_t) i].pan);
    std::array<double, 2> Gs { 1.0, 1.0 };
    for (int g = 0; g < groups; ++g) Gs[(size_t) g] = computeCompensation(onlyGroup(p, g), C, valid, pan);
    const double G = Gs[0];
    // Right channel is accumulated separately (or not at all for mono callers).
    double* R = outR != nullptr ? outR : scratchR.data();
    compensationDb.store((float) (20.0 * std::log10(G)), std::memory_order_relaxed);

    // 4. Gain, pan, sum (TWO PLAYERS: each amp into its player's output).
    const auto audibleNow = audibleOf(isLoaded);
    std::fill(out, out + n, 0.0);
    std::fill(R, R + n, 0.0);
    if (two)
    {
        std::fill(out2, out2 + n, 0.0);
        std::fill(out2R, out2R + n, 0.0);
    }
    for (int i = 0; i < kNumSlots; ++i)
    {
        const auto& ss = s.slots[(size_t) i];
        const double* buf = scratch.data() + (size_t) i * (size_t) stride;
        effectivePercent[(size_t) i].store((float) (100.0 * p[(size_t) i]), std::memory_order_relaxed);
        const int grp = groupOf(i);
        double* oL = grp == 1 ? out2 : out;
        double* oR = grp == 1 ? out2R : R;

        // NOTES mode: every amp plays its own note range in full (no fader blend / mix law)
        const double base = notesRouting ? (audibleNow[(size_t) i] ? ss.levelGain : 0.0) : p[(size_t) i] * Gs[(size_t) grp] * ss.levelGain;
        const double target = base * pan[(size_t) i][0], targetR = base * pan[(size_t) i][1];
        double g = gains[(size_t) i], gr = gainsR[(size_t) i];
        if (g == 0.0 && target == 0.0 && gr == 0.0 && targetR == 0.0)
            continue;
        for (int k = 0; k < n; ++k)
        {
            g += (target - g) * gainCoef;
            gr += (targetR - gr) * gainCoef;
            oL[k] += g * buf[k];
            oR[k] += gr * buf[k];
        }
        if (std::abs(target - g) < 1e-9) g = target;
        if (std::abs(targetR - gr) < 1e-9) gr = targetR;
        gains[(size_t) i] = g;
        gainsR[(size_t) i] = gr;
    }

    // 4b. Tone of the blend: per-band mix law on top of G (BlendToneEq.h). Not in NOTES mode. TWO PLAYERS: per player.
    {
        BlendToneEq::Gains t {}, t2 {};
        if (!notesRouting && bandCovValid.load(std::memory_order_acquire))
        {
            {
                std::array<Matrix, BlendToneEq::kBands> B {};
                for (int b = 0; b < BlendToneEq::kBands; ++b)
                    for (int i = 0; i < kNumSlots; ++i)
                        for (int j = 0; j < kNumSlots; ++j)
                            B[(size_t) b][(size_t) i][(size_t) j] = bandCov[(size_t) b][(size_t) i][(size_t) j].load(std::memory_order_relaxed);
                t = computeToneCorrection(onlyGroup(p, 0), B, valid, pan, G);
                if (two) t2 = computeToneCorrection(onlyGroup(p, 1), B, valid, pan, Gs[1]);
            }
            // learned while playing: the paths as they are mixed (after IR, EQ, alignment), level-matched
            std::array<const double*, kNumSlots> paths {};
            std::array<double, kNumSlots> scale {};
            std::array<bool, kNumSlots> learned {};
            for (int i = 0; i < kNumSlots; ++i)
            {
                const auto& ss = s.slots[(size_t) i];
                const std::array<double, 4> sig { (double) slots[(size_t) i].getSwapCount(), ss.delaySamples, ss.polarity, ss.phaseRadians }; // not asleep / awake: that keeps what was learned
                if (sig != trackSig[(size_t) i]) // another capture / alignment: what was learned is no longer true
                {
                    if (trackSig[(size_t) i][0] >= 0.0) toneTracker.resetSlot(i);
                    trackSig[(size_t) i] = sig;
                }
                if (isLoaded[(size_t) i] && p[(size_t) i] > 0.0)
                {
                    paths[(size_t) i] = scratch.data() + (size_t) i * (size_t) stride;
                    scale[(size_t) i] = ss.levelGain;
                }
                learned[(size_t) i] = toneTracker.tracked(i);
            }
            toneTracker.analyse(paths, scale, n);
            const double w = toneTracker.confidence();
            if (w > 0.0)
            {
                const auto& LB = toneTracker.bands();
                Matrix sum {};
                for (const auto& m : LB)
                    for (int i = 0; i < kNumSlots; ++i)
                        for (int j = 0; j < kNumSlots; ++j) sum[(size_t) i][(size_t) j] += m[(size_t) i][(size_t) j];
                for (int g = 0; g < groups; ++g)
                {
                    const auto pg = onlyGroup(p, g);
                    const double Gl = computeCompensation(pg, sum, learned, pan);
                    const auto tl = computeToneCorrection(pg, LB, learned, pan, Gl);
                    bool usable = true; // every audible amp must have been learned
                    for (int i = 0; i < kNumSlots; ++i) usable = usable && (pg[(size_t) i] <= 0.0 || learned[(size_t) i]);
                    auto& tg = g == 0 ? t : t2;
                    if (usable)
                        for (int b = 0; b < BlendToneEq::kBands; ++b) tg[(size_t) b] = (1.0 - w) * tg[(size_t) b] + w * tl[(size_t) b];
                }
            }
            toneConfidence.store((float) w, std::memory_order_relaxed);
        }
        blendTone.setTargets(t);
        for (int b = 0; b < BlendToneEq::kBands; ++b)
            toneDb[(size_t) b].store((float) blendTone.getTargets()[(size_t) b], std::memory_order_relaxed);
        blendTone.process(out, outR != nullptr ? R : nullptr, n);
        if (two)
        {
            blendTone2.setTargets(t2);
            blendTone2.process(out2, out2R, n);
        }
    }

    // 5. "Create Frankenstein": frequency-split blending of the same aligned, EQ'd, level-matched paths.
    const bool frankOn = frankAllowed && !notesRouting; // TONE mode: split after the amps
    if (frankOn || frankMix > 0.0)
    {
        const auto audible = audibleOf(isLoaded);
        const auto layout = computeFrankensteinLayout(s.frankenstein, audible);
        frankenstein.setTarget(layout);
        if (frankMix == 0.0)
        {
            frankenstein.reset();        // start from a clean state, no frequency sweep
            frankenstein.snapToTarget();
        }
        std::array<const double*, kFrankMaxSlots> amps {};
        std::array<double, kFrankMaxSlots> lg {}, lgR {};
        for (int i = 0; i < kNumSlots; ++i)
        {
            amps[(size_t) i] = isLoaded[(size_t) i] ? scratch.data() + (size_t) i * (size_t) stride : nullptr;
            lg[(size_t) i] = s.slots[(size_t) i].levelGain; // mono: no PAN in Frankenstein
            lgR[(size_t) i] = s.slots[(size_t) i].levelGain;
        }
        frankenstein.process(amps, lg, lgR, frankOut.data(), frankOutR.data(), n);

        const double target = frankOn ? 1.0 : 0.0;
        for (int k = 0; k < n; ++k)
        {
            frankMix += (target - frankMix) * frankCoef;
            out[k] = (1.0 - frankMix) * out[k] + frankMix * frankOut[(size_t) k];
            R[k] = (1.0 - frankMix) * R[k] + frankMix * frankOutR[(size_t) k];
        }
        if (std::abs(target - frankMix) < 1e-6) frankMix = target;

        if (frankOn)
            for (int i = 0; i < kNumSlots; ++i) // percentages = share of the spectrum each amp plays
                effectivePercent[(size_t) i].store((float) (100.0 * layout.spectrumShare[(size_t) i]), std::memory_order_relaxed);
    }

    if (notesRouting)
        for (int i = 0; i < kNumSlots; ++i) // percentages = share of the note range each amp plays
            effectivePercent[(size_t) i].store((float) (100.0 * notesLayout.spectrumShare[(size_t) i]), std::memory_order_relaxed);

    // 5b. dip while the Frankenstein mode switches (amps receive different signals afterwards)
    {
        const double target = notesWanted == notesRouting ? 1.0 : 0.0;
        if (routeGain != 1.0 || target != 1.0)
            for (int k = 0; k < n; ++k)
            {
                routeGain = target > routeGain ? std::min(target, routeGain + routeStep) : std::max(target, routeGain - routeStep);
                const double g = routeGain * routeGain * (3.0 - 2.0 * routeGain);
                out[k] *= g;
                R[k] *= g;
                if (two) { out2[k] *= g; out2R[k] *= g; }
            }
    }

    // 6. Global EQ on the complete blend (same EQ as the paths; OFF glides to flat, then costs nothing).
    const auto geq = s.globalEqEnabled ? s.globalEq : ParametricEq::neutralised(s.globalEq);
    const double geqOut = s.globalEqEnabled ? (double) s.globalEqOutDb : 0.0;
    globalEq.setBands(geq);
    globalEq.setOutputGainDb(geqOut);
    globalEq.process(out, n);
    if (outR != nullptr)
    {
        globalEqR.setBands(geq);
        globalEqR.setOutputGainDb(geqOut);
        globalEqR.process(outR, n);
    }
    if (two)
    {
        globalEq2.setBands(geq);
        globalEq2.setOutputGainDb(geqOut);
        globalEq2.process(out2, n);
        globalEq2R.setBands(geq);
        globalEq2R.setOutputGainDb(geqOut);
        globalEq2R.process(out2R, n);
    }
    times.mix = std::max(0.0f, (float) (nowMs() - tStart) - times.paths); // everything but the paths
}

} // namespace ampsurd
