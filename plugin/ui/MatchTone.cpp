#include "MatchTone.h"

#include "../AmpProfileFile.h"
#include "../SafeFile.h"
#include "ampsurd/CaptureAnalyzer.h"
#include "ampsurd/Resampler.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <optional>
#include <set>
#include <thread>

namespace ampsurd::ui
{
namespace m = ampsurd::match;

namespace
{
constexpr double kListenSeconds = 12.0;
constexpr double kGuideStepSeconds = 12.0;
const char* const kGuide[] {
    "Let each open string ring, from the low E to the high E.",
    "Chords, softly.",
    "Chords, hard.",
    "Palm-muted riffs.",
    "Single notes up the neck, as in a solo.",
    "Play as you normally do.",
};
constexpr int kGuideSteps = (int) (sizeof(kGuide) / sizeof(kGuide[0]));

juce::PropertiesFile::Options settingsOptions()
{
    juce::PropertiesFile::Options o;
    o.applicationName = "AMPSURD";
    o.filenameSuffix = ".settings";
    o.osxLibrarySubFolder = "Application Support";
    return o;
}

juce::File ampsurdFolder() { return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("AMPSURD"); }

double activeRmsDbOf(const std::vector<float>& x, double rate)
{
    std::vector<double> d(x.begin(), x.end());
    return m::activeRmsDb(d, rate);
}

// the busiest stretch of `len` samples in [lo, hi) (0.5 s steps)
size_t busiest(const std::vector<double>& x, size_t lo, size_t hi, size_t len, double rate)
{
    if (hi <= lo + len) return lo;
    const size_t step = (size_t) (0.5 * rate), block = (size_t) std::max(1.0, 0.02 * rate);
    double peak = 0.0;
    std::vector<double> e;
    for (size_t i = 0; i + block <= x.size(); i += block)
    {
        double s = 0.0;
        for (size_t k = 0; k < block; ++k) s += x[i + k] * x[i + k];
        e.push_back(s);
        peak = std::max(peak, s);
    }
    size_t best = lo;
    int bestN = -1;
    for (size_t s = lo; s + len <= hi; s += step)
    {
        int n = 0;
        for (size_t b = s / block; b < (s + len) / block && b < e.size(); ++b) n += e[b] > peak * 1e-4 ? 1 : 0;
        if (n > bestN) { bestN = n; best = s; }
    }
    return best;
}

// a slice at -20 dBFS RMS of its playing (listening: the reference and the result equally loud)
std::shared_ptr<const std::vector<float>> levelled(std::vector<float> x, double rate)
{
    const double db = activeRmsDbOf(x, rate);
    if (db > -150.0)
    {
        const float g = (float) std::pow(10.0, (-20.0 - db) / 20.0);
        for (auto& v : x) v = juce::jlimit(-1.0f, 1.0f, v * g);
    }
    return std::make_shared<const std::vector<float>>(std::move(x));
}

// overlap-add FFT convolution (offline)
std::vector<double> convolve(const std::vector<double>& x, const std::vector<double>& h)
{
    if (h.empty()) return x;
    int n = 1;
    while (n < (int) h.size() * 4) n <<= 1;
    const int block = n - (int) h.size() + 1;
    std::vector<std::complex<double>> H((size_t) n, { 0.0, 0.0 });
    for (size_t i = 0; i < h.size(); ++i) H[i] = { h[i], 0.0 };
    CaptureAnalyzer::fft(H, false);
    std::vector<double> y(x.size() + h.size(), 0.0);
    std::vector<std::complex<double>> buf((size_t) n);
    for (size_t s = 0; s < x.size(); s += (size_t) block)
    {
        std::fill(buf.begin(), buf.end(), std::complex<double> { 0.0, 0.0 });
        for (int i = 0; i < block && s + (size_t) i < x.size(); ++i) buf[(size_t) i] = { x[s + (size_t) i], 0.0 };
        CaptureAnalyzer::fft(buf, false);
        for (int i = 0; i < n; ++i) buf[(size_t) i] *= H[(size_t) i];
        CaptureAnalyzer::fft(buf, true);
        for (int i = 0; i < n && s + (size_t) i < y.size(); ++i) y[s + (size_t) i] += buf[(size_t) i].real() / n;
    }
    y.resize(x.size());
    return y;
}
} // namespace

// =============================================================================================
// guitar profiles
// =============================================================================================
namespace guitars
{
juce::File folder() { return ampsurdFolder().getChildFile("Guitars"); }

std::vector<GuitarProfile> list()
{
    std::vector<GuitarProfile> out;
    for (const auto& f : folder().findChildFiles(juce::File::findFiles, false, "*.ampsurdguitar"))
    {
        const auto xml = juce::parseXML(f);
        if (xml == nullptr || !xml->hasTagName("AMPSURD_GUITAR")) continue;
        GuitarProfile g;
        g.name = xml->getStringAttribute("name", f.getFileNameWithoutExtension());
        g.info = f;
        g.wav = f.withFileExtension(".wav");
        g.rmsDb = xml->getDoubleAttribute("rmsDb", -200.0);
        g.created = juce::Time(xml->getStringAttribute("created").getLargeIntValue());
        if (g.wav.existsAsFile()) out.push_back(g);
    }
    std::sort(out.begin(), out.end(), [](const GuitarProfile& a, const GuitarProfile& b) { return a.name.compareNatural(b.name) < 0; });
    return out;
}

bool save(const juce::String& nameIn, const std::vector<float>& mono, double rate, juce::String& error, GuitarProfile* out)
{
    const auto name = juce::File::createLegalFileName(nameIn.trim());
    if (name.isEmpty()) { error = "Give the guitar a name first."; return false; }
    if (mono.size() < (size_t) (rate * 20.0)) { error = "The recording is shorter than 20 seconds - record the whole guide."; return false; }
    const double rms = activeRmsDbOf(mono, rate);
    if (rms < -60.0) { error = "Almost nothing came in - is the guitar on the input AMPSURD uses (settings menu)?"; return false; }
    files::createDirectoryLong(folder());
    const auto wav = folder().getChildFile(name + ".wav");
    {
        wav.deleteFile();
        std::unique_ptr<juce::OutputStream> os(wav.createOutputStream().release());
        juce::WavAudioFormat fmt;
        std::unique_ptr<juce::AudioFormatWriter> w;
        if (os != nullptr)
            w = fmt.createWriterFor(os, juce::AudioFormatWriterOptions {}.withSampleRate(rate).withNumChannels(1).withBitsPerSample(24));
        if (w == nullptr) { error = "The recording could not be written to " + wav.getFullPathName(); return false; }
        const float* ch[1] = { mono.data() };
        if (!w->writeFromFloatArrays(ch, 1, (int) mono.size())) { error = "Writing the recording failed (is the disk full?)."; return false; }
    }
    juce::XmlElement xml("AMPSURD_GUITAR");
    xml.setAttribute("version", 1);
    xml.setAttribute("name", nameIn.trim());
    xml.setAttribute("rmsDb", rms);
    xml.setAttribute("rate", rate);
    xml.setAttribute("created", juce::String(juce::Time::getCurrentTime().toMilliseconds()));
    const auto info = wav.withFileExtension(".ampsurdguitar");
    if (!files::writeXmlSafely(info, xml, error, "the guitar profile")) return false;
    if (out != nullptr) *out = { nameIn.trim(), wav, info, rms, juce::Time::getCurrentTime() };
    return true;
}

bool remove(const GuitarProfile& g) { return g.info.deleteFile() && (g.wav.deleteFile() || !g.wav.existsAsFile()); }
} // namespace guitars

// =============================================================================================
// matching helpers
// =============================================================================================
namespace matchtone
{
std::vector<double> readMono(const juce::File& f, double rate, juce::String& error, double maxSeconds)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r(fm.createReaderFor(f));
    if (r == nullptr) { error = f.getFileName() + " cannot be read (WAV, AIFF, FLAC, MP3, OGG)."; return {}; }
    const auto total = std::min<juce::int64>(r->lengthInSamples, (juce::int64) (maxSeconds * r->sampleRate));
    if (total <= 0) { error = f.getFileName() + " is empty."; return {}; }
    ampsurd::StreamResampler rs(r->sampleRate, rate, 1);
    std::vector<std::vector<float>> out(1);
    const int chunk = 65536;
    juce::AudioBuffer<float> b((int) std::max<unsigned>(1, r->numChannels), chunk);
    for (juce::int64 pos = 0; pos < total; pos += chunk)
    {
        const int n = (int) std::min<juce::int64>(chunk, total - pos);
        r->read(&b, 0, n, pos, true, true);
        std::vector<float> mono((size_t) n, 0.0f);
        for (int c = 0; c < b.getNumChannels(); ++c)
            for (int i = 0; i < n; ++i) mono[(size_t) i] += b.getSample(c, i) / (float) b.getNumChannels();
        const float* p[1] = { mono.data() };
        rs.process(p, n, out);
    }
    rs.finish(out);
    return std::vector<double>(out[0].begin(), out[0].end());
}

std::vector<m::Candidate> findCandidates(const juce::StringArray& folders, int limit, juce::StringArray* problems)
{
    std::vector<m::Candidate> out;
    std::set<juce::String> seen;
    for (const auto& path : folders)
    {
        const juce::File dir(path);
        if (!dir.isDirectory()) continue;
        for (const auto& entry : juce::RangedDirectoryIterator(dir, true, "*.nam;*.ampsurdamp", juce::File::findFiles))
        {
            if ((int) out.size() >= limit) return out;
            const auto f = entry.getFile();
            if (f.isAChildOf(guitars::folder())) continue;
            if (!seen.insert(f.getFullPathName()).second) continue;
            if (f.hasFileExtension(".ampsurdamp"))
            {
                ampsurd::amp::Profile prof;
                juce::String err;
                if (!ampsurd::amp::read(f, prof, err)) { if (problems) problems->add(f.getFileName() + ": " + err); continue; }
                for (const auto& st : prof.steps)
                    out.push_back({ st.nam.getFullPathName().toStdString(),
                                    (prof.name + " (GAIN " + juce::String(st.knob, 1) + ")").toStdString(), f.getFullPathName().toStdString(), st.knob });
            }
            else
                out.push_back({ f.getFullPathName().toStdString(), f.getFileNameWithoutExtension().toStdString(), "", -1.0 });
        }
    }
    return out;
}

std::unique_ptr<juce::XmlElement> toneFor(const m::Result& r, double inputParamDb, const juce::String& name)
{
    auto xml = std::make_unique<juce::XmlElement>("AMPSURD_TONE");
    xml->setAttribute("version", 1);
    xml->setAttribute("name", name);
    xml->setAttribute("capture", juce::String(r.candidate.ampFile.empty() ? r.candidate.file : r.candidate.ampFile));
    xml->setAttribute("ir", r.withIr ? juce::String(CabIrModel::toRef(CabIrModel::onDefaultMap(r.ir))) : juce::String());
    for (int k = 0; k < AmpsurdProcessor::kNumPedals; ++k) xml->setAttribute("pedal" + juce::String(k + 1), juce::String());
    auto param = [&](const juce::String& id, double v) {
        auto* e = xml->createNewChildElement("PARAM");
        e->setAttribute("id", id);
        e->setAttribute("value", v);
    };
    // the INPUT that gives the amp the DI's level: the match's gain minus the master INPUT (the calibration is
    // applied by AMPSURD in both)
    param("drive", juce::jlimit(-24.0, 24.0, r.driveDb - inputParamDb));
    param("level", 0.0);
    param("eco", 0.0);
    param("eqOn", 0.0);
    param("irOn", 1.0);
    param("irAttack", 0.0);
    param("ir_eqOn", 1.0);
    param("ir_bands", (double) ParametricEq::kNumBands);
    param("ir_eqOut", 0.0);
    for (int b = 0; b < ParametricEq::kNumBands; ++b)
    {
        const auto& band = r.eq.bands[(size_t) b];
        param("ir_b" + juce::String(b + 1) + "_freq", band.freqHz);
        param("ir_b" + juce::String(b + 1) + "_gain", band.gainDb);
        param("ir_b" + juce::String(b + 1) + "_q", band.q);
    }
    if (r.candidate.knob >= 0.0)
    {
        param("ampGain", r.candidate.knob);
        for (const char* k : { "ampBass", "ampMid", "ampTreble" }) param(k, 5.0);
    }
    return xml;
}

std::vector<float> renderChain(const m::Result& r, const std::vector<double>& di, size_t from, size_t len, double rate, double trimDb,
                               juce::String& error)
{
    auto loaded = CaptureModel::load(r.candidate.file, rate, 512, false);
    if (!loaded.model) { error = juce::String(loaded.error); return {}; }
    auto& model = *loaded.model;
    const double g = std::pow(10.0, (r.driveDb + trimDb) / 20.0);
    const size_t pre = std::min(from, (size_t) (0.3 * rate));
    const size_t start = from - pre, total = pre + len + (size_t) model.getLatencySamples();
    std::vector<double> in(512), out(512), y;
    y.reserve(total);
    for (size_t i = 0; i < total; i += 512)
    {
        const int n = (int) std::min<size_t>(512, total - i);
        for (int k = 0; k < n; ++k) in[(size_t) k] = start + i + (size_t) k < di.size() ? di[start + i + (size_t) k] * g : 0.0;
        model.process(in.data(), out.data(), n, true);
        for (int k = 0; k < n; ++k) y.push_back(std::isfinite(out[(size_t) k]) ? out[(size_t) k] : 0.0);
    }
    if (r.withIr) y = convolve(y, CabIrModel::make(r.ir, rate));
    {
        ParametricEq eq;
        eq.prepare(rate);
        eq.setBands(r.eq.bands);
        std::vector<double> warm(4800, 0.0);
        for (int i = 0; i < 20; ++i) eq.process(warm.data(), (int) warm.size()); // at its bands
        eq.process(y.data(), (int) y.size());
    }
    const size_t skip = std::min(y.size(), pre + (size_t) model.getLatencySamples());
    std::vector<float> res;
    res.reserve(len);
    for (size_t i = skip; i < y.size() && res.size() < len; ++i) res.push_back((float) y[i]);
    return res;
}
} // namespace matchtone

