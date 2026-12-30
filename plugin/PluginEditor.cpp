#include "PluginEditor.h"

using namespace ampsurd::ui;

AmpsurdEditor::Content::Content(AmpsurdProcessor& p) : header(p), edit(p), ir(p), frankenstein(p), globalEq(p), globalEqButton(p),
#if AMPSURD_ROOT
      root(p),
#endif
#if AMPSURD_DOUBLER
      doubler(p),
#endif
      enhance(p),
      master(p),
      cabIrs(p),
      log(p)
{
    addAndMakeVisible(header);
    for (int s = 0; s < AmpsurdProcessor::kNumSlots; ++s)
    {
        slots[(size_t) s] = std::make_unique<SlotComponent>(p, s);
        addAndMakeVisible(*slots[(size_t) s]);
    }
    addChildComponent(edit);   // EDIT replaces GLOBAL (the default view) in the centre area
    addChildComponent(ir);     // so does the IR editor
    addChildComponent(frankenstein); // replaces GLOBAL while Frankenstein is on
   #if AMPSURD_ROOT
    addChildComponent(root);         // ROOT panel (experimental), opened from the master row
   #endif
   #if AMPSURD_DOUBLER
    addChildComponent(doubler);      // DOUBLER panel (experimental), opened from the master row
   #endif
    addChildComponent(enhance);      // ENHANCE panel, opened from the master row
    addAndMakeVisible(globalEq);     // GLOBAL: tuner, Global EQ, effects - the default view
    addChildComponent(globalEqButton); // in the Frankenstein view: opens GLOBAL
    addAndMakeVisible(master);
    addAndMakeVisible(footer);
    if (auto* pl = p.getPlayer())
    {
        playerPanel = std::make_unique<PlayerPanel>(p, *pl);
        addChildComponent(*playerPanel);
        addAndMakeVisible(playerButton);
        playerButton.setTooltip("Backing track and recorder");
    }
    addChildComponent(cabIrs); // last: on top of everything while open
    addChildComponent(log);
}

void AmpsurdEditor::Content::paint(juce::Graphics& g)
{
    g.fillAll(colours::background);
    // a selected slot's fill (here, so that the dragon is drawn on top of it)
    for (auto& sl : slots)
        if (sl->isSelected())
        {
            g.setColour(colours::raised);
            g.fillRoundedRectangle(sl->getBounds().toFloat().reduced(1.25f), 3.0f);
        }
    paintPedalStacks(g);
    if (!showDragon) return;
    dragon.draw(g, getLocalBounds().toFloat());
    dragon.drawEyes(g, getLocalBounds().toFloat()); // under the slot texts
    // the lower panel, the master row and the footer cover the body almost completely (EQ curves and
    // sliders stay clean); the heads in the slots stay visible
    g.setColour(colours::background.withAlpha(0.8f));
    g.fillRect(master.getBounds().getUnion(edit.getBounds()).withTop(edit.getY() - 2).withBottom(master.getBottom() + 2)
                   .withLeft(edit.getX() - 2).withRight(edit.getRight() + 2));
    g.fillRect(footer.getBounds());
}

// Pedals before an amp (owner 2026-10-30): one more frame behind the slot per pedal, offset up and left like a
// stack of paper - only its top and left edges show. A bypassed pedal's frame is dimmed but stays.
void AmpsurdEditor::Content::paintPedalStacks(juce::Graphics& g)
{
    constexpr float step = 4.0f, radius = 3.0f; // 2 pedals = 8 px: fits the gaps above / between the slots
    for (auto& sl : slots)
    {
        const auto layers = sl->getPedalLayers(); // [0] = the pedal right before the amp ... (0 none, 1 on, 2 bypassed)
        const auto front = sl->getBounds().toFloat().reduced(colours::sectionBorder * 0.5f + 0.25f);
        int depth = 0;
        for (int st : layers) if (st != 0) ++depth;
        // back to front, each clipped by everything in front of it (so only the top / left edges are drawn)
        for (int k = depth; k >= 1; --k)
        {
            int seen = 0, state = 0;
            for (int st : layers) if (st != 0 && ++seen == k) { state = st; break; }
            juce::Graphics::ScopedSaveState save(g);
            g.excludeClipRegion(front.translated(-step * (float) (k - 1), -step * (float) (k - 1)).expanded(1.0f).toNearestInt());
            const auto r = front.translated(-step * (float) k, -step * (float) k);
            if (state == 2)
            {
                // bypassed: dimmed and dashed (not by colour alone)
                juce::Path p, dashed;
                p.addRoundedRectangle(r, radius);
                const float dashes[] { 4.0f, 3.0f };
                juce::PathStrokeType(1.5f).createDashedStroke(dashed, p, dashes, 2);
                g.setColour(colours::lineStrong.withAlpha(0.45f));
                g.fillPath(dashed);
            }
            else
            {
                g.setColour(colours::lineStrong.withAlpha(0.8f));
                g.drawRoundedRectangle(r, radius, 1.5f);
            }
        }
    }
}

