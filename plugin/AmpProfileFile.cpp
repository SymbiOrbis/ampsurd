#include "AmpProfileFile.h"

#include <cmath>
#include <map>

#include <juce_audio_formats/juce_audio_formats.h>

#include "ampsurd/CaptureAnalyzer.h"
#include "ampsurd/CaptureModel.h"

namespace ampsurd::amp
{
namespace
{
const char* kKnobNames[3] { "bass", "mid", "treble" };

juce::String joinDb(const std::vector<double>& v)
{
    juce::StringArray a;
    for (double d : v) a.add(juce::String(d, 3));
    return a.joinIntoString(",");
}

std::vector<double> splitDb(const juce::String& s)
{
    std::vector<double> v;
    for (auto& t : juce::StringArray::fromTokens(s, ",", "")) v.push_back(t.getDoubleValue());
    return v;
}

juce::File cacheFolderFor(const juce::File& f)
{
    const auto key = juce::String::toHexString((juce::int64) (f.getFullPathName() + "|" + juce::String(f.getLastModificationTime().toMilliseconds())
                                                                 + "|" + juce::String(f.getSize())).hashCode64());
    return juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("AMPSURD amps").getChildFile(f.getFileNameWithoutExtension() + " " + key);
}
// The capture check (owner 2026-11-05: "always check the integrity and quality of the provided NAMs"; "if there is a
// faulty capture, just stop building"). Every gain capture is loaded and played with AMPSURD's test signal. The
// build STOPS (no file is written) when one does not load, plays silence or garbage, does not match its neighbours
// (late by more than 1 ms, or unlike both: correlation below 0.6; compared only with 3 or more captures - with two,
// neither can be blamed), is the same capture as another one, or has less gain than the one before it (NAM's own
// gain estimate falls: files named wrong?).
struct CaptureCheck
{
    double knob = 0.0;
    juce::File file;
    std::vector<double> out;   // the test signal through it
    double namGain = -1.0;     // NAM's own gain estimate (metadata), -1 = none
    juce::String hash;         // metadata weights hash ("" = none)
    juce::String problem;      // why it is left out ("" = fine)
};

// normalised cross-correlation of a against b at the best lag within +-maxLag (lag > 0: a is later)
std::pair<int, double> bestLag(const std::vector<double>& a, const std::vector<double>& b, int maxLag)
{
    const size_t n = std::min(a.size(), b.size());
    size_t size = 1;
    while (size < 2 * n) size <<= 1;
    std::vector<std::complex<double>> fa(size), fb(size);
    for (size_t i = 0; i < n; ++i) { fa[i] = a[i]; fb[i] = b[i]; }
    CaptureAnalyzer::fft(fa, false);
    CaptureAnalyzer::fft(fb, false);
    for (size_t i = 0; i < size; ++i) fa[i] *= std::conj(fb[i]);
    CaptureAnalyzer::fft(fa, true);
    double ea = 0.0, eb = 0.0;
    for (size_t i = 0; i < n; ++i) { ea += a[i] * a[i]; eb += b[i] * b[i]; }
    const double norm = std::sqrt(ea * eb) + 1e-30;
    // the inverse FFT may or may not be scaled: normalise by the zero-lag value's scale
    double scale = 1.0;
    {
        double direct = 0.0;
        for (size_t i = 0; i < n; ++i) direct += a[i] * b[i];
        if (std::abs(fa[0].real()) > 1e-30) scale = direct / fa[0].real();
    }
    int best = 0;
    double bestV = -1e300;
    for (int lag = -maxLag; lag <= maxLag; ++lag)
    {
        const double v = fa[(size_t) (lag >= 0 ? lag : (int) size + lag)].real() * scale;
        if (v > bestV) { bestV = v; best = lag; }
    }
    return { best, bestV / norm };
}

void checkCaptures(std::vector<CaptureCheck>& caps, juce::String& report)
{
    const double sr = 48000.0;
    const int block = 512;
    const auto test = CaptureAnalyzer::makeTestSignal(sr);
    std::map<juce::String, juce::String> byHash;
    for (auto& c : caps)
    {
        // metadata: NAM's gain estimate and the weights hash (both optional)
        const auto json = juce::JSON::parse(c.file);
        if (auto* meta = json.getProperty("metadata", {}).getDynamicObject())
        {
            if (meta->hasProperty("gain")) c.namGain = (double) meta->getProperty("gain");
            c.hash = meta->getProperty("weights_hash").toString();
        }
        auto r = CaptureModel::load(c.file.getFullPathName().toStdString(), sr, block, false);
        if (!r.model) { c.problem = "it does not load (" + juce::String(r.error) + ")"; continue; }
        c.out = CaptureAnalyzer::render(*r.model, test, false);
        double e = 0.0;
        bool finite = true;
        for (double v : c.out) { finite = finite && std::isfinite(v); e += v * v; }
        const double rmsDb = 10.0 * std::log10(e / (double) std::max<size_t>(1, c.out.size()) + 1e-30);
        if (!finite) c.problem = "it plays invalid numbers (a broken capture)";
        else if (rmsDb < -80.0) c.problem = "it plays (almost) silence";
        if (c.hash.isEmpty()) // no hash in the file: its content
            c.hash = "file:" + juce::String(c.file.getSize()) + ":" + juce::String::toHexString(c.file.loadFileAsString().hashCode64());
        if (c.hash.isNotEmpty())
        {
            if (byHash.count(c.hash) && c.problem.isEmpty()) c.problem = "it is the same capture as " + byHash[c.hash] + " (copied under two names?)";
            else byHash[c.hash] = c.file.getFileName();
        }
    }
    // neighbours: repeatedly leave out the capture that matches its neighbours worst, while one does not match
    const int maxLag = (int) (0.020 * sr), lagLimit = (int) (0.001 * sr);
    for (;;)
    {
        std::vector<size_t> ok;
        for (size_t i = 0; i < caps.size(); ++i) if (caps[i].problem.isEmpty()) ok.push_back(i);
        if (ok.size() < 3) break;
        double worstScore = 1e9;
        size_t worst = 0;
        juce::String worstWhy;
        for (size_t k = 0; k < ok.size(); ++k)
        {
            // the better match of its two neighbours (one at the ends)
            double bestCorr = -1.0;
            int lagOfBest = 0;
            for (int dk : { -1, 1 })
            {
                const int j = (int) k + dk;
                if (j < 0 || j >= (int) ok.size()) continue;
                const auto [lag, corr] = bestLag(caps[ok[k]].out, caps[ok[(size_t) j]].out, maxLag);
                if (corr > bestCorr) { bestCorr = corr; lagOfBest = lag; }
            }
            const bool late = std::abs(lagOfBest) > lagLimit, unlike = bestCorr < 0.6;
            if (!late && !unlike) continue;
            const double score = bestCorr - (late ? 1.0 : 0.0);
            if (score < worstScore)
            {
                worstScore = score;
                worst = ok[k];
                worstWhy = late ? "it is " + juce::String(1000.0 * std::abs(lagOfBest) / sr, 1) + " ms " + (lagOfBest > 0 ? "late" : "early")
                                      + " compared with its neighbours (a timing fault, often from training)"
                                : "it sounds unlike its neighbours (similarity " + juce::String(bestCorr, 2) + ", the others are mostly above 0.85)";
            }
        }
        if (worstScore > 1e8) break;
        caps[worst].problem = worstWhy;
    }
    // gain order: NAM's own gain estimate should rise with the knob
    double lastGain = -1.0;
    juce::String lastName;
    for (auto& c : caps)
    {
        if (!c.problem.isEmpty() || c.namGain < 0.0) continue;
        if (lastGain >= 0.0 && c.namGain < lastGain - 0.05)
        {
            c.problem = "it has less gain than " + lastName + " (NAM's estimate " + juce::String(c.namGain, 2) + " vs " + juce::String(lastGain, 2)
                      + ") - are the files named right?";
            continue;
        }
        lastGain = c.namGain;
        lastName = c.file.getFileName();
    }
}
} // namespace

double knobFromText(const juce::String& raw)
{
    const auto t = raw.trim().toLowerCase();
    if (t == "min") return 0.0;
    if (t == "max") return 10.0;
    if (t.length() != 4 || !t.containsOnly("0123456789")) return -1.0;
    int h = t.substring(0, 2).getIntValue();
    const int m = t.substring(2).getIntValue();
    if (m >= 60 || h > 24) return -1.0;
    if (h < 7) h += 12;              // 0300 = 3 pm (a knob never points to 3 am)
    const double knob = (h - 7) + m / 60.0;
    return knob >= 0.0 && knob <= 10.0 ? knob : -1.0;
}

bool read(const juce::File& file, Profile& out, juce::String& error)
{
    juce::ZipFile zip(file);
    const auto* entry = zip.getEntry("amp.xml");
    if (entry == nullptr) { error = "Not an AMPSURD amp (no amp.xml inside): " + file.getFileName(); return false; }
    std::unique_ptr<juce::InputStream> in(zip.createStreamForEntry(*entry));
    const auto xml = in != nullptr ? juce::parseXML(in->readEntireStreamAsString()) : nullptr;
    if (xml == nullptr || !xml->hasTagName("AMPSURD_AMP")) { error = "The amp description inside is damaged: " + file.getFileName(); return false; }
    const auto dir = cacheFolderFor(file);
    if (!dir.getChildFile("amp.xml").existsAsFile())
    {
        dir.createDirectory();
        if (zip.uncompressTo(dir, true).failed()) { error = "Could not unpack " + file.getFileName(); return false; }
    }
    out = {};
    out.name = xml->getStringAttribute("name", file.getFileNameWithoutExtension());
    out.author = xml->getStringAttribute("author");
    out.silenceFloor = xml->hasAttribute("silenceFrom") ? juce::jlimit(0.0, 10.0, xml->getDoubleAttribute("silenceFrom")) : -1.0;
    for (auto* g : xml->getChildWithTagNameIterator("GAIN"))
    {
        const auto f = dir.getChildFile(g->getStringAttribute("file"));
        if (!f.existsAsFile()) { error = "A capture is missing inside the amp: " + g->getStringAttribute("file"); return false; }
        out.steps.push_back({ g->getDoubleAttribute("knob", 5.0), f });
    }
    if (out.steps.empty()) { error = "The amp has no gain captures."; return false; }
    std::sort(out.steps.begin(), out.steps.end(), [](const Profile::Step& a, const Profile::Step& b) { return a.knob < b.knob; });
    auto ts = std::make_shared<ToneStack>();
    const auto& grid = ToneSweep::gridHz();
    for (auto* t : xml->getChildWithTagNameIterator("TONE"))
    {
        const auto knob = t->getStringAttribute("knob").toLowerCase();
        int k = -1;
        for (int i = 0; i < 3; ++i) if (knob == kKnobNames[i]) k = i;
        if (k < 0) continue;
        for (auto* at : t->getChildWithTagNameIterator("AT"))
        {
            auto db = splitDb(at->getStringAttribute("db"));
            if (db.size() != grid.size()) continue; // another grid: not this version
            ts->knobs[(size_t) k].push_back({ at->getDoubleAttribute("pos"), std::move(db) });
        }
        std::sort(ts->knobs[(size_t) k].begin(), ts->knobs[(size_t) k].end(), [](auto& a, auto& b) { return a.first < b.first; });
    }
    out.tone = ts;
    return true;
}

bool build(const juce::File& folder, const juce::String& name, const juce::String& author, const juce::File& outFile,
           juce::String& report, juce::String& error)
{
    // gain captures: "...gain_HHMM..." in the name
    std::vector<std::pair<double, juce::File>> gains;
    for (const auto& f : folder.findChildFiles(juce::File::findFiles, false, "*.nam"))
    {
        const auto n = f.getFileNameWithoutExtension().toLowerCase();
        const int at = n.indexOf("gain_");
        const double knob = at >= 0 ? knobFromText(n.substring(at + 5, at + 9)) : -1.0;
        if (knob < 0.0) { report << "skipped (no gain_HHMM in the name): " << f.getFileName() << "\n"; continue; }
        gains.push_back({ knob, f });
    }
    std::sort(gains.begin(), gains.end(), [](auto& a, auto& b) { return a.first < b.first; });
    if (gains.empty()) { error = "No gain captures found: the .nam files need \"gain_HHMM\" in their names (e.g. G1_gain_0900.nam)."; return false; }

    // loudness (owner 2026-11-08: "-37 dB would be the least"): NAM's own loudness (metadata) must be at least
    // -37 dB. Below 8:00 a quieter capture is left out (too quiet to build on: GAIN fades from silence up to the
    // first capture that passes); from 8:00 up it is a faulty capture ("8 o'clock should already deliver some tone -
    // if not, the capture is likely made incorrectly"). A file without loudness is not judged by it.
    constexpr double kMinLoudnessDb = -37.0;
    auto loudnessOf = [](const juce::File& f, double& db) {
        const auto json = juce::JSON::parse(f);
        if (auto* meta = json.getProperty("metadata", {}).getDynamicObject())
            if (meta->hasProperty("loudness")) { db = (double) meta->getProperty("loudness"); return std::isfinite(db); }
        return false;
    };
    juce::StringArray tooQuiet;
    for (auto it = gains.begin(); it != gains.end();)
    {
        double db = 0.0;
        if (loudnessOf(it->second, db) && db < kMinLoudnessDb)
        {
            const auto text = it->second.getFileName() + " (" + juce::String(db, 1) + " dB, at least " + juce::String(kMinLoudnessDb, 0) + " dB)";
            if (it->first < 1.0 - 1e-6)
            {
                report << "left out, too quiet to build on: " << text << " - GAIN fades from silence instead\n";
                it = gains.erase(it);
                continue;
            }
            tooQuiet.add(it->second.getFileName() + ": it is too quiet - " + juce::String(db, 1) + " dB, at least "
                         + juce::String(kMinLoudnessDb, 0) + " dB from 8:00 up (the amp volume or the recording level too low?)");
        }
        ++it;
    }
    if (gains.empty()) { error = "All gain captures are too quiet (below " + juce::String(kMinLoudnessDb, 0) + " dB)."; return false; }

    // every capture is checked before it goes into the amp (left out with the reason when it is faulty)
    {
        for (size_t i = 1; i < gains.size(); ++i)
            if (std::abs(gains[i].first - gains[i - 1].first) < 1e-6)
            {
                error = "Two captures for the same GAIN position: " + gains[i - 1].second.getFileName() + " and " + gains[i].second.getFileName() + ".";
                return false;
            }
        std::vector<CaptureCheck> caps;
        for (auto& g : gains) caps.push_back({ g.first, g.second });
        checkCaptures(caps, report);
        juce::StringArray faulty = tooQuiet;
        for (auto& c : caps)
            if (c.problem.isNotEmpty()) faulty.add(c.file.getFileName() + ": " + c.problem);
        if (!faulty.isEmpty())
        {
            error = "The amp was NOT built - " + juce::String(faulty.size()) + " faulty capture" + (faulty.size() > 1 ? "s" : "") + ":\n\n"
                  + faulty.joinIntoString("\n") + "\n\nRe-train or re-record " + (faulty.size() > 1 ? "them" : "it") + ", then build again.";
            return false;
        }
        report << "capture check: all " << (int) caps.size() << " captures fine\n";
    }

    // tone sweeps
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    // sweeps whose QUIET part reaches 0 dBFS: the build stops (their tone curve would be wrong). The loud part may clip
    // (owner 2026-11-14): the quiet sweep 20 dB lower is there for exactly that, so it is used instead
    juce::StringArray clipped;
    auto analyse = [&](const juce::File& f, ToneSweep::Response& r) {
        std::unique_ptr<juce::AudioFormatReader> rd(fm.createReaderFor(f));
        if (rd == nullptr) { report << "cannot read: " << f.getFileName() << "\n"; return false; }
        juce::AudioBuffer<float> b(1, (int) rd->lengthInSamples);
        rd->read(&b, 0, b.getNumSamples(), 0, true, false);
        std::vector<double> x((size_t) b.getNumSamples());
        for (int i = 0; i < b.getNumSamples(); ++i) x[(size_t) i] = b.getSample(0, i);
        // the loud sweep (1 s) and its tail end before 13.5 s; the quiet one starts at 14 s (latency up to 0.5 s)
        const size_t split = std::min(x.size(), (size_t) ((ToneSweep::kQuietAt - 0.5) * rd->sampleRate));
        double loudPeak = 0.0, quietPeak = 0.0;
        for (size_t i = 0; i < split; ++i) loudPeak = std::max(loudPeak, std::abs(x[i]));
        for (size_t i = split; i < x.size(); ++i) quietPeak = std::max(quietPeak, std::abs(x[i]));
        if (quietPeak >= 0.999) clipped.add(f.getFileName());
        const bool loudClips = loudPeak >= 0.999;
        std::string e;
        if (!ToneSweep::analyse(x, rd->sampleRate, r, e, loudClips)) { report << f.getFileName() << ": " << e << "\n"; return false; }
        if (loudClips) report << f.getFileName() << ": the loud sweep clips - the quiet one was used\n";
        else if (r.usedQuiet) report << f.getFileName() << ": the loud sweep distorted - the quiet one was used\n";
        return true;
    };
    std::vector<ToneSweep::Response> refs;
    std::map<int, std::vector<std::pair<double, std::vector<double>>>> knobs;
    std::vector<std::pair<int, std::pair<double, juce::File>>> sweeps;
    for (const auto& f : folder.findChildFiles(juce::File::findFiles, false, "*.wav"))
    {
        // REAPER's recorded / rendered names may carry a take number ("T06_mid_0900-001", "T06_mid_0900 (2)")
        auto stem = f.getFileNameWithoutExtension().toLowerCase().trim();
        if (stem.endsWithChar(')') && stem.containsChar('(')) stem = stem.upToLastOccurrenceOf("(", false, false).trim();
        if (stem.lastIndexOfChar('-') > 0 && stem.fromLastOccurrenceOf("-", false, false).containsOnly("0123456789"))
            stem = stem.upToLastOccurrenceOf("-", false, false);
        auto parts = juce::StringArray::fromTokens(stem, "_", "");
        // a channel in front ("CH1_T00_ref_all_noon", owner 2026-11-01; "CH2plus_T00_ref_all_noon" for a channel's
        // voicing switch, 2026-11-30) is ignored
        if (parts.size() > 2 && parts[0].startsWith("ch") && parts[1].startsWith("t") && parts[1].length() > 1
            && parts[1].substring(1).containsOnly("0123456789"))
            parts.remove(0);
        if (parts.size() < 2 || !parts[0].startsWith("t")) continue;
        if (parts.contains("ref"))
        {
            ToneSweep::Response r;
            if (analyse(f, r)) refs.push_back(r);
            continue;
        }
        int k = -1;
        for (int i = 0; i < 3; ++i) if (parts[1] == kKnobNames[i]) k = i;
        const double pos = parts.size() >= 3 ? knobFromText(parts[2]) : -1.0;
        if (k < 0 || pos < 0.0) { report << "skipped (name not as in the recording sheet): " << f.getFileName() << "\n"; continue; }
        sweeps.push_back({ k, { pos, f } });
    }
    auto ts = std::make_shared<ToneStack>();
    const auto& grid = ToneSweep::gridHz();
    if (!sweeps.empty())
    {
        if (refs.empty()) { error = "Tone sweeps found but no all-noon reference (T00_ref_all_noon.wav)."; return false; }
        std::vector<double> ref(grid.size(), 0.0);
        for (auto& r : refs) for (size_t g = 0; g < grid.size(); ++g) ref[g] += r.db[g] / (double) refs.size();
        if (refs.size() >= 2)
        {
            double drift = 0.0;
            for (size_t g = 0; g < grid.size(); ++g)
                if (grid[g] >= 50 && grid[g] <= 12000) drift = std::max(drift, std::abs(refs.front().db[g] - refs.back().db[g]));
            report << "the two all-noon references differ by up to " << juce::String(drift, 2) << " dB"
                   << (drift > 1.0 ? " - something changed during the recordings, check the chain" : " (fine)") << "\n";
        }
        for (auto& s : sweeps)
        {
            ToneSweep::Response r;
            if (!analyse(s.second.second, r)) continue;
            std::vector<double> d(grid.size());
            for (size_t g = 0; g < grid.size(); ++g) d[g] = r.db[g] - ref[g];
            knobs[s.first].push_back({ s.second.first, d });
        }
        for (auto& kv : knobs)
        {
            auto& pts = kv.second;
            pts.push_back({ 5.0, std::vector<double>(grid.size(), 0.0) }); // noon = the reference
            std::sort(pts.begin(), pts.end(), [](auto& a, auto& b) { return a.first < b.first; });
            ts->knobs[(size_t) kv.first] = pts;
            report << kKnobNames[kv.first] << ": " << (int) pts.size() << " positions\n";
        }
    }
    else report << "no tone sweeps: the amp gets a GAIN knob only\n";

    if (!clipped.isEmpty())
    {
        error = "The amp was NOT built - " + juce::String(clipped.size()) + " tone sweep" + (clipped.size() > 1 ? "s clip" : " clips")
              + " (reach 0 dBFS) even in the quiet sweep, so the tone curves would be wrong:\n\n" + clipped.joinIntoString("\n")
              + "\n\nRecord " + (clipped.size() > 1 ? "them" : "it") + " a little quieter, then build again.";
        return false;
    }

    // amp.xml + the captures
    juce::XmlElement xml("AMPSURD_AMP");
    xml.setAttribute("version", 1);
    xml.setAttribute("name", name);
    xml.setAttribute("author", author);
    // recorded down to the bottom (the lowest capture at 8:00 or below, e.g. 7:45: below it the amp is practically
    // silent) -> GAIN starts from silence at 7:00 and fades up to it, like the real amp (owner 2026-11-05). Recordings
    // that start higher (e.g. at 9:00) keep their range: the amp is not silent below them.
    if (!gains.empty() && gains.front().first > 0.01 && gains.front().first <= 1.0 + 1e-6)
    {
        xml.setAttribute("silenceFrom", 0.0);
        report << "GAIN starts from silence at 7:00 and fades up to the lowest capture (" << gains.front().second.getFileName() << ")\n";
    }
    auto* gridXml = xml.createNewChildElement("GRID");
    gridXml->setAttribute("hz", joinDb(grid));
    juce::ZipFile::Builder zip;
    for (auto& g : gains)
    {
        auto* e = xml.createNewChildElement("GAIN");
        e->setAttribute("knob", g.first);
        e->setAttribute("file", g.second.getFileName());
        zip.addFile(g.second, 9, g.second.getFileName());
        report << "GAIN " << juce::String(g.first, 2) << ": " << g.second.getFileName() << "\n";
    }
    for (int k = 0; k < 3; ++k)
    {
        if (ts->knobs[(size_t) k].empty()) continue;
        auto* t = xml.createNewChildElement("TONE");
        t->setAttribute("knob", kKnobNames[k]);
        for (auto& p : ts->knobs[(size_t) k])
        {
            auto* at = t->createNewChildElement("AT");
            at->setAttribute("pos", p.first);
            at->setAttribute("db", joinDb(p.second));
        }
    }
    const auto text = xml.toString();
    zip.addEntry(new juce::MemoryInputStream(text.toRawUTF8(), text.getNumBytesAsUTF8(), true), 9, "amp.xml", juce::Time::getCurrentTime());
    outFile.getParentDirectory().createDirectory();
    juce::TemporaryFile tmp(outFile);
    {
        juce::FileOutputStream os(tmp.getFile());
        if (!os.openedOk() || !zip.writeToStream(os, nullptr)) { error = "Could not write " + outFile.getFullPathName(); return false; }
    }
    if (!tmp.overwriteTargetFileWithTemporary()) { error = "Could not write " + outFile.getFullPathName(); return false; }
    return true;
}
} // namespace ampsurd::amp