// =============================================================================================
// the search (worker thread)
// =============================================================================================
struct MatchToneView::Job
{
    std::thread thread;
    std::atomic<bool> cancel { false }, done { false };
    std::atomic<double> progress { 0.0 };
    std::mutex lock;
    juce::String text, error;
    std::shared_ptr<Found> result;
    ~Job()
    {
        cancel = true;
        if (thread.joinable()) thread.join();
    }
};

MatchToneView::MatchToneView(AmpsurdProcessor& p) : proc(p)
{
    for (auto* b : { &matchTab, &guitarsTab })
    {
        addAndMakeVisible(*b);
        b->setClickingTogglesState(false);
    }
    matchTab.onClick = [this] { setTab(0); };
    guitarsTab.onClick = [this] { setTab(1); };
    for (auto* b : { &refButton, &diButton, &recordDiButton, &modeSame, &modeOther, &modeNone, &addFolderButton, &resetFoldersButton, &irButton,
                     &findButton, &listenRefButton, &listenResButton, &stopListenButton, &applyButton, &saveToneButton, &recordGuitarButton,
                     &stopGuitarButton, &deleteGuitarButton })
        addChildComponent(*b);
    addChildComponent(guitarBox);
    addChildComponent(slotBox);
    addChildComponent(guitarName);

    refButton.setTooltip("The finished guitar sound you want: a WAV / FLAC / MP3 of just the guitar (an isolated track), little reverb or delay");
    diButton.setTooltip("The dry guitar (DI) - for SAME TAKE the DI of exactly that recording, otherwise your own playing of the part");
    recordDiButton.setTooltip("Record yourself playing the same part now (the guitar on AMPSURD's input) - press again to stop");
    modeSame.setTooltip("The most exact: the reference and its own DI (a collaborator's DI + final sound, a multitrack with a DI track)");
    modeOther.setTooltip("You play the same part yourself (a file or RECORD MY DI): the sound is compared, not the timing");
    modeNone.setTooltip("Only the reference: your guitar profile (MY GUITARS) is played through the captures - the least exact");
    guitarBox.setTooltip("Your guitar (MY GUITARS): SAME TAKE then fits the result to your guitar instead of the DI's guitar");
    irButton.setTooltip("Also try the AMPSURD IRs (speaker, mic and position) - for captures of an amp without a cabinet");
    findButton.setTooltip("Plays the DI through every capture in the folders at several INPUT settings and compares it with the reference");
    listenRefButton.setTooltip("Listen to the reference (12 s, as loud as the result); AMPSURD's own sound is muted meanwhile");
    listenResButton.setTooltip("Listen to the DI through the chosen result - switch between the two to compare the same notes");
    applyButton.setTooltip("Loads the chosen result into this slot: capture, INPUT, IR, IR EQ (the amp's EQ off, no pedals) - one undo step");
    saveToneButton.setTooltip("Saves the chosen result as an AMPSURD tone (.ampsurdtone)");
    recordGuitarButton.setTooltip("About 1 1/2 minutes: AMPSURD shows what to play. Use the pickup and volume you play with.");
    deleteGuitarButton.setTooltip("Deletes the selected guitar profile");

    for (auto* b : { &modeSame, &modeOther, &modeNone })
        b->setRadioGroupId(4711);
    modeSame.onClick = [this] { mode = 0; refreshLabels(); };
    modeOther.onClick = [this] { mode = 1; refreshLabels(); };
    modeNone.onClick = [this] { mode = 2; refreshLabels(); };
    refButton.onClick = [this] { chooseFile(true); };
    diButton.onClick = [this] { chooseFile(false); };
    recordDiButton.onClick = [this] { recording && !recordingProfile ? stopRecording(true) : startRecording(false); };
    addFolderButton.onClick = [this] { addFolder(); };
    resetFoldersButton.onClick = [this] { folders = { ampsurdFolder().getFullPathName() }; saveSettings(); refreshLabels(); };
    irButton.onClick = [this] { tryIrs = !tryIrs; saveSettings(); refreshLabels(); };
    findButton.onClick = [this] { worker != nullptr ? cancelSearch() : startSearch(); };
    listenRefButton.onClick = [this] { listen(true); };
    listenResButton.onClick = [this] { listen(false); };
    stopListenButton.onClick = [this] { proc.playPreview(nullptr); listening = 0; refreshLabels(); };
    applyButton.onClick = [this] { apply(); };
    saveToneButton.onClick = [this] { saveAsTone(); };
    recordGuitarButton.onClick = [this] { startRecording(true); };
    stopGuitarButton.onClick = [this] { stopRecording(guideStep >= kGuideSteps - 1); };
    deleteGuitarButton.onClick = [this] {
        if (selectedGuitar < 0 || selectedGuitar >= (int) profiles.size()) return;
        const auto g = profiles[(size_t) selectedGuitar];
        juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::QuestionIcon, "Delete guitar", "Delete \"" + g.name + "\"?", "DELETE", "CANCEL", this,
                                           juce::ModalCallbackFunction::create([this, g](int ok) {
                                               if (ok != 1) return;
                                               guitars::remove(g);
                                               selectedGuitar = -1;
                                               refreshGuitars();
                                           }));
    };
    for (int s = 0; s < AmpsurdProcessor::kNumSlots; ++s) slotBox.addItem("SLOT " + juce::String(s + 1), s + 1);
    slotBox.setSelectedId(1, juce::dontSendNotification);
    guitarBox.onChange = [this] { saveSettings(); refreshLabels(); };
    guitarName.setTextToShowWhenEmpty("Name, e.g. \"Strat - bridge\"", colours::textFaint);
    guitarName.setFont(Fonts::get().regular(14.0f));

    loadSettings();
    refreshGuitars();
    setTab(0);
    startTimerHz(15);
}