void AmpsurdEditor::Content::resized()
{
    auto r = getLocalBounds();
    header.setBounds(r.removeFromTop(56));
    playerButton.setBounds(210, 13, 124, 30);
    footer.setBounds(r.removeFromBottom(40));
    r = r.reduced(24, 0);
    r.removeFromTop(8);
    auto slotRow = r.removeFromTop(300);
    const int gap = 12;
    const int w = (slotRow.getWidth() - gap * (AmpsurdProcessor::kNumSlots - 1)) / AmpsurdProcessor::kNumSlots;
    for (int s = 0; s < AmpsurdProcessor::kNumSlots; ++s)
    {
        slots[(size_t) s]->setBounds(slotRow.removeFromLeft(w));
        slotRow.removeFromLeft(gap);
    }
    r.removeFromTop(16);
    r.removeFromBottom(12);
    master.setBounds(r.removeFromBottom(52 + MasterPanel::kGateRowH));
    r.removeFromBottom(14);
    edit.setBounds(r);
    ir.setBounds(r);
    if (playerPanel) playerPanel->setBounds(r.withTop(r.getY() - 10).withBottom(r.getBottom() + 8)); // the tracks need the height
    globalEq.setBounds(r);
   #if AMPSURD_ROOT
    root.setBounds(r);
   #endif
   #if AMPSURD_DOUBLER
    doubler.setBounds(r);
   #endif
    enhance.setBounds(r);
    // AMPSURD IRs map: over the slots and the centre area (between the header and the master row)
    cabIrs.setBounds(24, 56 + 8, getWidth() - 48, r.getBottom() - (56 + 8));
    log.setBounds(cabIrs.getBounds());
    auto withButton = r;
    globalEqButton.setBounds(withButton.removeFromRight(40));
    withButton.removeFromRight(10);
    frankenstein.setBounds(withButton);
}

