#pragma once

// MATCH TONE window (owner 2026-12-25): a recorded guitar sound -> the closest capture, INPUT, AMPSURD IR and IR EQ
// from the captures on this computer (core/ToneMatch), with listening A / B, APPLY to a slot and SAVE AS TONE.
// MY GUITARS: a guided recording of the player's own guitar (one pickup setting), kept as a guitar profile - used
// to fit a match to that guitar, or as the DI when there is no DI of the reference.

#include <juce_gui_basics/juce_gui_basics.h>

#include "../PluginProcessor.h"
#include "Theme.h"
#include "ampsurd/ToneMatch.h"

#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

namespace ampsurd::ui
{
// guitar profiles: Documents/AMPSURD/Guitars/<name>.wav (the recording) + <name>.ampsurdguitar (its level)
struct GuitarProfile
{
    juce::String name;
    juce::File wav, info;
    double rmsDb = -200.0; // the playing's level as it reached AMPSURD (raw input, dBFS)
    juce::Time created;
};
namespace guitars
{
juce::File folder();
std::vector<GuitarProfile> list();
bool save(const juce::String& name, const std::vector<float>& mono, double rate, juce::String& error, GuitarProfile* out = nullptr);
bool remove(const GuitarProfile& g);
} // namespace guitars

namespace matchtone
{
// a file as one channel (both sides averaged) at `rate`; empty + error when it cannot be read
std::vector<double> readMono(const juce::File& f, double rate, juce::String& error, double maxSeconds = 600.0);
// the captures to try in these folders (.nam; an AMPSURD amp = each of its GAIN captures), at most `limit`
std::vector<ampsurd::match::Candidate> findCandidates(const juce::StringArray& folders, int limit, juce::StringArray* problems = nullptr);
// the tone file for a result (the capture / amp, INPUT, IR, IR EQ; amp EQ off, no pedals)
std::unique_ptr<juce::XmlElement> toneFor(const ampsurd::match::Result& r, double inputParamDb, const juce::String& name);
// the DI through the found sound (capture, INPUT, IR, IR EQ) - for listening
std::vector<float> renderChain(const ampsurd::match::Result& r, const std::vector<double>& di, size_t from, size_t len, double rate,
                               double trimDb, juce::String& error);
} // namespace matchtone

class MatchToneView final : public juce::Component, private juce::Timer
{
public:
    explicit MatchToneView(AmpsurdProcessor&);
    ~MatchToneView() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void stopAll(); // recording, listening, searching

    // tests
    void setReferenceForTest(const juce::File& f) { refFile = f; refreshLabels(); }
    void setDiForTest(const juce::File& f) { diFile = f; refreshLabels(); }
    void setFoldersForTest(const juce::StringArray& f) { folders = f; refreshLabels(); }
    void startSearchForTest() { startSearch(); }
    bool isSearching() const { return worker != nullptr; }
    int resultCount() const;
    juce::String resultText(int i) const;
    juce::String statusText() const { return status; }
    bool applyForTest(int result, int slot) { selected = result; slotBox.setSelectedId(slot + 1, juce::dontSendNotification); return apply(); }
    void showGuitarsTab(bool on) { setTab(on ? 1 : 0); }
    void pollForTest() { timerCallback(); }

private:
    void timerCallback() override;
    void setTab(int t);
    void refreshLabels();
    void refreshGuitars();
    void chooseFile(bool reference);
    void addFolder();
    void startSearch();
    void cancelSearch();
    bool apply();
    void saveAsTone();
    void listen(bool reference);
    void startRecording(bool forProfile);
    void stopRecording(bool keep);
    juce::String describe(const ampsurd::match::Result& r) const;
    juce::Rectangle<int> resultRow(int i) const;
    juce::Rectangle<int> graphArea() const;
    juce::Rectangle<int> guitarRow(int i) const;
    void loadSettings();
    void saveSettings();

    AmpsurdProcessor& proc;
    int tab = 0;
    juce::TextButton matchTab { "MATCH" }, guitarsTab { "MY GUITARS" };
    // MATCH
    juce::TextButton refButton { "REFERENCE..." }, diButton { "DI FILE..." }, recordDiButton { "RECORD MY DI" };
    juce::TextButton modeSame { "DI OF THE SAME TAKE" }, modeOther { "MY OWN PLAYING" }, modeNone { "NO DI: MY GUITAR" };
    juce::ComboBox guitarBox;
    juce::TextButton addFolderButton { "ADD FOLDER..." }, resetFoldersButton { "DEFAULT" }, irButton { "TRY AMPSURD IRS" };
    juce::TextButton findButton { "FIND MATCH" };
    juce::TextButton listenRefButton { "LISTEN: REFERENCE" }, listenResButton { "LISTEN: RESULT" }, stopListenButton { "STOP" };
    juce::ComboBox slotBox;
    juce::TextButton applyButton { "APPLY" }, saveToneButton { "SAVE AS TONE..." };
    // MY GUITARS
    juce::TextEditor guitarName;
    juce::TextButton recordGuitarButton { "RECORD THIS GUITAR" }, stopGuitarButton { "STOP" }, deleteGuitarButton { "DELETE" };

    juce::File refFile, diFile;
    int mode = 0; // 0 same take, 1 own playing, 2 no DI (guitar profile)
    juce::StringArray folders;
    bool tryIrs = true;
    std::vector<GuitarProfile> profiles;
    int selectedGuitar = -1;
    juce::String status;

    // recording (own DI or a guitar profile)
    bool recording = false, recordingProfile = false;
    std::vector<float> recorded, recordedDi; // recordedDi: the last own DI (mode "own playing")
    double recordRate = 48000.0, recordStartMs = 0.0;
    int guideStep = -1;
    float recordPeak = 0.0f;

    // the search (a worker thread) and its results
    struct Job;
    std::unique_ptr<Job> worker;
    struct Found
    {
        ampsurd::match::Report report;
        std::vector<ampsurd::match::Result> forMyGuitar; // refit for the chosen profile (same take), else empty
        juce::String guitar;
        std::vector<double> di, ref;   // as matched (session rate)
        size_t listenFrom = 0, listenLen = 0, refFrom = 0;
        double rate = 48000.0;
    };
    std::shared_ptr<Found> found;
    int selected = 0;
    double progress = 0.0;
    juce::String progressText;
    std::shared_ptr<const std::vector<float>> refPreview;
    std::map<int, std::shared_ptr<const std::vector<float>>> resultPreview;
    int listening = 0; // 0 none, 1 reference, 2 result
    std::unique_ptr<juce::FileChooser> chooser;
};

class MatchToneWindow final : public juce::DocumentWindow
{
public:
    MatchToneWindow(AmpsurdProcessor&, std::function<void()> onClosed);
    ~MatchToneWindow() override;
    void closeButtonPressed() override { if (view != nullptr) view->stopAll(); if (closed) closed(); }
    MatchToneView& getView() { return *view; }

private:
    LookAndFeel lnf;
    MatchToneView* view = nullptr;
    std::function<void()> closed;
};
} // namespace ampsurd::ui