MatchToneView::~MatchToneView()
{
    stopAll();
    worker.reset();
}

void MatchToneView::stopAll()
{
    if (recording) stopRecording(false);
    proc.playPreview(nullptr);
    listening = 0;
    if (worker != nullptr) worker->cancel = true;
}

void MatchToneView::loadSettings()
{
    juce::PropertiesFile pf(settingsOptions());
    folders = juce::StringArray::fromLines(pf.getValue("matchFolders", ampsurdFolder().getFullPathName()));
    folders.removeEmptyStrings();
    if (folders.isEmpty()) folders.add(ampsurdFolder().getFullPathName());
    tryIrs = pf.getBoolValue("matchIrs", true);
    mode = juce::jlimit(0, 2, pf.getIntValue("matchMode", 0));
}

void MatchToneView::saveSettings()
{
    juce::PropertiesFile pf(settingsOptions());
    pf.setValue("matchFolders", folders.joinIntoString("\n"));
    pf.setValue("matchIrs", tryIrs);
    pf.setValue("matchMode", mode);
    pf.setValue("matchGuitar", guitarBox.getText());
    pf.saveIfNeeded();
}

void MatchToneView::setTab(int t)
{
    tab = t;
    matchTab.setToggleState(t == 0, juce::dontSendNotification);
    guitarsTab.setToggleState(t == 1, juce::dontSendNotification);
    for (juce::Component* c : std::initializer_list<juce::Component*> { &refButton, &diButton, &recordDiButton, &modeSame, &modeOther, &modeNone, &guitarBox,
                                                                        &addFolderButton, &resetFoldersButton, &irButton, &findButton, &listenRefButton,
                                                                        &listenResButton, &stopListenButton, &slotBox, &applyButton, &saveToneButton })
        c->setVisible(t == 0);
    for (juce::Component* c : std::initializer_list<juce::Component*> { &guitarName, &recordGuitarButton, &stopGuitarButton, &deleteGuitarButton })
        c->setVisible(t == 1);
    refreshLabels();
    resized();
    repaint();
}