AmpsurdEditor::AmpsurdEditor(AmpsurdProcessor& p) : AudioProcessorEditor(&p), proc(p), content(p)
{
    setLookAndFeel(&lnf);
    content.setLookAndFeel(&lnf);
    addAndMakeVisible(content);
    for (int s = 0; s < AmpsurdProcessor::kNumSlots; ++s)
    {
        content.slots[(size_t) s]->onEditClicked = [this](int slot) {
            selectSlot(selected == slot && content.ir.getSlot() < 0 ? -1 : slot);
        };
        content.slots[(size_t) s]->onIrClicked = [this](int slot) { showIr(content.ir.getSlot() == slot ? -1 : slot); };
    }
    content.edit.onClose = [this] { selectSlot(-1); };
    content.ir.onClose = [this] { showIr(-1); };
    content.ir.onAmpsurdIrs = [this](int slot) { showAmpsurdIrs(slot); };
    content.cabIrs.onClose = [this] { timerCallback(); };
    content.log.onClose = [this] { timerCallback(); };
    content.footer.onCpuClicked = [this] { showLog(!content.log.isVisible()); };
    content.header.onShowLog = [this] { showLog(true); };
    content.header.onMatchTone = [this] { openMatchTone(); };
    // TWO PLAYERS (owner 2026-11-12): settings menu; the cards then show P1 / P2
    content.header.onToggleTwoPlayers = [this] { setTwoPlayers(!proc.isTwoPlayersOn()); };
    if (content.playerPanel) content.playerPanel->onSetTwoPlayers = [this](bool on) { setTwoPlayers(on); };
    if (juce::JUCEApplicationBase::isStandaloneApp())
    {
        content.header.onToggleFullScreen = [this] { setFullScreen(!fullScreen); };
        content.header.isFullScreen = [this] { return fullScreen; };
    }
    if (content.playerPanel)
    {
        content.playerPanel->onClose = [this] { showPlayer(false); };
        content.playerPanel->onKey = [this](const juce::KeyPress& k) { return keyPressed(k); };
        content.playerButton.onClick = [this] { showPlayer(!isPlayerShown()); };
        content.playerPanel->onDockToggle = [this] { setPlayerDocked(!playerDocked); };
        {
            juce::PropertiesFile::Options o;
            o.applicationName = "AMPSURD";
            o.filenameSuffix = ".settings";
            o.osxLibrarySubFolder = "Application Support";
            juce::PropertiesFile pf(o);
            playerDocked = pf.getBoolValue("recorderDocked", false); // its own window by default (owner 2026-12-30)
            // tests (a player without the app, a display without a window manager): in the centre
            if (juce::SystemStats::getEnvironmentVariable("AMPSURD_FORCE_PLAYER", "0") == "1") playerDocked = true;
        }
        content.playerPanel->setDocked(playerDocked);
    }
    content.master.onFrankClick = [this] { frankensteinPressed(); };
    content.globalEq.onClose = [this] { showGlobalEq(false); };
    content.globalEqButton.onClick = [this] { showGlobalEq(true); };
   #if AMPSURD_ROOT
    content.root.onClose = [this] { showRoot(false); };
    content.master.onRootClick = [this] { showRoot(!rootOpen); };
   #endif
   #if AMPSURD_DOUBLER
    content.doubler.onClose = [this] { showDoubler(false); };
    content.master.onDoublerClick = [this] { showDoubler(!doublerOpen); };
   #endif
    content.enhance.onClose = [this] { showEnhance(false); };
    content.master.onEnhanceClick = [this] { showEnhance(!enhanceOpen); };

    setResizable(true, true);
    setResizeLimits(kWidth * 2 / 3, kHeight * 2 / 3, kWidth * 2, kHeight * 2);
    if (auto* c = getConstrainer())
        c->setFixedAspectRatio((double) kWidth / (double) kHeight);
    setSize(kWidth, kHeight);

    // Buttons, boxes and sliders never keep the keyboard focus: Space / R / W reach the player
    // shortcuts (standalone), and in a DAW Space keeps working as the DAW's transport.
    std::function<void(juce::Component&)> noFocus = [&](juce::Component& c) {
        for (auto* ch : c.getChildren())
        {
            if (dynamic_cast<juce::Button*>(ch) || dynamic_cast<juce::ComboBox*>(ch) || dynamic_cast<juce::Slider*>(ch))
            {
                ch->setWantsKeyboardFocus(false);
                ch->setMouseClickGrabsKeyboardFocus(false);
            }
            noFocus(*ch);
        }
    };
    noFocus(content);
    setWantsKeyboardFocus(proc.getPlayer() != nullptr);

    // full screen has no title bar: this button (in the free space beside AMPSURD) brings the window back

    timerCallback();
    startTimerHz(30);
}

