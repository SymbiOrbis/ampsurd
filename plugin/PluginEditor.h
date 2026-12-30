#pragma once

#include <array>
#include <memory>

#include <juce_audio_utils/juce_audio_utils.h>

#include "PluginProcessor.h"
#include "ui/CabIrMatrix.h"
#include "ui/LogPanel.h"
#include "ui/MatchTone.h"
#include "ui/Components.h"
#include "ui/DoublerPanel.h"
#include "ui/EnhancePanel.h"
#include "ui/RootPanel.h"
#include "ui/Theme.h"

// AMPSURD main window: header / five fixed amp slots / edit area / master / branding footer.
// Laid out at a fixed logical size (kWidth x kHeight) and scaled as a whole when resized.
// the recorder (player panel) in its own window; the panel stays owned by the main window's content
class RecorderWindow final : public juce::DocumentWindow
{
public:
    RecorderWindow(juce::Component& panel, std::function<void()> onClosed);
    ~RecorderWindow() override;
    void closeButtonPressed() override { if (closed) closed(); }
    void release(); // the panel out of the window (the window's place is remembered)

private:
    ampsurd::ui::LookAndFeel lnf;
    std::function<void()> closed;
};

class AmpsurdEditor final : public juce::AudioProcessorEditor, public juce::DragAndDropContainer, private juce::Timer
{
public:
    static constexpr int kWidth = 1200, kHeight = 800;

    explicit AmpsurdEditor(AmpsurdProcessor&);
    ~AmpsurdEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    // standalone player shortcuts: Space = play / stop, R = record / punch in-out, W or Home = to the start
    bool keyPressed(const juce::KeyPress&) override;

    // for tests / screenshots
    void selectSlot(int slot);
    void frankensteinPressed(); // FRANKENSTEIN button (also used by tests)
    void showGlobalEq(bool show);
    void showIr(int slot);   // -1 closes the IR editor
    void showAmpsurdIrs(int slot); // the AMPSURD IRs map for this amp (-1 closes it)
    void showLog(bool show);       // the log (DROPOUTS in the footer / settings menu)
    ampsurd::ui::LogPanel& getLogPanel() { return content.log; } // tests
    ampsurd::ui::CabIrMatrix& getCabIrMatrix() { return content.cabIrs; } // tests
    void showPlayer(bool show);
    // FULL SCREEN (standalone app, owner 2026-11-12/13): the window fills the screen's usable area (title bar, its
    // buttons and the taskbar / Dock stay), AMPSURD scaled to fit (the window's button between - and X, a double
    // click on the title bar, F11, on a Mac also Ctrl+Cmd+F; Esc or the same button leaves it; settings menu). In a
    // DAW the DAW handles its windows.
    void setFullScreen(bool on);
    // TWO PLAYERS (owner 2026-11-12): on = player 2 on the other input through the amps marked P2 (none yet: amps 4 + 5)
    void setTwoPlayers(bool on);
    bool isFullScreen() const { return fullScreen; }
    // quitting the app: a video take still recording / being saved (the app waits for it)
    bool isVideoWorkPending() const;
    void endVideoTakeForQuit();
    void showRoot(bool show); // ROOT panel (experimental module; does nothing without it)
    void showDoubler(bool show); // DOUBLER panel (experimental module; does nothing without it)
    void showEnhance(bool show); // ENHANCE panel
    void showFxPage(int which) { content.globalEq.selectFx(which); } // tests / screenshots
    void refreshAll() { timerCallback(); }

private:
    double lastTickMs = 0.0; // window-thread stall check (timerCallback)

    void timerCallback() override;

    struct Content final : public juce::Component
    {
        explicit Content(AmpsurdProcessor&);
        void paint(juce::Graphics&) override;
        void resized() override;
        void paintPedalStacks(juce::Graphics&);

        ampsurd::ui::HeaderBar header;
        std::array<std::unique_ptr<ampsurd::ui::SlotComponent>, AmpsurdProcessor::kNumSlots> slots;
        ampsurd::ui::EditPanel edit;
        ampsurd::ui::IrPanel ir;
        ampsurd::ui::FrankensteinPanel frankenstein;
        ampsurd::ui::GlobalEqPanel globalEq;
        ampsurd::ui::GlobalEqButton globalEqButton;
       #if AMPSURD_ROOT
        ampsurd::ui::RootPanel root;
       #endif
       #if AMPSURD_DOUBLER
        ampsurd::ui::DoublerPanel doubler;
       #endif
        ampsurd::ui::EnhancePanel enhance;
        std::unique_ptr<ampsurd::ui::PlayerPanel> playerPanel; // standalone app only
        juce::TextButton playerButton { "PLAYER / REC" };
        ampsurd::ui::MasterPanel master;
        ampsurd::ui::BrandingFooter footer;
        ampsurd::ui::DragonLayer dragon;
        ampsurd::ui::CabIrMatrix cabIrs; // over the slots and the centre area while open
        ampsurd::ui::LogPanel log;       // the log (dropouts, problems), same place
        bool showDragon = true;
    };

    AmpsurdProcessor& proc;
    ampsurd::ui::LookAndFeel lnf;
    std::unique_ptr<ampsurd::ui::MatchToneWindow> matchWindow; // MATCH TONE (owner 2026-12-25)
    std::unique_ptr<RecorderWindow> recorderWindow;            // the recorder in its own window (owner 2026-12-30)
    bool playerDocked = false;
    bool isPlayerShown() const;
    void setPlayerDocked(bool docked);
public:
    ampsurd::ui::MatchToneWindow* getMatchWindowForTest() { return matchWindow.get(); }
    void openMatchTone();
private:
    Content content;
    juce::TooltipWindow tooltips { this, 600 };
    int selected = -1;
    bool globalEqOpen = false, playerOpen = false, rootOpen = false, doublerOpen = false, enhanceOpen = false, lastFrankOn = false;
    bool fullScreen = false;
    juce::Rectangle<int> windowBoundsBeforeFullScreen;
    double cpuAverage = -1.0;     // CPU display: averaged, updated once per second (readable)
    juce::uint32 cpuShownAt = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AmpsurdEditor)
};