void MatchToneView::refreshGuitars()
{
    profiles = guitars::list();
    juce::PropertiesFile pf(settingsOptions());
    const auto want = guitarBox.getNumItems() > 0 ? guitarBox.getText() : pf.getValue("matchGuitar");
    guitarBox.clear(juce::dontSendNotification);
    guitarBox.addItem("No guitar profile", 1);
    for (size_t i = 0; i < profiles.size(); ++i) guitarBox.addItem(profiles[i].name, (int) i + 2);
    guitarBox.setSelectedId(1, juce::dontSendNotification);
    for (size_t i = 0; i < profiles.size(); ++i)
        if (profiles[i].name == want) guitarBox.setSelectedId((int) i + 2, juce::dontSendNotification);
    refreshLabels();
    repaint();
}

void MatchToneView::refreshLabels()
{
    modeSame.setToggleState(mode == 0, juce::dontSendNotification);
    modeOther.setToggleState(mode == 1, juce::dontSendNotification);
    modeNone.setToggleState(mode == 2, juce::dontSendNotification);
    diButton.setEnabled(mode != 2);
    recordDiButton.setEnabled(mode == 1);
    recordDiButton.setButtonText(recording && !recordingProfile ? "STOP RECORDING" : "RECORD MY DI");
    irButton.setToggleState(tryIrs, juce::dontSendNotification);
    findButton.setButtonText(worker != nullptr ? "CANCEL" : "FIND MATCH");
    const bool haveResult = found != nullptr && !found->report.results.empty();
    for (auto* b : { &listenRefButton, &listenResButton, &applyButton, &saveToneButton }) b->setEnabled(haveResult);
    slotBox.setEnabled(haveResult);
    stopListenButton.setEnabled(listening != 0);
    listenRefButton.setToggleState(listening == 1, juce::dontSendNotification);
    listenResButton.setToggleState(listening == 2, juce::dontSendNotification);
    recordGuitarButton.setEnabled(!recording);
    stopGuitarButton.setEnabled(recording && recordingProfile);
    deleteGuitarButton.setEnabled(!recording && selectedGuitar >= 0 && selectedGuitar < (int) profiles.size());
    repaint();
}

void MatchToneView::chooseFile(bool reference)
{
    chooser = std::make_unique<juce::FileChooser>(reference ? "The reference (the guitar sound you want)" : "The DI (the dry guitar)",
                                                  reference ? refFile : diFile, "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this, reference](const juce::FileChooser& fc) {
        const auto f = fc.getResult();
        if (f == juce::File()) return;
        (reference ? refFile : diFile) = f;
        if (!reference) recordedDi.clear(); // a file instead of the recording
        refreshLabels();
    });
}

void MatchToneView::addFolder()
{
    chooser = std::make_unique<juce::FileChooser>("A folder with captures (.nam / AMPSURD amps); its sub-folders are searched too", ampsurdFolder());
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this](const juce::FileChooser& fc) {
        const auto f = fc.getResult();
        if (f == juce::File() || !f.isDirectory()) return;
        folders.addIfNotAlreadyThere(f.getFullPathName());
        saveSettings();
        refreshLabels();
    });
}

void MatchToneView::startRecording(bool forProfile)
{
    if (recording) return;
    if (forProfile && guitarName.getText().trim().isEmpty())
    {
        status = "Give the guitar a name first (e.g. \"Strat - bridge\").";
        repaint();
        return;
    }
    proc.playPreview(nullptr);
    listening = 0;
    recorded.clear();
    recordRate = proc.getSampleRate() > 0.0 ? proc.getSampleRate() : 48000.0;
    recordStartMs = juce::Time::getMillisecondCounterHiRes();
    recording = true;
    recordingProfile = forProfile;
    guideStep = forProfile ? 0 : -1;
    recordPeak = 0.0f;
    proc.setDiTap(true);
    status = forProfile ? "Recording " + guitarName.getText().trim() + " - follow the steps." : "Recording your DI - play the part, then STOP RECORDING.";
    refreshLabels();
}