bool AmpsurdEditor::keyPressed(const juce::KeyPress& key)
{
    // undo / redo of the settings (also in a DAW, when AMPSURD's window has the keyboard)
    const auto mods = key.getModifiers();
    const auto kc = juce::CharacterFunctions::toLowerCase((juce::juce_wchar) key.getKeyCode());
    if (mods.isCommandDown() && kc == 'z') { if (mods.isShiftDown()) proc.redo(); else proc.undo(); return true; }
    if (mods.isCommandDown() && kc == 'y') { proc.redo(); return true; }
    if (key == juce::KeyPress::escapeKey && content.log.isVisible()) { content.log.close(); return true; }
    if (key == juce::KeyPress::escapeKey && content.cabIrs.isVisible()) { content.cabIrs.close(); return true; }
    if (key == juce::KeyPress::escapeKey && proc.getEqClipboardSource() >= 0) { proc.clearEqClipboard(); return true; } // cancel a COPY
    // FULL SCREEN (standalone): F11, on a Mac also Ctrl+Cmd+F; Esc leaves it
    if (juce::JUCEApplicationBase::isStandaloneApp())
    {
       #if JUCE_MAC
        const bool macKeys = mods.isCtrlDown() && mods.isCommandDown() && kc == 'f';
       #else
        const bool macKeys = false;
       #endif
        if (key.getKeyCode() == juce::KeyPress::F11Key || macKeys)
        {
            setFullScreen(!fullScreen);
            return true;
        }
        if (key == juce::KeyPress::escapeKey && fullScreen) { setFullScreen(false); return true; }
    }

    auto* pl = proc.getPlayer();
    if (pl == nullptr) return false;
    using S = PlayerRecorder::State;
    const auto st = pl->getState();
    if (key == juce::KeyPress::spaceKey)
    {
        // Space: STOP while playing or recording (also a VIDEO take: the panel finishes it), otherwise PLAY
        if (content.playerPanel != nullptr && content.playerPanel->isVideoTakeRunning()) content.playerPanel->recordPressed(); // stopped + saved at once
        else if (st == S::playing || st == S::recording || st == S::pausedRec) pl->stop();
        else pl->play(); // also CONTINUE after a pause
        return true;
    }
    const auto c = juce::CharacterFunctions::toLowerCase(key.getTextCharacter());
    // R or Ctrl+R (Cmd+R on a Mac): REC - audio take / punch in / out, or a VIDEO take (owner 2026-11-12: both keys).
    // With Ctrl the key code is used (Ctrl+R gives no text character on Windows).
    const bool ctrl = mods.isCtrlDown() || mods.isCommandDown();
    if ((c == 'r' && !mods.isAnyModifierKeyDown()) || (ctrl && !mods.isAltDown() && kc == 'r'))
    {
        if (content.playerPanel)
        {
            if (!isPlayerShown()) showPlayer(true); // you see what is recorded
            content.playerPanel->recordPressed();
        }
        else pl->record();
        return true;
    }
    if ((c == 'w' && !key.getModifiers().isAnyModifierKeyDown()) || key == juce::KeyPress::homeKey)
    {
        pl->toStart();
        return true;
    }
    return false;
}

void AmpsurdEditor::openMatchTone()
{
    if (matchWindow != nullptr) { matchWindow->toFront(true); return; }
    matchWindow = std::make_unique<ampsurd::ui::MatchToneWindow>(proc, [this] {
        // closed: deleted after the click has been handled
        juce::MessageManager::callAsync([sp = juce::Component::SafePointer<AmpsurdEditor>(this)] { if (sp != nullptr) sp->matchWindow.reset(); });
    });
}

RecorderWindow::RecorderWindow(juce::Component& panel, std::function<void()> onClosed)
    : juce::DocumentWindow("AMPSURD - Recorder", ampsurd::ui::colours::background, juce::DocumentWindow::allButtons), closed(std::move(onClosed))
{
    setLookAndFeel(&lnf);
    setUsingNativeTitleBar(true);
    setContentNonOwned(&panel, false);
    setResizable(true, false);
    setResizeLimits(900, 380, 4000, 3000);
    {
        juce::PropertiesFile::Options o;
        o.applicationName = "AMPSURD";
        o.filenameSuffix = ".settings";
        o.osxLibrarySubFolder = "Application Support";
        juce::PropertiesFile pf(o);
        const auto saved = pf.getValue("recorderWindow");
        if (saved.isNotEmpty()) restoreWindowStateFromString(saved);
        else centreWithSize(1240, 560);
    }
    if (getWidth() < 900 || getHeight() < 380) centreWithSize(1240, 560);
}

RecorderWindow::~RecorderWindow()
{
    release();
    setLookAndFeel(nullptr);
}

void RecorderWindow::release()
{
    if (getContentComponent() == nullptr) return;
    juce::PropertiesFile::Options o;
    o.applicationName = "AMPSURD";
    o.filenameSuffix = ".settings";
    o.osxLibrarySubFolder = "Application Support";
    juce::PropertiesFile pf(o);
    pf.setValue("recorderWindow", getWindowStateAsString());
    pf.saveIfNeeded();
    clearContentComponent(); // (not owned: the panel lives on in the main window)
}

AmpsurdEditor::~AmpsurdEditor()
{
    if (recorderWindow != nullptr)
    {
        recorderWindow->release();
        recorderWindow.reset();
    }
    if (matchWindow != nullptr) matchWindow->getView().stopAll();
    matchWindow.reset();
    stopTimer();
    proc.setTunerVisible(false);
    content.setLookAndFeel(nullptr);
    setLookAndFeel(nullptr);
}

void AmpsurdEditor::paint(juce::Graphics& g)
{
    g.fillAll(colours::background);
}

