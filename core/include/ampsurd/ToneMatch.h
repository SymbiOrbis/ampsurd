#pragma once

// MATCH TONE (owner 2026-12-25): find the capture, its INPUT (drive), an AMPSURD IR and an IR EQ that sound closest
// to a reference recording of a guitar tone.
//
// How: the DI (the dry guitar) is played through every candidate capture at several drive settings - exactly as
// AMPSURD plays it (the capture's loudness normalisation, the input calibration). Each result is compared with the
// reference:
//   * the long-term spectrum (1/3 octave, 63 Hz .. 12.5 kHz) of the playing (pauses left out). The AMPSURD IRs are
//     tried on it in the spectrum (an IR only shapes the spectrum, so no extra rendering); what an EQ could still fix is
//     fitted as IR EQ bands, what it could not is the main part of the score, a big EQ correction counts a little too
//   * with the reference's own DI (lined up by the note onsets): how the loudness follows the playing (compression /
//     gain: the slope of the output level against the DI level, 10 ms blocks)
// Two passes: all captures briefly at 3 drives (their Lite model if they have one), then the best ones longer at 7
// drives around their best (then 1 dB either side) and the IR positions in finer steps.
//
// Framework independent, no audio thread. run() blocks (worker threads inside); progress() can cancel.

#include "ampsurd/CabIrModel.h"
#include "ampsurd/CaptureModel.h"
#include "ampsurd/ParametricEq.h"

#include <array>
#include <functional>
#include <string>
#include <vector>

namespace ampsurd::match
{
constexpr int kBands = 24; // 1/3 octave, 63 Hz .. 12.5 kHz
const std::array<double, kBands>& bandCentres();
using Bands = std::array<double, kBands>;

// long-term spectrum (dB per band) of the part that is played: Welch frames within 40 dB of the loudest
bool spectrum(const std::vector<double>& x, double sampleRate, Bands& out);
// RMS (dBFS) of the 20 ms blocks within 40 dB of the loudest (the playing, not the pauses); -200 = silence
double activeRmsDb(const std::vector<double>& x, double sampleRate);

// where the reference's notes start against the DI's: ref sample i belongs to DI sample i - lag
struct Alignment
{
    int lag = 0;
    double confidence = 0.0; // the peak against the rest of the correlation (in standard deviations); >= 8 = the same playing
    bool ok = false;
};
Alignment align(const std::vector<double>& di, const std::vector<double>& ref, double sampleRate, double maxLagSeconds = 10.0);

// the IR EQ that makes `diffDb` (wanted minus have, per band) as small as possible: 8 bells (100 Hz .. 10 kHz, at most
// +-12 dB) and the two cuts where the wanted sound falls away steeply at the ends
struct EqFit
{
    std::array<EqBand, ParametricEq::kNumBands> bands {};
    Bands curveDb {};       // the EQ's response at the band centres (level removed)
    double residualDb = 0;  // RMS of what is left after the EQ
    double amountDb = 0;    // RMS of the EQ's own curve
};
EqFit fitEq(const Bands& diffDb, double sampleRate);
// an AMPSURD IR's response per band (level removed)
Bands irBands(const CabPoint& p, double sampleRate);

struct Candidate
{
    std::string file;           // the .nam that is played
    std::string name;           // shown
    std::string ampFile;        // a step of an AMPSURD amp (.ampsurdamp): the amp, and `knob` its GAIN position
    double knob = -1.0;
};

enum class Mode
{
    sameTake,   // the reference's own DI: lined up, the dynamics compared too (the exact case)
    otherTake   // a DI of other playing (own playing of the part, or the guitar profile): the spectrum only
};

struct Options
{
    double sampleRate = 48000.0;
    Mode mode = Mode::sameTake;
    bool tryIrs = true;                    // AMPSURD IRs (for amp-only captures); "no IR" is always tried too
    std::vector<double> coarseDrives { -6.0, 0.0, 6.0 };
    std::vector<double> fineSteps { -8.0, -4.0, -2.0, 0.0, 2.0, 4.0, 8.0 }; // around the first pass's best, then +-1 dB
    double coarseSeconds = 6.0, fineSeconds = 16.0;
    int keep = 6;                          // captures in the second pass / results
    int threads = 0;                       // 0 = cores - 1
    // the input calibration AMPSURD applies for a capture (dB, 0 = none) - the same input level as when playing
    std::function<double(const CaptureInfo&)> trimDb;
    // 0..1 and what is being done; false = stop
    std::function<bool(double, const std::string&)> progress;
};

struct Result
{
    Candidate candidate;
    double driveDb = 0.0;      // gain on the DI's samples (besides the calibration) - the amp's INPUT when the guitar
                               // reaches AMPSURD as loud as this DI
    bool withIr = false;
    CabPoint ir;
    EqFit eq;
    double score = 0.0;        // lower = closer (dB-like)
    double spectrumDb = 0.0;   // RMS spectrum difference before the EQ
    double dynamicsDiff = 0.0; // slope difference (sameTake), 0 otherwise
    Bands candidateDb {}, referenceDb {}; // for the picture (level removed; candidate with its IR, without the EQ)
};

struct Report
{
    std::vector<Result> results;   // best first, one per capture
    std::string error;
    bool cancelled = false;
    Alignment alignment;
    double diRmsDb = -200.0;
    int tried = 0;
    std::vector<std::string> failed; // files that could not be loaded / played
};

Report run(const std::vector<double>& di, const std::vector<double>& ref, const std::vector<Candidate>& candidates, const Options& options);

// "for my guitar": the same chain played with another DI (the guitar profile's recording, `driveOffsetDb` louder or
// softer than the DI it was matched with) - its spectrum, and the IR EQ fitted again against the reference
bool refit(Result& r, const std::vector<double>& otherDi, double driveOffsetDb, const std::vector<double>& ref, const Options& options,
           std::string& error);

// a score as "how close" for people: 100 = the same, 0 = far away (score 12 dB and more)
int closeness(double score);
} // namespace ampsurd::match