void MatchToneView::stopRecording(bool keep)
{
    if (!recording) return;
    // what is still in the queue
    std::vector<float> buf(1 << 16);
    for (int n; (n = proc.readDiTap(buf.data(), (int) buf.size())) > 0;) recorded.insert(recorded.end(), buf.begin(), buf.begin() + n);
    proc.setDiTap(false);
    recording = false;
    const bool profile = recordingProfile;
    recordingProfile = false;
    guideStep = -1;
    if (!keep) { status = profile ? "Recording stopped - nothing saved." : "Recording stopped."; recorded.clear(); refreshLabels(); return; }
    if (profile)
    {
        juce::String err;
        GuitarProfile g;
        if (guitars::save(guitarName.getText(), recorded, recordRate, err, &g))
        {
            status = "Saved " + g.name + " (" + juce::String(recorded.size() / recordRate, 0) + " s). It can now be chosen in MATCH.";
            guitarName.clear();
            refreshGuitars();
            for (int i = 0; i < guitarBox.getNumItems(); ++i)
                if (guitarBox.getItemText(i) == g.name) guitarBox.setSelectedItemIndex(i, juce::sendNotification);
        }
        else
            status = err;
    }
    else
    {
        if (recorded.size() < (size_t) (recordRate * 4.0)) status = "Too short - play the part for at least a few seconds.";
        else
        {
            recordedDi = recorded;
            diFile = juce::File();
            status = "Your DI: " + juce::String(recordedDi.size() / recordRate, 1) + " s recorded.";
        }
    }
    recorded.clear();
    refreshLabels();
}

int MatchToneView::resultCount() const { return found != nullptr ? (int) found->report.results.size() : 0; }

juce::String MatchToneView::describe(const m::Result& r) const
{
    const double drive = juce::jlimit(-24.0, 24.0, r.driveDb - proc.getMasterInputDb());
    return juce::String(r.candidate.name) + "   INPUT " + (drive >= 0 ? "+" : "") + juce::String(drive, 1) + " dB   "
           + (r.withIr ? "AMPSURD " + juce::String(CabIrModel::describe(r.ir)) : juce::String("no IR (the capture's own cabinet)"));
}

juce::String MatchToneView::resultText(int i) const
{
    if (found == nullptr || i < 0 || i >= resultCount()) return {};
    const auto& list = found->forMyGuitar.empty() ? found->report.results : found->forMyGuitar;
    return describe(list[(size_t) i]) + "   " + juce::String(m::closeness(list[(size_t) i].score)) + " % close";
}

void MatchToneView::startSearch()
{
    if (worker != nullptr || recording) return;
    if (!refFile.existsAsFile()) { status = "Choose the REFERENCE first (the guitar sound you want)."; repaint(); return; }
    const int g = guitarBox.getSelectedId() - 2;
    const GuitarProfile* profile = g >= 0 && g < (int) profiles.size() ? &profiles[(size_t) g] : nullptr;
    if (mode == 0 && !diFile.existsAsFile()) { status = "Choose the DI of the same take (DI FILE...)."; repaint(); return; }
    if (mode == 1 && !diFile.existsAsFile() && recordedDi.empty()) { status = "Choose a DI FILE or RECORD MY DI."; repaint(); return; }
    if (mode == 2 && profile == nullptr) { status = "Choose your guitar (or record one in MY GUITARS)."; repaint(); return; }
    proc.playPreview(nullptr);
    listening = 0;
    found.reset();
    refPreview.reset();
    resultPreview.clear();
    selected = 0;
    progress = 0.0;
    worker = std::make_unique<Job>();
    auto* job = worker.get();
    const double rate = proc.getSampleRate() > 0.0 ? proc.getSampleRate() : 48000.0;
    const auto ref = refFile, di = diFile;
    const auto myDi = recordedDi;
    const int md = mode;
    const auto dirs = folders;
    const bool irs = tryIrs;
    const auto prof = profile != nullptr ? std::optional<GuitarProfile>(*profile) : std::nullopt;
    auto& p = proc;
    status = {};
    job->thread = std::thread([job, rate, ref, di, myDi, md, dirs, irs, prof, &p] {
        auto res = std::make_shared<Found>();
        res->rate = rate;
        auto fail = [job](const juce::String& e) {
            std::lock_guard<std::mutex> l(job->lock);
            job->error = e;
            job->done = true;
        };
        auto say = [job](const juce::String& t) { std::lock_guard<std::mutex> l(job->lock); job->text = t; };
        say("Reading the reference...");
        juce::String err;
        res->ref = matchtone::readMono(ref, rate, err);
        if (res->ref.empty()) return fail(err);
        say("Reading the DI...");
        std::vector<double> profDi;
        if (prof.has_value())
        {
            profDi = matchtone::readMono(prof->wav, rate, err);
            if (profDi.empty()) return fail("Your guitar's recording: " + err);
        }
        if (md == 2) res->di = profDi;
        else if (di.existsAsFile()) res->di = matchtone::readMono(di, rate, err);
        else res->di.assign(myDi.begin(), myDi.end()); // (recorded at the session rate)
        if (res->di.empty()) return fail(err.isNotEmpty() ? err : juce::String("The DI is empty."));
        say("Looking for captures...");
        juce::StringArray problems;
        const auto cands = matchtone::findCandidates(dirs, 3000, &problems);
        if (cands.empty()) return fail("No captures (.nam / AMPSURD amps) in the chosen folders.");
        m::Options o;
        o.sampleRate = rate;
        o.mode = md == 0 ? m::Mode::sameTake : m::Mode::otherTake;
        o.tryIrs = irs;
        o.trimDb = [&p](const CaptureInfo& info) { return p.calibrationTrimFor(info); };
        o.progress = [job](double v, const std::string& what) {
            job->progress = v;
            {
                std::lock_guard<std::mutex> l(job->lock);
                job->text = "Trying " + juce::String(what);
            }
            return !job->cancel.load();
        };
        say("Trying " + juce::String((int) cands.size()) + " captures...");
        res->report = m::run(res->di, res->ref, cands, o);
        if (res->report.cancelled) return fail("Stopped.");
        if (!res->report.error.empty()) return fail(juce::String(res->report.error));
        // for my guitar (same take): the chain fitted again with the guitar's own recording
        if (md == 0 && prof.has_value())
        {
            say("Fitting it to " + prof->name + "...");
            for (const auto& r : res->report.results)
            {
                auto r2 = r;
                std::string e;
                if (!m::refit(r2, profDi, res->report.diRmsDb - prof->rmsDb, res->ref, o, e)) r2 = r;
                res->forMyGuitar.push_back(r2);
            }
            res->guitar = prof->name;
        }
        // what is listened to: the same notes of the DI and the reference (same take), else the busiest parts
        const size_t len = std::min(res->di.size(), (size_t) (kListenSeconds * rate));
        if (md == 0)
        {
            const long lag = res->report.alignment.lag;
            const size_t lo = (size_t) std::max(0L, -lag), hi = (size_t) std::clamp((long) res->ref.size() - lag, 0L, (long) res->di.size());
            res->listenLen = std::min(len, hi > lo ? hi - lo : 0);
            res->listenFrom = busiest(res->di, lo, hi, res->listenLen, rate);
            res->refFrom = (size_t) ((long) res->listenFrom + lag);
        }
        else
        {
            res->listenLen = len;
            res->listenFrom = busiest(res->di, 0, res->di.size(), len, rate);
            res->refFrom = busiest(res->ref, 0, res->ref.size(), std::min(len, res->ref.size()), rate);
        }
        std::lock_guard<std::mutex> l(job->lock);
        job->result = res;
        job->done = true;
    });
    refreshLabels();
}