void AmpsurdEditor::resized()
{
    content.setBounds(0, 0, kWidth, kHeight);
    // scaled as a whole; in full screen the screen's shape can differ: fitted and centred (the rest is background)
    const float scale = juce::jmin((float) getWidth() / (float) kWidth, (float) getHeight() / (float) kHeight);
    const float ox = std::floor(((float) getWidth() - kWidth * scale) * 0.5f), oy = std::floor(((float) getHeight() - kHeight * scale) * 0.5f);
    content.setTransform(juce::AffineTransform::scale(scale).translated(ox, oy));
}

void AmpsurdEditor::setTwoPlayers(bool on)
{
    auto set = [this](const juce::String& id, float v) {
        if (auto* prm = proc.params.getParameter(id)) prm->setValueNotifyingHost(prm->convertTo0to1(v));
    };
    if (on)
    {
        // nobody's amps chosen for player 2 yet: amps 4 and 5 (P1 / P2 on the cards changes it)
        bool any = false;
        for (int s = 0; s < AmpsurdProcessor::kNumSlots; ++s)
            if (auto* v = proc.params.getRawParameterValue(AmpsurdProcessor::slotParamId(s, "player2"))) any = any || v->load() > 0.5f;
        if (!any)
            for (int s = 3; s < AmpsurdProcessor::kNumSlots; ++s) set(AmpsurdProcessor::slotParamId(s, "player2"), 1.0f);
        if (proc.isFrankensteinOn()) proc.setFrankenstein(false); // no Frankenstein with two players
    }
    set("twoPlayers", on ? 1.0f : 0.0f);
    if (content.playerPanel) content.playerPanel->twoPlayersChanged(on);
    timerCallback();
}

void AmpsurdEditor::setFullScreen(bool on)
{
    if (on == fullScreen || !juce::JUCEApplicationBase::isStandaloneApp()) return;
    auto* win = dynamic_cast<juce::DocumentWindow*>(getTopLevelComponent());
    if (win == nullptr) return;
    // owner 2026-11-13: the old full screen (JUCE's kiosk mode, no title bar) fell back by itself as soon as another
    // window or screen was clicked (Windows ends kiosk mode when the app loses focus), left the window without its
    // title bar and buttons, and a second screen on a docking station went dark. Now: a normal window filling the
    // screen's usable area (the taskbar / Dock stays), title bar and buttons kept, nothing ends it but the user.
    const auto& displays = juce::Desktop::getInstance().getDisplays();
    const auto* display = displays.getDisplayForRect(win->getScreenBounds());
    if (on && display == nullptr) return;
    fullScreen = on;
    if (on) windowBoundsBeforeFullScreen = win->getBounds();
    // any shape while maximised (the content is fitted), the usual limits and proportions otherwise
    if (auto* c = getConstrainer()) c->setFixedAspectRatio(on ? 0.0 : (double) kWidth / (double) kHeight);
    if (on) setResizeLimits(kWidth / 4, kHeight / 4, 16384, 16384);
    else setResizeLimits(kWidth * 2 / 3, kHeight * 2 / 3, kWidth * 2, kHeight * 2);
    if (on) win->setBounds(display->userArea);
    else if (!windowBoundsBeforeFullScreen.isEmpty()) win->setBounds(windowBoundsBeforeFullScreen);
    resized();
    grabKeyboardFocus();
}

// The lower panel shows one view at a time: amp EDIT, IR editor, player, ROOT, Frankenstein (while it
// is on) or GLOBAL (tuner, Global EQ, effects - the default). Opening one closes the others.
void AmpsurdEditor::showDoubler(bool show)
{
    doublerOpen = show && AmpsurdProcessor::hasDoublerModule();
    if (doublerOpen)
    {
        rootOpen = false;
        enhanceOpen = false;
        globalEqOpen = false;
        playerOpen = false;
        selected = -1;
        content.edit.setSlot(-1);
        content.ir.setSlot(-1);
    }
    timerCallback();
}

void AmpsurdEditor::showEnhance(bool show)
{
    enhanceOpen = show;
    if (enhanceOpen)
    {
        rootOpen = false;
        doublerOpen = false;
        globalEqOpen = false;
        playerOpen = false;
        selected = -1;
        content.edit.setSlot(-1);
        content.ir.setSlot(-1);
    }
    timerCallback();
}