void MatchToneView::cancelSearch()
{
    if (worker != nullptr) worker->cancel = true;
}

bool MatchToneView::apply()
{
    if (found == nullptr || found->report.results.empty()) return false;
    const auto& list = found->forMyGuitar.empty() ? found->report.results : found->forMyGuitar;
    const auto& r = list[(size_t) juce::jlimit(0, (int) list.size() - 1, selected)];
    const int slot = juce::jlimit(0, AmpsurdProcessor::kNumSlots - 1, slotBox.getSelectedId() - 1);
    const auto xml = matchtone::toneFor(r, proc.getMasterInputDb(), juce::String(r.candidate.name) + " - matched");
    const auto f = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("AMPSURD_matched_tone.ampsurdtone");
    juce::String err;
    if (!files::writeXmlSafely(f, *xml, err, "the matched tone") || !proc.loadTone(slot, f, err))
    {
        status = "Could not apply it: " + err;
        repaint();
        return false;
    }
    proc.playPreview(nullptr);
    listening = 0;
    const double drive = r.driveDb - proc.getMasterInputDb();
    status = "Loaded into slot " + juce::String(slot + 1) + " - play to hear it (Ctrl+Z undoes it)."
             + (std::abs(drive) > 24.0 ? " Its INPUT would be " + juce::String(drive, 1) + " dB: limited to +-24 dB, check the master INPUT." : juce::String());
    refreshLabels();
    return true;
}

void MatchToneView::saveAsTone()
{
    if (found == nullptr || found->report.results.empty()) return;
    const auto& list = found->forMyGuitar.empty() ? found->report.results : found->forMyGuitar;
    const auto r = list[(size_t) juce::jlimit(0, (int) list.size() - 1, selected)];
    AmpsurdProcessor::getToneFolder().createDirectory();
    const auto start = AmpsurdProcessor::getToneFolder().getChildFile(juce::File::createLegalFileName(juce::String(r.candidate.name) + " - matched") + ".ampsurdtone");
    chooser = std::make_unique<juce::FileChooser>("Save the matched sound as a tone", start, "*.ampsurdtone");
    const double input = proc.getMasterInputDb();
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                         [this, r, input](const juce::FileChooser& fc) {
                             auto f = fc.getResult();
                             if (f == juce::File()) return;
                             if (!f.hasFileExtension(".ampsurdtone")) f = f.withFileExtension(".ampsurdtone");
                             juce::String err;
                             const auto xml = matchtone::toneFor(r, input, f.getFileNameWithoutExtension());
                             status = files::writeXmlSafely(f, *xml, err, "the tone") ? "Saved " + f.getFileName() : err;
                             repaint();
                         });
}

void MatchToneView::listen(bool reference)
{
    if (found == nullptr || found->report.results.empty()) return;
    // the other one at the same moment (A / B of the same notes)
    const size_t pos = listening != 0 && proc.isPreviewPlaying() ? proc.getPreviewPosition() : 0;
    if (reference)
    {
        if (refPreview == nullptr)
        {
            const auto& ref = found->ref;
            std::vector<float> x;
            for (size_t i = found->refFrom; i < ref.size() && x.size() < found->listenLen; ++i) x.push_back((float) ref[i]);
            refPreview = levelled(std::move(x), found->rate);
        }
        proc.playPreview(refPreview, std::min(pos, refPreview->size()));
        listening = 1;
    }
    else
    {
        auto it = resultPreview.find(selected);
        if (it == resultPreview.end())
        {
            const auto& r = found->report.results[(size_t) juce::jlimit(0, (int) found->report.results.size() - 1, selected)];
            juce::String err;
            auto loaded = CaptureModel::load(r.candidate.file, found->rate, 512, false);
            const double trim = loaded.model ? proc.calibrationTrimFor(loaded.model->getInfo()) : 0.0;
            loaded.model.reset();
            status = "Preparing the result...";
            repaint();
            auto x = matchtone::renderChain(r, found->di, found->listenFrom, found->listenLen, found->rate, trim, err);
            if (x.empty()) { status = "It cannot be played: " + err; repaint(); return; }
            it = resultPreview.emplace(selected, levelled(std::move(x), found->rate)).first;
            status = {};
        }
        proc.playPreview(it->second, std::min(pos, it->second->size()));
        listening = 2;
    }
    refreshLabels();
}

void MatchToneView::timerCallback()
{
    if (recording)
    {
        std::vector<float> buf(1 << 16);
        for (int n; (n = proc.readDiTap(buf.data(), (int) buf.size())) > 0;)
        {
            recorded.insert(recorded.end(), buf.begin(), buf.begin() + n);
            for (int i = 0; i < n; ++i) recordPeak = std::max(recordPeak, std::abs(buf[(size_t) i]));
        }
        const double secs = (juce::Time::getMillisecondCounterHiRes() - recordStartMs) / 1000.0;
        if (recordingProfile)
        {
            guideStep = juce::jmin(kGuideSteps, (int) (secs / kGuideStepSeconds));
            if (guideStep >= kGuideSteps) { guideStep = kGuideSteps - 1; stopRecording(true); }
        }
        else if (secs > 300.0)
            stopRecording(true); // 5 minutes at most
        recordPeak *= 0.85f;
        repaint();
    }
    if (worker != nullptr)
    {
        progress = worker->progress.load();
        {
            std::lock_guard<std::mutex> l(worker->lock);
            progressText = worker->text;
        }
        if (worker->done.load())
        {
            std::shared_ptr<Found> res;
            juce::String err;
            {
                std::lock_guard<std::mutex> l(worker->lock);
                res = worker->result;
                err = worker->error;
            }
            worker.reset();
            found = res;
            selected = 0;
            if (res == nullptr) status = err;
            else
            {
                status = "Tried " + juce::String(res->report.tried) + " captures"
                         + (res->report.failed.empty() ? juce::String() : " (" + juce::String((int) res->report.failed.size()) + " could not be played)")
                         + (res->guitar.isNotEmpty() ? " - fitted to " + res->guitar : juce::String()) + ". Choose one, LISTEN, APPLY.";
            }
            refreshLabels();
        }
        repaint();
    }
    if (listening != 0 && !proc.isPreviewPlaying())
    {
        listening = 0;
        refreshLabels();
    }
}

// ---- layout ----------------------------------------------------------------------------------
namespace
{
constexpr int kLeft = 24, kLabelW = 150, kRowH = 30;
}