void AmpsurdEditor::showRoot(bool show)
{
    rootOpen = show && AmpsurdProcessor::hasRootModule();
    if (rootOpen)
    {
        doublerOpen = false;
        enhanceOpen = false;
        globalEqOpen = false;
        playerOpen = false;
        selected = -1;
        content.edit.setSlot(-1);
        content.ir.setSlot(-1);
    }
    timerCallback();
}

void AmpsurdEditor::showAmpsurdIrs(int slot)
{
    if (slot < 0) { if (content.cabIrs.isVisible()) content.cabIrs.close(); return; }
    if (content.ir.getSlot() != slot) showIr(slot);
    content.cabIrs.toFront(false);
    content.cabIrs.open(slot);
}

void AmpsurdEditor::showLog(bool show)
{
    if (!show) { if (content.log.isVisible()) content.log.close(); return; }
    content.log.toFront(false);
    content.log.open();
}

void AmpsurdEditor::frankensteinPressed()
{
    // on and in view -> off; otherwise -> on AND in view (it used to switch on / off behind EDIT, IR, the player,
    // ROOT, DOUBLER or GLOBAL, so nothing seemed to happen - tester 2026-10-28)
    if (proc.isFrankensteinOn() && content.frankenstein.isVisible())
    {
        proc.setFrankenstein(false);
        timerCallback();
        return;
    }
    proc.setFrankenstein(true);
    rootOpen = false;
    doublerOpen = false;
    enhanceOpen = false;
    globalEqOpen = false;
    playerOpen = false;
    selected = -1;
    content.edit.setSlot(-1);
    content.ir.setSlot(-1);
    lastFrankOn = true;
    timerCallback();
}

void AmpsurdEditor::showGlobalEq(bool show)
{
    globalEqOpen = show;
    if (show)
    {
        rootOpen = false;
        doublerOpen = false;
        enhanceOpen = false;
        playerOpen = false;
        selected = -1;
        content.edit.setSlot(-1);
        content.ir.setSlot(-1);
    }
    timerCallback();
}

void AmpsurdEditor::selectSlot(int slot)
{
    selected = slot;
    if (slot >= 0)
    {
        globalEqOpen = false;
        rootOpen = false;
        doublerOpen = false;
        enhanceOpen = false;
        playerOpen = false;
        content.ir.setSlot(-1);
    }
    content.edit.setSlot(slot);
    timerCallback();
}

bool AmpsurdEditor::isVideoWorkPending() const
{
    return content.playerPanel != nullptr && content.playerPanel->videoWorkPending();
}

void AmpsurdEditor::endVideoTakeForQuit()
{
    if (content.playerPanel != nullptr) content.playerPanel->endVideoTakeForQuit();
}

bool AmpsurdEditor::isPlayerShown() const
{
    return playerDocked ? playerOpen : recorderWindow != nullptr && recorderWindow->isVisible();
}

void AmpsurdEditor::setPlayerDocked(bool docked)
{
    if (!content.playerPanel || docked == playerDocked) return;
    const bool shown = isPlayerShown();
    showPlayer(false);
    playerDocked = docked;
    content.playerPanel->setDocked(docked);
    {
        juce::PropertiesFile::Options o;
        o.applicationName = "AMPSURD";
        o.filenameSuffix = ".settings";
        o.osxLibrarySubFolder = "Application Support";
        juce::PropertiesFile pf(o);
        pf.setValue("recorderDocked", docked);
        pf.saveIfNeeded();
    }
    if (shown) showPlayer(true);
}

void AmpsurdEditor::showPlayer(bool show)
{
    if (!content.playerPanel) return;
    if (!playerDocked)
    {
        // the RECORDER window (owner 2026-12-30): the main window keeps the amps and GLOBAL in the centre
        playerOpen = false;
        if (show)
        {
            if (recorderWindow == nullptr)
            {
                recorderWindow = std::make_unique<RecorderWindow>(*content.playerPanel, [this] {
                    juce::MessageManager::callAsync([sp = juce::Component::SafePointer<AmpsurdEditor>(this)] { if (sp != nullptr) sp->showPlayer(false); });
                });
            }
            recorderWindow->setVisible(true);
            recorderWindow->toFront(true);
            content.playerPanel->setVisible(true);
            content.playerPanel->refresh();
            content.playerPanel->setWantsKeyboardFocus(true);
            content.playerPanel->grabKeyboardFocus(); // R / Ctrl+R / Space work there too
        }
        else if (recorderWindow != nullptr)
        {
            recorderWindow->release(); // the panel goes back to the main window (hidden)
            recorderWindow.reset();
            content.addChildComponent(*content.playerPanel);
            content.resized();
        }
        timerCallback();
        return;
    }
    playerOpen = show;
    if (show)
    {
        selected = -1;
        globalEqOpen = false;
        rootOpen = false;
        doublerOpen = false;
        enhanceOpen = false;
        content.edit.setSlot(-1);
        content.ir.setSlot(-1);
    }
    timerCallback();
}