juce::Rectangle<int> MatchToneView::resultRow(int i) const { return { kLeft, 330 + i * 26, getWidth() - 2 * kLeft, 24 }; }
juce::Rectangle<int> MatchToneView::graphArea() const { return { kLeft, 500, getWidth() - 2 * kLeft - 220, 120 }; }
juce::Rectangle<int> MatchToneView::guitarRow(int i) const { return { kLeft, 352 + i * 26, getWidth() - 2 * kLeft - 120, 24 }; }

void MatchToneView::resized()
{
    matchTab.setBounds(kLeft, 12, 130, 28);
    guitarsTab.setBounds(kLeft + 136, 12, 130, 28);
    const int x = kLeft + kLabelW;
    refButton.setBounds(x, 60, 130, kRowH);
    modeSame.setBounds(x, 104, 180, kRowH);
    modeOther.setBounds(x + 186, 104, 150, kRowH);
    modeNone.setBounds(x + 342, 104, 160, kRowH);
    diButton.setBounds(x, 140, 130, kRowH);
    recordDiButton.setBounds(x + 136, 140, 150, kRowH);
    guitarBox.setBounds(x, 184, 260, kRowH);
    addFolderButton.setBounds(x, 228, 130, kRowH);
    resetFoldersButton.setBounds(x + 136, 228, 90, kRowH);
    irButton.setBounds(getWidth() - kLeft - 160, 228, 160, kRowH);
    findButton.setBounds(x, 272, 160, kRowH + 4);
    const int lx = getWidth() - kLeft - 200;
    listenRefButton.setBounds(lx, 500, 200, kRowH);
    listenResButton.setBounds(lx, 536, 200, kRowH);
    stopListenButton.setBounds(lx, 572, 200, kRowH);
    slotBox.setBounds(kLeft + 90, 640, 110, kRowH);
    applyButton.setBounds(kLeft + 206, 640, 90, kRowH);
    saveToneButton.setBounds(kLeft + 302, 640, 150, kRowH);
    // MY GUITARS
    guitarName.setBounds(kLeft, 112, 300, kRowH);
    recordGuitarButton.setBounds(kLeft + 310, 112, 190, kRowH);
    stopGuitarButton.setBounds(kLeft + 506, 112, 80, kRowH);
    deleteGuitarButton.setBounds(getWidth() - kLeft - 110, 352, 110, kRowH);
}

void MatchToneView::mouseDown(const juce::MouseEvent& e)
{
    if (tab == 0)
    {
        for (int i = 0; i < resultCount(); ++i)
            if (resultRow(i).contains(e.getPosition()))
            {
                selected = i;
                if (listening == 2) listen(false); // the newly chosen one
                repaint();
                return;
            }
    }
    else
        for (int i = 0; i < (int) profiles.size(); ++i)
            if (guitarRow(i).contains(e.getPosition()))
            {
                selectedGuitar = i;
                refreshLabels();
                return;
            }
}