void AmpsurdEditor::showIr(int slot)
{
    content.edit.setSlot(-1);
    globalEqOpen = false;
    if (slot >= 0) playerOpen = false;
    selected = slot;
    content.ir.setSlot(slot);
    timerCallback();
}

void AmpsurdEditor::timerCallback()
{
    {
        // the window thread got stuck (owner 2026-11-29: STOP did not react during a long video take): say so in
        // the log, with what was going on, so the next report shows it
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (lastTickMs > 0.0 && now - lastTickMs > 2000.0)
        {
            juce::String what;
            if (content.playerPanel != nullptr && content.playerPanel->isVideoTakeRunning()) what = " - during a video take";
            else if (content.playerPanel != nullptr && content.playerPanel->videoWorkPending()) what = " - while a video was being saved";
            proc.getEventLog().add("Window", "AMPSURD's window did not respond for " + juce::String((now - lastTickMs) / 1000.0, 1)
                                                 + " s (clicks and keys waited)" + what);
        }
        lastTickMs = now;
    }
    proc.expireEqClipboard(); // an unused EQ copy ends after 20 s
    if (content.cabIrs.isVisible() && proc.getSlotStatus(content.cabIrs.getSlot()).state == AmpsurdProcessor::SlotState::empty)
        content.cabIrs.close(); // its amp was removed
    if (content.ir.getSlot() >= 0 && proc.getSlotStatus(content.ir.getSlot()).state == AmpsurdProcessor::SlotState::empty)
        content.ir.setSlot(-1); // the slot was emptied
    if (selected >= 0 && content.edit.getSlot() < 0 && content.ir.getSlot() < 0)
        selected = -1; // the edited capture was removed
    const bool irOpen = content.ir.getSlot() >= 0;
    for (int s = 0; s < AmpsurdProcessor::kNumSlots; ++s)
        content.slots[(size_t) s]->refresh(s == selected, irOpen);
    content.edit.refresh();
    content.ir.setVisible(irOpen);
    if (irOpen) content.ir.refresh();
    const bool editing = content.edit.getSlot() >= 0 || irOpen;
    const bool playerView = playerDocked && !editing && playerOpen && content.playerPanel != nullptr;
    const bool inWindow = !playerDocked && recorderWindow != nullptr && recorderWindow->isVisible();
    {
        // switching Frankenstein on shows it (closes ROOT and GLOBAL)
        const bool frankNow = proc.isFrankensteinOn();
        if (frankNow && !lastFrankOn) { rootOpen = false; doublerOpen = false; enhanceOpen = false; globalEqOpen = false; }
        lastFrankOn = frankNow;
    }
    const bool frankOn = proc.isFrankensteinOn();
    const bool rootView = !editing && !playerView && rootOpen;
    const bool doublerView = !editing && !playerView && !rootView && doublerOpen;
    const bool enhanceView = !editing && !playerView && !rootView && !doublerView && enhanceOpen;
    const bool frank = !editing && !playerView && !rootView && !doublerView && !enhanceView && frankOn && !globalEqOpen;
    const bool global = !editing && !playerView && !rootView && !doublerView && !enhanceView && !frank; // the default view
    if (content.playerPanel)
    {
        content.playerPanel->setVisible(playerView || inWindow);
        if (playerView || inWindow) content.playerPanel->refresh();
        else
        {
            content.playerPanel->backgroundTick(); // a video take stopped with the panel closed is saved too
        }
        // the button shows a recording even while the panel is closed (blinks)
        auto* pl = proc.getPlayer();
        const bool rec = pl->getState() == PlayerRecorder::State::recording;
        const bool blink = (juce::Time::getMillisecondCounter() / 500) % 2 == 0;
        const juce::String t = rec ? juce::String::charToString((juce::juce_wchar) 0x25CF) + " REC  " + juce::String((int) pl->getPositionSeconds() / 60) + ":"
                                         + juce::String((int) pl->getPositionSeconds() % 60).paddedLeft('0', 2)
                                   : juce::String("PLAYER / REC");
        if (content.playerButton.getButtonText() != t) content.playerButton.setButtonText(t);
        const bool lit = (rec && blink) || pl->getState() == PlayerRecorder::State::playing;
        if ((bool) content.playerButton.getProperties().getWithDefault("lit", false) != lit)
        {
            content.playerButton.getProperties().set("lit", lit);
            content.playerButton.repaint();
        }
        content.playerButton.setToggleState(playerView || inWindow, juce::dontSendNotification);
    }
    content.edit.setVisible(content.edit.getSlot() >= 0);
    content.globalEq.setVisible(global);
   #if AMPSURD_ROOT
    content.root.setVisible(rootView);
    if (rootView) content.root.refresh();
   #else
    juce::ignoreUnused(rootView);
   #endif
   #if AMPSURD_DOUBLER
    content.doubler.setVisible(doublerView);
    if (doublerView) content.doubler.refresh();
   #else
    juce::ignoreUnused(doublerView);
   #endif
    content.enhance.setVisible(enhanceView);
    if (enhanceView) content.enhance.refresh();
    content.frankenstein.setVisible(frank);
    content.globalEqButton.setVisible(frank); // Frankenstein view: the way to GLOBAL
    content.globalEq.setCloseVisible(frankOn); // GLOBAL while Frankenstein is on: CLOSE returns to it
    proc.setTunerVisible(global);
    if (global)
        content.globalEq.refresh();
    else if (frank)
        content.frankenstein.refresh();
    content.globalEqButton.refresh();
    const double cpu = proc.getCpuLoadPercent();
    cpuAverage = cpuAverage < 0.0 ? cpu : cpuAverage + (cpu - cpuAverage) * 0.05; // ~0.7 s average at 30 Hz
    const auto now = juce::Time::getMillisecondCounter();
    if (now - cpuShownAt >= 1000)
    {
        cpuShownAt = now;
        const int drops = proc.getDropoutCount();
        content.footer.setCpuText((drops > 0 ? "DROPOUTS " + juce::String(drops) + "   " : juce::String())
                                  + "CPU " + juce::String(juce::roundToInt(cpuAverage)) + "%");
        content.footer.setTooltip(drops > 0 ? "DROPOUTS: how many times the audio was late since start - each one is a short click "
                                              "(the computer or the audio driver did not keep up). Click: the log - what was going on at each "
                                              "one and the likely cause."
                                            : juce::String("Click: the log (dropouts and problems)"));
    }
    content.master.refresh();
    content.header.refresh();

    // dragon: one head per slot - asleep (empty), awake (capture loaded), red eye (SOLO or EDIT)
    {
        std::array<int, 5> st {};
        for (int s = 0; s < AmpsurdProcessor::kNumSlots; ++s)
        {
            const bool loaded = proc.getSlotStatus(s).state == AmpsurdProcessor::SlotState::loaded;
            const bool solo = proc.params.getRawParameterValue(AmpsurdProcessor::slotParamId(s, "solo"))->load() > 0.5f;
            const bool edit = content.edit.getSlot() == s || content.ir.getSlot() == s;
            st[(size_t) s] = !loaded ? ampsurd::ui::DragonLayer::asleep : (solo || edit) ? ampsurd::ui::DragonLayer::redEye : ampsurd::ui::DragonLayer::awake;
        }
        const bool show = proc.isDragonShown();
        if (content.dragon.setStates(st) || show != content.showDragon)
        {
            content.showDragon = show;
            content.repaint();
        }
    }
    // standalone: take the keyboard focus whenever nothing else has it (typing a value keeps it) - but ONLY while
    // AMPSURD's own window is the active one. Grabbing it while a file dialog (Save as, Import pack, LOAD NAM), a name
    // prompt or the camera window was in front made macOS give the keys back to AMPSURD every 30 ms: the dialog could
    // not be typed into or browsed (Mac tester 2026-10-30, standalone only - the plugin has no player, so no grab).
    if (proc.getPlayer() != nullptr && isShowing() && juce::Component::getCurrentlyFocusedComponent() == nullptr
        && juce::ModalComponentManager::getInstance()->getNumModalComponents() == 0 && juce::Process::isForegroundProcess())
        if (auto* peer = getPeer(); peer != nullptr && peer->isFocused())
            grabKeyboardFocus();
}