void MatchToneView::paint(juce::Graphics& g)
{
    g.fillAll(colours::background);
    auto label = [&g](const juce::String& t, int y, juce::Colour c = colours::textDim) {
        g.setColour(c);
        g.setFont(Fonts::get().label(12.0f));
        g.drawText(t, kLeft, y, kLabelW - 8, kRowH, juce::Justification::centredLeft);
    };
    auto text = [&g](const juce::String& t, juce::Rectangle<int> r, juce::Colour c = colours::textDim, float size = 13.0f) {
        g.setColour(c);
        g.setFont(Fonts::get().regular(size));
        g.drawFittedText(t, r, juce::Justification::centredLeft, 2, 0.9f);
    };
    const int x = kLeft + kLabelW, w = getWidth() - x - kLeft;
    g.setColour(colours::line);
    g.drawHorizontalLine(48, (float) kLeft, (float) (getWidth() - kLeft));

    if (tab == 0)
    {
        label("1  REFERENCE", 60, colours::text);
        text(refFile.existsAsFile() ? refFile.getFileName() : "The sound you want - just the guitar (an isolated track), little reverb / delay.",
             { x + 140, 60, w - 140, kRowH }, refFile.existsAsFile() ? colours::text : colours::textFaint);
        label("2  DI", 104, colours::text);
        const juce::String diText = mode == 2 ? juce::String("Your guitar profile is played through the captures (the least exact).")
                                  : diFile.existsAsFile() ? diFile.getFileName()
                                  : !recordedDi.empty() && mode == 1 ? "Your recorded DI (" + juce::String(recordedDi.size() / recordRate, 1) + " s)"
                                  : mode == 0 ? juce::String("The dry guitar of exactly that recording.")
                                              : juce::String("You playing the same part (a file, or RECORD MY DI).");
        text(diText, { x + 292, 140, w - 292, kRowH }, diFile.existsAsFile() || (!recordedDi.empty() && mode == 1) ? colours::text : colours::textFaint);
        if (recording && !recordingProfile)
        {
            g.setColour(colours::accent);
            g.fillRect(x + 292, 172, (int) (juce::jlimit(0.0f, 1.0f, recordPeak * 1.5f) * 200.0f), 4);
        }
        label("3  MY GUITAR", 184, colours::text);
        text(mode == 0 ? "Optional: the result is fitted to your guitar." : "Needed for NO DI.", { x + 270, 184, w - 270, kRowH }, colours::textFaint);
        label("4  CAPTURES", 228, colours::text);
        text(folders.joinIntoString(", "), { x + 232, 228, w - 232 - 170, kRowH }, colours::textDim, 12.0f);
        label("5  SEARCH", 272, colours::text);
        {
            auto bar = juce::Rectangle<int>(x + 172, 282, w - 172, 14);
            g.setColour(colours::line);
            g.drawRect(bar, 1);
            if (worker != nullptr)
            {
                g.setColour(colours::textDim);
                g.fillRect(bar.reduced(2).withWidth((int) ((bar.getWidth() - 4) * juce::jlimit(0.0, 1.0, progress))));
            }
            text(worker != nullptr ? progressText : juce::String("A few seconds per capture; your playing is not interrupted."),
                 { x + 172, 296, w - 172, 22 }, colours::textFaint, 12.0f);
        }
        // results
        g.setColour(colours::textDim);
        g.setFont(Fonts::get().label(11.0f));
        g.drawText("CLOSEST", kLeft, 312, 200, 16, juce::Justification::centredLeft);
        if (found != nullptr)
        {
            for (int i = 0; i < resultCount(); ++i)
            {
                const auto r = resultRow(i);
                if (i == selected)
                {
                    g.setColour(colours::raised);
                    g.fillRect(r);
                    g.setColour(colours::lineStrong);
                    g.drawRect(r, 1);
                }
                text(juce::String(i + 1) + "   " + resultText(i), r.reduced(8, 0), i == selected ? colours::text : colours::textDim, 13.0f);
            }
            // the spectrum: the reference against the chosen result (its cabinet and IR EQ included)
            const auto& list = found->forMyGuitar.empty() ? found->report.results : found->forMyGuitar;
            if (!list.empty())
            {
                const auto& r = list[(size_t) juce::jlimit(0, (int) list.size() - 1, selected)];
                const auto a = graphArea().toFloat();
                g.setColour(colours::line);
                g.drawRect(a, 1.0f);
                g.setFont(Fonts::get().label(10.0f));
                g.setColour(colours::textFaint);
                for (auto [hz, t] : { std::pair<double, const char*> { 100.0, "100" }, { 1000.0, "1K" }, { 10000.0, "10K" } })
                {
                    const float px = a.getX() + a.getWidth() * (float) (std::log2(hz / 63.0) / std::log2(12700.0 / 63.0));
                    g.drawVerticalLine((int) px, a.getY(), a.getBottom());
                    g.drawText(t, (int) px + 3, (int) a.getBottom() - 14, 30, 12, juce::Justification::centredLeft);
                }
                auto curve = [&](const m::Bands& b, juce::Colour c, float th) {
                    juce::Path p;
                    for (int i = 0; i < m::kBands; ++i)
                    {
                        const float px = a.getX() + a.getWidth() * (float) i / (m::kBands - 1);
                        const float py = a.getCentreY() - (float) juce::jlimit(-18.0, 18.0, b[(size_t) i]) / 18.0f * a.getHeight() * 0.5f;
                        if (i == 0) p.startNewSubPath(px, py);
                        else p.lineTo(px, py);
                    }
                    g.setColour(c);
                    g.strokePath(p, juce::PathStrokeType(th));
                };
                m::Bands withEq {};
                for (int i = 0; i < m::kBands; ++i) withEq[(size_t) i] = r.candidateDb[(size_t) i] + r.eq.curveDb[(size_t) i];
                curve(r.referenceDb, colours::text, 2.0f);
                curve(withEq, colours::accent, 1.5f);
                g.setFont(Fonts::get().label(10.0f));
                g.setColour(colours::text);
                g.drawText("REFERENCE", (int) a.getX() + 6, (int) a.getY() + 4, 90, 12, juce::Justification::centredLeft);
                g.setColour(colours::accent);
                g.drawText("RESULT", (int) a.getX() + 96, (int) a.getY() + 4, 90, 12, juce::Justification::centredLeft);
            }
        }
        else if (worker == nullptr)
            text("The closest captures appear here.", resultRow(0).reduced(8, 0), colours::textFaint);
        label("APPLY TO", 640);
        text(status, { kLeft, 676, getWidth() - 2 * kLeft, 22 }, colours::text, 13.0f);
    }
    else
    {
        text("Record your guitar once (about 1 1/2 minutes, one pickup setting): MATCH TONE then fits a found sound to it, or uses it "
             "when there is no DI. Use the pickup and volume you play with - a guitar with two pickups can be recorded twice.",
             { kLeft, 56, getWidth() - 2 * kLeft, 44 }, colours::textDim);
        auto box = juce::Rectangle<int>(kLeft, 156, getWidth() - 2 * kLeft, 150);
        g.setColour(colours::line);
        g.drawRect(box, 1);
        if (recording && recordingProfile && guideStep >= 0)
        {
            const double secs = (juce::Time::getMillisecondCounterHiRes() - recordStartMs) / 1000.0;
            const int left = juce::jmax(0, (int) std::ceil(kGuideStepSeconds - (secs - guideStep * kGuideStepSeconds)));
            g.setColour(colours::accent);
            g.setFont(Fonts::get().label(12.0f));
            g.drawText("RECORDING  -  STEP " + juce::String(guideStep + 1) + " OF " + juce::String(kGuideSteps) + "  -  " + juce::String(left) + " S",
                       box.reduced(16, 12).removeFromTop(18), juce::Justification::centredLeft);
            g.setColour(colours::text);
            g.setFont(Fonts::get().semibold(24.0f));
            g.drawFittedText(kGuide[guideStep], box.reduced(16, 40).withHeight(60), juce::Justification::centredLeft, 2);
            g.setColour(colours::textDim);
            g.fillRect(box.getX() + 16, box.getBottom() - 24, (int) (juce::jlimit(0.0f, 1.0f, recordPeak * 1.5f) * (box.getWidth() - 32)), 6);
            if (recordPeak > 0.98f)
            {
                g.setColour(colours::accent);
                g.setFont(Fonts::get().label(11.0f));
                g.drawText("TOO LOUD - turn the interface's gain down", box.reduced(16, 6).removeFromBottom(14), juce::Justification::centredRight);
            }
        }
        else
            text("Type a name, choose the pickup, press RECORD THIS GUITAR and play what AMPSURD shows here.", box.reduced(16, 0), colours::textFaint, 15.0f);
        g.setColour(colours::textDim);
        g.setFont(Fonts::get().label(11.0f));
        g.drawText("MY GUITARS", kLeft, 330, 200, 16, juce::Justification::centredLeft);
        if (profiles.empty()) text("None yet.", guitarRow(0).reduced(8, 0), colours::textFaint);
        for (int i = 0; i < (int) profiles.size(); ++i)
        {
            const auto r = guitarRow(i);
            if (i == selectedGuitar)
            {
                g.setColour(colours::raised);
                g.fillRect(r);
                g.setColour(colours::lineStrong);
                g.drawRect(r, 1);
            }
            text(profiles[(size_t) i].name + "   (recorded " + profiles[(size_t) i].created.formatted("%Y-%m-%d") + ")", r.reduced(8, 0),
                 i == selectedGuitar ? colours::text : colours::textDim);
        }
        text(status, { kLeft, 676, getWidth() - 2 * kLeft, 22 }, colours::text, 13.0f);
    }
}

// =============================================================================================
MatchToneWindow::MatchToneWindow(AmpsurdProcessor& p, std::function<void()> onClosed)
    : juce::DocumentWindow("AMPSURD - Match tone", colours::background, juce::DocumentWindow::closeButton | juce::DocumentWindow::minimiseButton),
      closed(std::move(onClosed))
{
    setLookAndFeel(&lnf);
    auto v = std::make_unique<MatchToneView>(p);
    view = v.get();
    v->setSize(860, 710);
    setContentOwned(v.release(), true);
    setUsingNativeTitleBar(true);
    setResizable(false, false);
    centreWithSize(getWidth(), getHeight());
    setVisible(true);
}

MatchToneWindow::~MatchToneWindow()
{
    clearContentComponent();
    setLookAndFeel(nullptr);
}
} // namespace ampsurd::ui
