#include "CameraWindow.h"

#include "Theme.h"
#include "../player/VideoTools.h"

#include <algorithm>
#include <utility>

namespace ampsurd::ui
{
using namespace colours;

namespace
{
juce::PropertiesFile::Options settingsOptions()
{
    juce::PropertiesFile::Options o;
    o.applicationName = "AMPSURD"; o.filenameSuffix = ".settings"; o.osxLibrarySubFolder = "Application Support";
    return o;
}
} // namespace

// ---------------------------------------------------------------------------------------------
ScreenBoxView::ScreenBoxView(ScreenCapture& s, bool frame) : screen(s), frameOnly(frame)
{
    setOpaque(!frameOnly);
    setRepaintsOnMouseActivity(false);
    setTooltip(frameOnly ? "The camera picture (SWAP is on). Drag it to move it, drag its lower right corner to change its size. "
                           "SCREEN BOX shows / hides it, SWAP puts the camera back large - also while recording"
                         : "The screen you record. Drag it to move it, drag its lower right corner to change its size. "
                           "SCREEN BOX shows / hides it - also while recording");
    startTimerHz(15);
}

void ScreenBoxView::timerCallback()
{
    if (frameOnly) return;
    if (screen.getFrameCount() != shownFrame) { shownFrame = screen.getFrameCount(); repaint(); }
}

void ScreenBoxView::paint(juce::Graphics& g)
{
    auto r = getLocalBounds();
    if (frameOnly)
    {
        // SWAP: the camera picture is underneath - only the frame (as in the saved video) and the corner
        g.setColour(juce::Colour(0xffd6d6d6));
        g.drawRect(r, 2);
        g.setColour(juce::Colours::white.withAlpha(0.85f));
        for (int i = 0; i < 3; ++i)
            g.drawLine((float) getWidth() - 4.0f - (float) i * 4.0f, (float) getHeight() - 3.0f, (float) getWidth() - 3.0f,
                       (float) getHeight() - 4.0f - (float) i * 4.0f, 1.2f);
        return;
    }
    g.fillAll(juce::Colour(0xffd6d6d6)); // the light frame (as in the saved video)
    r.reduce(2, 2);
    g.setColour(juce::Colours::black);
    g.fillRect(r);
    const auto img = screen.latestFrame();
    if (img.isValid())
    {
        g.setImageResamplingQuality(juce::Graphics::mediumResamplingQuality);
        g.drawImageWithin(img, r.getX(), r.getY(), r.getWidth(), r.getHeight(), juce::RectanglePlacement::centred);
    }
    else
    {
        g.setColour(textFaint);
        g.setFont(Fonts::get().regular(11.0f));
        g.drawFittedText("waiting for the screen...", r.reduced(6), juce::Justification::centred, 2);
    }
    // the resize corner
    g.setColour(juce::Colours::white.withAlpha(0.85f));
    for (int i = 0; i < 3; ++i)
        g.drawLine((float) getWidth() - 4.0f - (float) i * 4.0f, (float) getHeight() - 3.0f, (float) getWidth() - 3.0f,
                   (float) getHeight() - 4.0f - (float) i * 4.0f, 1.2f);
}

void ScreenBoxView::mouseMove(const juce::MouseEvent& e)
{
    setMouseCursor(inCorner(e.getPosition()) ? juce::MouseCursor::BottomRightCornerResizeCursor : juce::MouseCursor::DraggingHandCursor);
}

void ScreenBoxView::mouseDown(const juce::MouseEvent& e)
{
    downPos = e.getScreenPosition();
    downBounds = getBounds();
    resizing = inCorner(e.getPosition());
}

void ScreenBoxView::mouseDrag(const juce::MouseEvent& e)
{
    const auto d = e.getScreenPosition() - downPos;
    const auto lim = limits ? limits() : getParentMonitorArea();
    auto b = downBounds;
    if (resizing)
    {
        // keeps the box's proportions (the screen's; SWAP: the camera's) and stays on the camera picture
        double aspect = this->aspect ? this->aspect() : 0.0;
        if (aspect <= 0.0)
        {
            const auto img = frameOnly ? juce::Image() : screen.latestFrame();
            aspect = img.isValid() ? (double) img.getWidth() / juce::jmax(1, img.getHeight()) : 16.0 / 9.0;
        }
        int w = juce::jlimit(60, juce::jmax(60, lim.getRight() - b.getX()), downBounds.getWidth() + d.x);
        int h = (int) std::lround(w / aspect);
        if (b.getY() + h > lim.getBottom()) { h = juce::jmax(34, lim.getBottom() - b.getY()); w = (int) std::lround(h * aspect); }
        b.setSize(w, h);
    }
    else
    {
        b.setPosition(downBounds.getPosition() + d);
        b = b.constrainedWithin(lim);
    }
    setBounds(b);
    if (onMoved) onMoved(false);
}

void ScreenBoxView::mouseUp(const juce::MouseEvent&)
{
    if (onMoved) onMoved(true);
}

void ScreenPictureView::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colours::black);
    const auto img = screen.latestFrame();
    if (img.isValid())
    {
        g.setImageResamplingQuality(juce::Graphics::mediumResamplingQuality);
        g.drawImageWithin(img, 0, 0, getWidth(), getHeight(), juce::RectanglePlacement::centred);
    }
}

// ---------------------------------------------------------------------------------------------
CameraView::CameraView(VideoCapture& c, ScreenCapture& sc, PlayerRecorder& p) : screen(sc), camera(c), player(p)
{
    setOpaque(true);
    {
        juce::PropertiesFile pf(settingsOptions());
        // in parts of the camera picture since 2026-12-13 ("screenBoxRect" was in parts of the window's preview area)
        const auto saved = juce::Rectangle<float>::fromString(pf.getValue("screenBoxPic"));
        if (saved.getWidth() > 0.05f && saved.getWidth() <= 1.0f) boxRect = saved;
        inScreenRec = pf.getBoolValue("videoWindowInScreenRec", false);
    }
    addAndMakeVisible(inRecButton);
    inRecButton.setClickingTogglesState(false);
    inRecButton.setWantsKeyboardFocus(false);
    inRecButton.setToggleState(inScreenRec, juce::dontSendNotification);
    inRecButton.setTooltip("IN SCREEN REC: on = this camera window is seen in screen recordings (AMPSURD's SCREEN and, on Windows, "
                           "also OBS and other recorders). Off (default) = it is left out while a SCREEN is chosen, so the screen "
                           "recording does not show the window inside itself");
    inRecButton.onClick = [this] {
        inScreenRec = !inScreenRec;
        inRecButton.setToggleState(inScreenRec, juce::dontSendNotification);
        juce::PropertiesFile pf(settingsOptions());
        pf.setValue("videoWindowInScreenRec", inScreenRec);
        pf.saveIfNeeded();
        applyScreenRecVisibility();
        setStatus(inScreenRec ? juce::String("IN SCREEN REC on: this window is seen in screen recordings.")
                              : juce::String("IN SCREEN REC off: this window is left out of screen recordings while a SCREEN is chosen."));
    };
    addChildComponent(bigScreen); // first: behind the camera picture
    addAndMakeVisible(screenBox);
    screenBox.setTooltip("SCREEN: record a screen of this computer as well (shown in a box over the camera picture). "
                         "The camera window itself is left out of the screen recording unless IN SCREEN REC is on");
    screenBox.onChange = [this] { chooseScreen(screenBox.getSelectedId() - 2); };
    addAndMakeVisible(boxButton);
    boxButton.setClickingTogglesState(false);
    boxButton.setWantsKeyboardFocus(false);
    boxButton.setTooltip("SCREEN BOX: show or hide the screen in the video - any time, also while recording");
    boxButton.onClick = [this] { setBoxShown(!boxShown); };
    addAndMakeVisible(swapButton);
    swapButton.setClickingTogglesState(false);
    swapButton.setWantsKeyboardFocus(false);
    swapButton.setTooltip("SWAP: the screen large and the camera in the box - or back. Any time, also while recording: the saved video follows");
    swapButton.onClick = [this] { setSwapped(!swapped); };
    addAndMakeVisible(boxSizeBox);
    boxSizeBox.addItem("BOX: S", 1);
    boxSizeBox.addItem("BOX: M", 2);
    boxSizeBox.addItem("BOX: L", 3);
    boxSizeBox.setTooltip("The size of the box: S, M or L (a quarter, a third or half of the camera picture's width). "
                          "Dragging the box's corner sets any other size. Any time, also while recording");
    boxSizeBox.onChange = [this] { if (boxSizeBox.getSelectedId() > 0) setBoxSize(boxSizeBox.getSelectedId() - 1); };
    showBoxSize();

    seekBar.setSliderStyle(juce::Slider::LinearHorizontal);
    seekBar.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    seekBar.setRange(0.0, 1.0, 0.0);
    seekBar.setWantsKeyboardFocus(false);
    seekBar.setEnabled(false);
    seekBar.setPopupDisplayEnabled(false, false, nullptr);
    seekBar.setTooltip("Where the video is. Click or drag to go to any place in it (also before PLAY: PLAY starts there)");
    seekBar.onValueChange = [this] {
        // dragging: the picture follows (a few times a second); the sound joins at the end of the drag
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (seekBar.isMouseButtonDown() && now - lastScrubMs > 120.0) { lastScrubMs = now; seekTo(seekBar.getValue(), false); }
    };
    seekBar.onDragEnd = [this] { seekTo(seekBar.getValue(), true); };
    addAndMakeVisible(seekBar);
    listScreens();
    addAndMakeVisible(cameraBox);
    cameraBox.setTooltip("The camera that films you while you record a VIDEO take - it can be changed during a take too (the old camera "
                         "records until the new one takes over)");
    cameraBox.setTextWhenNothingSelected("Choose a camera");
    cameraBox.onChange = [this] {
        const int i = cameraBox.getSelectedItemIndex();
        if (i >= 0 && (i != camera.getOpenIndex() || !camera.isOpen())) message = openCamera(i);
        repaint();
    };
    addAndMakeVisible(sizeBox);
    sizeBox.setTextWhenNothingSelected("SIZE: AUTO");
    sizeBox.onChange = [this] {
        const int id = sizeBox.getSelectedId();
        if (id <= 0 || lastCameraIndex < 0 || camera.isRecording()) return;
        const auto name = cameraBox.getItemText(lastCameraIndex);
        const auto size = id >= 2 ? sizeChoices[id - 2] : juce::String();
        if (size == preferredSizeFor(name) && camera.isOpen()) return;
        {
            juce::PropertiesFile pf(settingsOptions());
            pf.setValue("videoCameraSize_" + name, size);
            pf.saveIfNeeded();
        }
        if (camera.onInfo) camera.onInfo("Camera \"" + name + "\": SIZE " + (size.isEmpty() ? juce::String("AUTO") : size) + " chosen");
        message = openCamera(lastCameraIndex); // opens it again with that size
        repaint();
    };
    camera2Box.setTooltip("CAMERA 2: a second camera that films with the first one during a VIDEO take. Afterwards drag across the VIDEO "
                          "lane in the player and choose \"Show CAM 2 here\" where you want its picture.");
    camera2Box.setTextWhenNothingSelected("CAMERA 2: off");
    camera2Box.onChange = [this] { openCamera2(camera2Box.getSelectedId() - 2); };

    offsetSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    offsetSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 70, 20);
    offsetSlider.setRange(-500.0, 500.0, 1.0);
    offsetSlider.setTextValueSuffix(" ms");
    offsetSlider.setDoubleClickReturnValue(true, 0.0);
    juce::PropertiesFile pf(settingsOptions());
    offsetSlider.setValue(pf.getDoubleValue("videoOffsetMs", 0.0), juce::dontSendNotification);
    player.setVideoOffsetMs((float) offsetSlider.getValue());
    offsetSlider.onValueChange = [this] {
        player.setVideoOffsetMs((float) offsetSlider.getValue());
        juce::PropertiesFile f(settingsOptions());
        f.setValue("videoOffsetMs", offsetSlider.getValue());
        f.saveIfNeeded();
    };
    offsetSlider.setTooltip("If the picture and the sound of saved videos are not together: + moves the sound later, - earlier. "
                            "Applies when saving (also to takes already recorded). Double-click: 0");
    addAndMakeVisible(offsetSlider);

    addAndMakeVisible(recButton);
    recButton.setTooltip("Starts a video take at the playhead - where the vertical line is in the player's timeline (with count-in if it is on), recording the armed tracks. Press again to stop. "
                         "Keys: R or Ctrl+R start, Space stops");
    recButton.onClick = [this] { if (onRec) onRec(); };
    for (int t = 0; t < 2; ++t)
    {
        auto& b = armButtons[t];
        b.getProperties().set("redWhenOn", true);
        b.setTooltip("ARM: this track is recorded by REC. While recording: switches this track's recording on / off from here on (the other track goes on)");
        b.setButtonText(juce::String(player.isArmed(t) ? "ARMED: " : "ARM ") + PlayerRecorder::trackName(t, player.isTwoPlayers()));
        b.setToggleState(player.isArmed(t), juce::dontSendNotification);
        b.onClick = [this, t] { if (onArm) onArm(t); };
        addAndMakeVisible(b);
    }
    listenButton.setTooltip("INPUT 2 on the speakers (LISTEN) or not (MUTED - a microphone would feed back). It is recorded either way when armed");
    listenButton.setButtonText(player.isInput2Listen() ? "INPUT 2: LISTEN" : "INPUT 2: MUTED");
    listenButton.onClick = [this] { if (onListen) onListen(); };
    addAndMakeVisible(listenButton);
    addAndMakeVisible(playButton);
    playButton.setTooltip("Plays the video take with AMPSURD's sound (the same as the saved video will have). Again: stop");
    playButton.onClick = [this] { if (playingBack) stopPlayback(); else startPlayback(); };
    addAndMakeVisible(showButton);
    showButton.setTooltip("Shows the saved video chosen in WATCH (or the last saved one) in Explorer / Finder");
    showButton.onClick = [this] {
        const auto f = selectedSavedVideo();
        if (f.existsAsFile()) f.revealToUser();
        else if (onShowFile) onShowFile();
    };
    addAndMakeVisible(soundBox);
    soundBox.addItem("WITH BACKING", 1);
    soundBox.addItem("WITHOUT BACKING", 2);
    soundBox.setSelectedId(1, juce::dontSendNotification);
    soundBox.setTooltip("The sound of the saved videos: your recorded tracks with the backing track, or without it (every take is saved automatically)");
    soundBox.onChange = [this] { if (onSoundChoice) onSoundChoice(soundBox.getSelectedId()); };
    addAndMakeVisible(watchBox);
    watchBox.setTooltip("What PLAY shows here: the last take (with AMPSURD's sound, before or after saving) or one of your saved videos");
    watchBox.onChange = [this] { stopPlayback(); seekStart = -1.0; };
    refreshVideoList();

    listCameras();
    if (!VideoCapture::isSupported()) message = "Video recording is not available on this system.";
    else if (cameraBox.getNumItems() == 0) message = "No camera found. Connect one and open this window again.";
    else
    {
        // the camera used last time, else the first one
        const auto last = pf.getValue("videoCamera");
        int index = 0;
        for (int i = 0; i < cameraBox.getNumItems(); ++i)
            if (cameraBox.getItemText(i) == last) index = i;
        cameraBox.setSelectedItemIndex(index, juce::dontSendNotification);
        message = openCamera(index);
    }
    // the screen used last time (SCREEN BOX), if it is still there
    {
        const auto lastScreen = pf.getValue("videoScreen");
        for (int i = 1; i < screenBox.getNumItems() && lastScreen.isNotEmpty(); ++i)
            if (screenBox.getItemText(i) == lastScreen) { screenBox.setSelectedItemIndex(i, juce::dontSendNotification); chooseScreen(i - 1); }
    }

    // RECORD / EDIT tabs and the video editor (owner 2026-12-05)
    for (auto* b : { &recordTab, &editTab, &clipsTab })
    {
        b->setClickingTogglesState(false);
        b->setWantsKeyboardFocus(false);
        addAndMakeVisible(*b);
    }
    recordTab.setTooltip("RECORD: the camera, the screen box and REC");
    editTab.setTooltip("EDIT: the video editor - watch the take, cut parts out, re-film them, show another picture, save the MP4");
    recordTab.onClick = [this] { setTab(0); };
    editTab.onClick = [this] { setTab(1); };
    clipsTab.setTooltip("CLIPS: saved videos on a timeline - split (S), move, fade in / out, save a new MP4");
    clipsTab.onClick = [this] { setTab(2); };
    clipEditor = std::make_unique<ClipEditor>(player);
    addChildComponent(*clipEditor);
    clipEditor->onUndo = [this] { if (onUndo) onUndo(); };
    clipEditor->onRedo = [this] { if (onRedo) onRedo(); };
    clipEditor->canUndo = [this] { return canUndo && canUndo(); };
    clipEditor->canRedo = [this] { return canRedo && canRedo(); };
    clipEditor->onLog = [this](const juce::String& s) { if (camera.onInfo) camera.onInfo(s); };
    clipEditor->mayPlay = [this] {
        const auto st = player.getState();
        return !camera.isRecording() && !player.isBusy() && st != PlayerRecorder::State::recording && st != PlayerRecorder::State::pausedRec;
    };
    editor = std::make_unique<VideoEditor>(player);
    addChildComponent(*editor);
    auto& ed = *editor;
    ed.onPlay = [this](double from) {
        if (playingBack) stopPlayback();
        watchBox.setSelectedId(1, juce::dontSendNotification); // the take (with its edits), not a saved video
        seekStart = from;
        startPlayback();
    };
    ed.onStop = [this] { stopPlayback(); };
    ed.isPlaying = [this] { return playingBack && !playingFile; };
    ed.playPosition = [this] { return playingBack ? videoNow() : editor->getPlayhead(); };
    ed.onSeekWhilePlaying = [this](double v) { seekTo(v, true); };
    ed.onRefilm = [this](double a, double b, bool ws) {
        if (onEditRefilm && onEditRefilm(a, b, ws)) { setTab(0); returnToEdit = true; } // the camera's picture while it films
    };
    ed.onAddVideo = [this](double a, double b) { if (onEditAddVideo) onEditAddVideo(a, b); };
    ed.onSave = [this] { if (onEditSave) onEditSave(); };
    ed.onUndo = [this] { if (onUndo) onUndo(); };
    ed.onRedo = [this] { if (onRedo) onRedo(); };
    ed.canUndo = [this] { return canUndo && canUndo(); };
    ed.canRedo = [this] { return canRedo && canRedo(); };
    ed.canSave = [this] { return canSave && canSave(); };
    setTab(0);
}

juce::Rectangle<int> CameraView::playArea() const
{
    if (tab == 1 && editor != nullptr) return editor->pictureArea() + editor->getPosition();
    return previewArea;
}

void CameraView::setTab(int t)
{
    if (t >= 1 && camera.isRecording()) { setStatus(juce::String(t == 1 ? "EDIT" : "CLIPS") + ": after the take (press STOP first)."); t = 0; }
    const bool changed = t != tab;
    if (changed && playingBack) stopPlayback();
    tab = t;
    recordTab.setToggleState(tab == 0, juce::dontSendNotification);
    editTab.setToggleState(tab == 1, juce::dontSendNotification);
    clipsTab.setToggleState(tab == 2, juce::dontSendNotification);
    const bool rec = tab == 0;
    for (juce::Component* c : { (juce::Component*) &cameraBox, (juce::Component*) &sizeBox, (juce::Component*) &inRecButton, (juce::Component*) &screenBox,
                                (juce::Component*) &boxButton, (juce::Component*) &swapButton, (juce::Component*) &boxSizeBox, (juce::Component*) &seekBar,
                                (juce::Component*) &offsetSlider, (juce::Component*) &recButton, (juce::Component*) &armButtons[0],
                                (juce::Component*) &armButtons[1], (juce::Component*) &listenButton, (juce::Component*) &playButton,
                                (juce::Component*) &showButton, (juce::Component*) &soundBox, (juce::Component*) &watchBox })
        c->setVisible(rec);
    camera2Box.setVisible(rec && camera2 != nullptr);
    if (editor != nullptr) editor->setVisible(tab == 1);
    if (clipEditor != nullptr) clipEditor->setVisible(tab == 2);
    if (changed && !rec)
    {
        returnToEdit = false;
        // the editor needs room: the window grows (never shrinks), within the screen
        if (auto* w = dynamic_cast<juce::DocumentWindow*>(getTopLevelComponent()); w != nullptr && !w->isFullScreen() && !w->isMinimised())
        {
            const int wantW = 880, wantH = 800;
            if (w->getWidth() < wantW || w->getHeight() < wantH)
            {
                auto b = w->getBounds().withSize(juce::jmax(w->getWidth(), wantW), juce::jmax(w->getHeight(), wantH));
                if (const auto* d = juce::Desktop::getInstance().getDisplays().getDisplayForRect(w->getBounds()))
                    b = b.constrainedWithin(d->userArea);
                w->setBounds(b);
            }
        }
    }
    if (auto* w = dynamic_cast<juce::DocumentWindow*>(getTopLevelComponent()); w != nullptr && !camera.isRecording()) w->setName(windowTitle());
    resized();
    if (tab == 1 && editor != nullptr) { editor->refresh(); editor->setPosition(editor->getPlayhead()); }
    if (tab == 2 && clipEditor != nullptr) clipEditor->grabKeyboardFocus();
    repaint();
}

void CameraView::openEditor(double videoSeconds)
{
    setTab(1);
    if (tab == 1 && editor != nullptr) editor->setPosition(videoSeconds);
}

void CameraView::refilmDone()
{
    if (!returnToEdit) return;
    returnToEdit = false;
    setTab(1);
}

CameraView::~CameraView()
{
    preview2.reset();
    boxView.reset();
    screen.close();
}

void CameraView::listScreens()
{
    screenBox.clear(juce::dontSendNotification);
    screenBox.addItem("NO SCREEN", 1);
    if (!ScreenCapture::isSupported())
    {
        screenBox.setTooltip("Recording a screen is not available on this system (Windows 10 / 11, macOS 12.3 or newer)");
        screenBox.setSelectedId(1, juce::dontSendNotification);
        screenBox.setEnabled(false);
        boxButton.setEnabled(false);
        return;
    }
    const auto names = ScreenCapture::screens();
    for (int i = 0; i < names.size(); ++i) screenBox.addItem(names[i], i + 2);
    screenBox.setSelectedId(screen.isOpen() ? screen.getOpenIndex() + 2 : 1, juce::dontSendNotification);
}

void CameraView::chooseScreen(int index)
{
    if (screen.isRecording()) return; // the combo is disabled while it records
    if (index < 0)
    {
        setSwapped(false);
        setBoxShown(false);
        screen.close();
        juce::PropertiesFile pf(settingsOptions());
        pf.setValue("videoScreen", juce::String());
        pf.saveIfNeeded();
        boxButton.setToggleState(false, juce::dontSendNotification);
        repaint();
        return;
    }
    const auto err = screen.open(index);
    if (err.isNotEmpty())
    {
        setStatus(err);
        screenBox.setSelectedId(1, juce::dontSendNotification);
        return;
    }
    excludedPeer = nullptr; // refresh() sets the camera window's place in this screen's recording (IN SCREEN REC)
    {
        juce::PropertiesFile pf(settingsOptions());
        pf.setValue("videoScreen", screenBox.getText());
        pf.saveIfNeeded();
    }
    setBoxShown(true);
    // a video take running: the screen is recorded from now on (its place in time is known)
    if (camera.isRecording() && !screen.isRecording())
    {
        const auto e = screen.startRecording(player.getRecordingsFolder().getChildFile("Takes"));
        if (e.isNotEmpty()) setStatus(e);
    }
}

void CameraView::setBoxShown(bool on)
{
    if (on && !screen.isOpen()) { setStatus("Choose a SCREEN first (next to CAMERA)."); on = false; }
    boxShown = on;
    boxButton.setToggleState(on, juce::dontSendNotification);
    if (on && boxView == nullptr)
    {
        boxView = std::make_unique<ScreenBoxView>(screen, swapped);
        boxView->onMoved = [this](bool finished) { boxMoved(finished); };
        boxView->aspect = [this] { return boxAspect(); };
       #if JUCE_MAC
        // a small window of its own, above the camera preview (a native view)
        boxView->addToDesktop(juce::ComponentPeer::windowIsTemporary | juce::ComponentPeer::windowIgnoresKeyPresses);
        boxView->setAlwaysOnTop(true);
        boxView->limits = [this] { return localAreaToGlobal(cameraPictureArea()); };
       #else
        addChildComponent(*boxView);
        boxView->limits = [this] { return cameraPictureArea(); };
       #endif
        placeBox();
        if (!inScreenRec) screen.excludeWindow(boxView.get());
    }
    if (boxView != nullptr)
    {
        boxView->setVisible(on && !playingBack && isShowing());
        if (on) boxView->toFront(false);
    }
    layoutPictures();
    pushKey();
    repaint();
}

void CameraView::applyScreenRecVisibility()
{
    // hidden only while a SCREEN is chosen and IN SCREEN REC is off (Windows: hidden from every recorder then)
    auto* peer = getPeer();
    if (peer == nullptr) return;
    const int hide = screen.isOpen() && !inScreenRec ? 1 : 0;
    if (peer == excludedPeer && hide == appliedHidden) return;
    const bool newPeer = peer != excludedPeer;
    excludedPeer = peer;
    if (newPeer && hide == 0 && appliedHidden != 1) { appliedHidden = 0; return; } // a new window is seen anyway
    appliedHidden = hide;
    if (hide == 1)
    {
        screen.excludeWindow(getTopLevelComponent());
        if (boxView != nullptr) screen.excludeWindow(boxView.get());
    }
    else
    {
        screen.includeWindow(getTopLevelComponent());
        if (boxView != nullptr) screen.includeWindow(boxView.get());
    }
}

void CameraView::setSwapped(bool on)
{
    if (on && !screen.isOpen()) { setStatus("Choose a SCREEN first (next to CAMERA)."); on = false; }
    swapButton.setToggleState(on, juce::dontSendNotification);
    if (on == swapped) return;
    swapped = on;
    rebuildBox(); // the box shows the screen, or (SWAP) only its frame over the camera picture
    layoutPictures();
    pushKey();
    if (isShowing())
        setStatus(on ? juce::String("SWAP: the screen large, you in the box (SCREEN BOX hides you).") : juce::String("The camera large again, the screen in the box."));
    repaint();
}

void CameraView::rebuildBox()
{
    if (boxView == nullptr) return;
    screen.excludeWindow(nullptr);
    boxView.reset();
    if (boxShown) { boxShown = false; setBoxShown(true); }
}

double CameraView::cameraAspect() const
{
    if (testPictureAspect > 0.0) return testPictureAspect;
    const double a = camera.getPictureAspect();
    if (a > 0.2 && a < 5.0) return a;
    return previewArea.getHeight() > 0 ? (double) previewArea.getWidth() / previewArea.getHeight() : 16.0 / 9.0;
}

juce::Rectangle<int> CameraView::cameraPictureArea() const
{
    // the camera picture as the preview shows it: fitted into the preview area and centred (black bars beside it).
    // The box lives on this picture (owner 2026-12-13): resizing the window never changes the box against the picture,
    // and it cannot sit on the bars, which the saved video does not have.
    if (previewArea.isEmpty()) return previewArea;
    const double a = cameraAspect();
    auto r = previewArea.toDouble();
    if (r.getWidth() / r.getHeight() > a) r = r.withSizeKeepingCentre(r.getHeight() * a, r.getHeight());
    else r = r.withSizeKeepingCentre(r.getWidth(), r.getWidth() / a);
    return r.toNearestInt().getIntersection(previewArea);
}

double CameraView::boxAspect() const
{
    if (swapped) return cameraAspect(); // SWAP: the camera picture is in the box
    const auto img = screen.latestFrame();
    return img.isValid() ? (double) img.getWidth() / juce::jmax(1, img.getHeight()) : 16.0 / 9.0;
}

juce::Rectangle<int> CameraView::boxBoundsLocal() const
{
    // x, y, width in parts of the camera picture; the height follows from the box's shape; always inside the picture
    const auto a = cameraPictureArea().toFloat();
    if (a.isEmpty()) return {};
    const double aspect = boxAspect();
    float w = boxRect.getWidth() * a.getWidth(), h = (float) (w / aspect);
    if (h > a.getHeight()) { h = a.getHeight(); w = (float) (h * aspect); }
    if (w > a.getWidth()) { w = a.getWidth(); h = (float) (w / aspect); }
    return juce::Rectangle<float>(a.getX() + boxRect.getX() * a.getWidth(), a.getY() + boxRect.getY() * a.getHeight(), w, h).toNearestInt()
        .constrainedWithin(a.toNearestInt());
}

juce::Rectangle<float> CameraView::normalisedBox() const
{
    const auto a = cameraPictureArea().toFloat();
    if (a.isEmpty()) return boxRect;
    const auto b = boxBoundsLocal().toFloat();
    return { (b.getX() - a.getX()) / a.getWidth(), (b.getY() - a.getY()) / a.getHeight(), b.getWidth() / a.getWidth(), b.getHeight() / a.getHeight() };
}

void CameraView::setBoxSize(int which)
{
    static const float widths[] = { 0.25f, 0.35f, 0.5f };
    const float w = widths[juce::jlimit(0, 2, which)];
    const auto a = cameraPictureArea().toFloat();
    const double aspect = boxAspect();
    const float hOld = a.isEmpty() ? boxRect.getHeight() : (float) (boxRect.getWidth() * a.getWidth() / aspect / a.getHeight());
    const float hNew = a.isEmpty() ? w : (float) (w * a.getWidth() / aspect / a.getHeight());
    // it grows / shrinks from the corner nearest to the picture's edge (a box in the lower right stays there)
    float x = boxRect.getX(), y = boxRect.getY();
    if (x + boxRect.getWidth() * 0.5f > 0.5f) x = x + boxRect.getWidth() - w;
    if (y + hOld * 0.5f > 0.5f) y = y + hOld - hNew;
    boxRect = { juce::jlimit(0.0f, juce::jmax(0.0f, 1.0f - w), x), juce::jlimit(0.0f, juce::jmax(0.0f, 1.0f - hNew), y), w, hNew };
    placeBox();
    if (swapped && preview != nullptr) preview->setBounds(boxBoundsLocal().reduced(2));
    if (camera.isRecording()) pushKey();
    boxSettled();
}

void CameraView::showBoxSize()
{
    static const float widths[] = { 0.25f, 0.35f, 0.5f };
    int id = 0;
    for (int i = 0; i < 3; ++i)
        if (std::abs(boxRect.getWidth() - widths[i]) < 0.006f) id = i + 1;
    if (id > 0) boxSizeBox.setSelectedId(id, juce::dontSendNotification);
    else { boxSizeBox.setSelectedId(0, juce::dontSendNotification); boxSizeBox.setText("BOX: CUSTOM", juce::dontSendNotification); }
}

void CameraView::layoutPictures()
{
    const bool show = !playingBack && tab == 0;
    if (swapped && screen.isOpen())
    {
        // SWAP: the screen fills the preview, the camera picture sits in the box (hidden with the box)
        bigScreen.setBounds(cameraPictureArea()); // the saved video's shape (the camera's), the screen fitted into it
        bigScreen.setVisible(show);
        bigScreen.toBack();
        if (preview != nullptr)
        {
            preview->setBounds(boxBoundsLocal().reduced(2));
            preview->setVisible(show && boxShown);
        }
    }
    else
    {
        bigScreen.setVisible(false);
        if (preview != nullptr)
        {
            preview->setBounds(previewArea);
            preview->setVisible(show);
        }
    }
    if (preview2 != nullptr) preview2->setVisible(!preview2Area.isEmpty() && show);
    if (boxView != nullptr && boxView->isVisible()) boxView->toFront(false);
}

void CameraView::placeBox()
{
    if (boxView == nullptr || previewArea.isEmpty()) return;
    auto b = boxBoundsLocal();
   #if JUCE_MAC
    b = localAreaToGlobal(b);
   #endif
    boxView->setBounds(b);
}

void CameraView::boxMoved(bool finished)
{
    if (boxView == nullptr || previewArea.isEmpty()) return;
    auto b = boxView->getBounds();
   #if JUCE_MAC
    b = getLocalArea(nullptr, b);
   #endif
    const auto a = cameraPictureArea().toFloat();
    if (a.isEmpty()) return;
    boxRect = { (b.getX() - a.getX()) / a.getWidth(), (b.getY() - a.getY()) / a.getHeight(), b.getWidth() / a.getWidth(), b.getHeight() / a.getHeight() };
    if (swapped && preview != nullptr) preview->setBounds(boxBoundsLocal().reduced(2)); // the camera picture moves with its box
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (camera.isRecording() && (finished || now - lastKeyMs > 100.0)) pushKey(); // moving while recording: ~10 steps a second
    if (finished) boxSettled();
}

void CameraView::boxSettled()
{
    showBoxSize();
    juce::PropertiesFile pf(settingsOptions());
    pf.setValue("screenBoxPic", boxRect.toString());
    pf.saveIfNeeded();
    if (!camera.isRecording() && onBoxMovedAfterTake) onBoxMovedAfterTake(normalisedBox());
}

void CameraView::beginTakeKeys()
{
    liveKeys.clear();
    pushKey();
}

void CameraView::pushKey()
{
    if (!camera.isRecording()) return;
    lastKeyMs = juce::Time::getMillisecondCounterHiRes();
    ampsurd::screen::BoxKey k;
    k.visible = boxShown && screen.isOpen();
    k.swapped = swapped && screen.isOpen();
    k.rect = normalisedBox(); // as it is shown (its height follows the picture's proportions)
    k.aspect = previewAspect(); // the area those units belong to (the window may change shape later)
    liveKeys.push_back({ juce::Time::currentTimeMillis(), k });
}

void CameraView::watchCamera()
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (!camera.isRecording())
    {
        if (cameraLost && notice.startsWith("CAMERA LOST"))
        {
            notice = {};
            noticeUntil = 0.0;
            if (editor != nullptr) editor->showNotice({}, 0.0, true);
            repaint();
        }
        cameraLost = false;
        return;
    }
    if (camera.isOpen())
    {
        cameraLost = false;
        return;
    }
    if (!cameraLost)
    {
        // the take goes on (screen, sound); the camera file ends here
        cameraLost = true;
        lostCameraName = camera.getOpenIndex() >= 0 && camera.getOpenIndex() < cameraBox.getNumItems() ? cameraBox.getItemText(camera.getOpenIndex())
                                                                                                     : cameraBox.getText();
        lostClock = juce::Time::getCurrentTime().formatted("%H:%M:%S");
        nextReconnectMs = now + 3000.0;
        if (preview != nullptr) preview->setVisible(false);
        showNotice("CAMERA LOST AT " + lostClock + " - the screen and the sound go on recording. Connect / switch on the camera: AMPSURD picks it up again",
                   24.0 * 3600.0, false);
        setStatus("The camera "" + lostCameraName + "" stopped at " + lostClock + " (disconnected or switched off - many cameras switch "
                  "themselves off after a while: check its power-saving / auto power off). The take goes on; the saved video shows the screen "
                  "(or black) where the camera has no picture. AMPSURD records with the camera again as soon as it is back.");
        if (camera.onInfo) camera.onInfo("Camera \"" + lostCameraName + "\" lost during the take at " + lostClock + " - the take goes on, looking for the camera every 3 s");
        return;
    }
    if (now < nextReconnectMs || lostCameraName.isEmpty()) return;
    nextReconnectMs = now + 3000.0;
    showNotice("CAMERA LOST AT " + lostClock + " - the screen and the sound go on recording. Connect / switch on the camera: AMPSURD picks it up again",
               24.0 * 3600.0, false); // (again: another message may have replaced it)
    const auto names = VideoCapture::cameras(); // (the camera's numbers follow this list from now on)
    const int idx = names.indexOf(lostCameraName);
    listCameras();
    if (idx < 0) return;
    if (camera.onInfo) camera.onInfo("Camera \"" + lostCameraName + "\" is there again - recording with it again");
    openCamera(idx); // during the take: a new camera file that takes over (like switching the camera)
    if (camera.isOpen())
    {
        cameraLost = false;
        cameraBox.setSelectedItemIndex(idx, juce::dontSendNotification);
        showNotice("CAMERA BACK - recording again (lost " + lostClock + " - " + juce::Time::getCurrentTime().formatted("%H:%M:%S") + ")", 8.0, true);
        setStatus("The camera is back and records again. The saved video shows the screen (or black) for the time it was gone ("
                  + lostClock + " - " + juce::Time::getCurrentTime().formatted("%H:%M:%S") + ").");
    }
}

double CameraView::previewAspect() const
{
    const auto a = cameraPictureArea();
    return a.getHeight() > 0 ? (double) a.getWidth() / a.getHeight() : 16.0 / 9.0;
}

void CameraView::listCameras()
{
    cameraBox.clear(juce::dontSendNotification);
    camera2Box.clear(juce::dontSendNotification);
    camera2Box.addItem("CAMERA 2: off", 1);
    const auto names = VideoCapture::cameras();
    for (int i = 0; i < names.size(); ++i)
    {
        cameraBox.addItem(names[i], i + 1);
        camera2Box.addItem("CAMERA 2: " + names[i], i + 2);
    }
    camera2Box.setSelectedId(camera2 != nullptr && camera2->isOpen() ? camera2->getOpenIndex() + 2 : 1, juce::dontSendNotification);
}

void CameraView::setSecondCamera(VideoCapture* c)
{
    camera2 = c;
    if (camera2 != nullptr)
    {
        addAndMakeVisible(camera2Box);
        camera2Box.setSelectedId(camera2->isOpen() ? camera2->getOpenIndex() + 2 : 1, juce::dontSendNotification);
        if (camera2->isOpen() && preview2 == nullptr)
        {
            preview2 = camera2->createPreview();
            if (preview2 != nullptr) addAndMakeVisible(*preview2);
        }
    }
    resized();
}

void CameraView::openCamera2(int index)
{
    if (camera2 == nullptr) return;
    if (camera2->isRecording()) { camera2Box.setSelectedId(camera2->getOpenIndex() + 2, juce::dontSendNotification); return; }
    preview2.reset();
    camera2->close();
    if (index >= 0)
    {
        if (camera.isOpen() && index == camera.getOpenIndex())
        {
            camera2Box.setSelectedId(1, juce::dontSendNotification);
            setStatus("CAMERA 2: that is the first camera already - choose another one.");
        }
        else
        {
            camera2->setPreferredSize(preferredSizeFor(cameraBox.getItemText(index)));
            const auto err = camera2->open(index);
            if (err.isNotEmpty())
            {
                camera2Box.setSelectedId(1, juce::dontSendNotification);
                setStatus("CAMERA 2 could not be started: " + err);
            }
            else
            {
                preview2 = camera2->createPreview();
                if (preview2 != nullptr) addAndMakeVisible(*preview2);
                setStatus("CAMERA 2 is on: it films with the first camera during a video take. Afterwards: drag across the VIDEO lane > Show CAM 2 here.");
            }
        }
    }
    resized();
    repaint();
}

juce::String CameraView::preferredSizeFor(const juce::String& cameraName)
{
    juce::PropertiesFile pf(settingsOptions());
    return pf.getValue("videoCameraSize_" + cameraName);
}

void CameraView::refreshSizeBox(const juce::String& cameraName)
{
    juce::PropertiesFile pf(settingsOptions());
    // what the open camera offers (kept for when it does not start), else what it offered last time
    auto choices = camera.isOpen() ? camera.getSizeChoices() : juce::StringArray();
    if (camera.isOpen()) pf.setValue("videoCameraSizes_" + cameraName, choices.joinIntoString("|"));
    else choices = juce::StringArray::fromTokens(pf.getValue("videoCameraSizes_" + cameraName), "|", "");
    choices.removeEmptyStrings();
    pf.saveIfNeeded();
    const auto pref = pf.getValue("videoCameraSize_" + cameraName);
    if (pref.isNotEmpty()) choices.addIfNotAlreadyThere(pref);
    sizeChoices = choices;
    sizeBox.clear(juce::dontSendNotification);
    sizeBox.addItem("SIZE: AUTO", 1);
    for (int i = 0; i < choices.size(); ++i) sizeBox.addItem("SIZE: " + choices[i], i + 2);
    const int sel = choices.indexOf(pref);
    sizeBox.setSelectedId(pref.isEmpty() || sel < 0 ? 1 : sel + 2, juce::dontSendNotification);
    const auto inUse = camera.isOpen() ? camera.getSizeInUse() : juce::String();
    sizeBox.setTooltip("SIZE of the camera's picture. AUTO: AMPSURD chooses (the camera's own setting first, a size that gives "
                       "no picture is skipped). Choose a size if a camera shows no picture or a wrong one - it is remembered "
                       "for this camera."
                       + (inUse.isNotEmpty() ? "\nNow: " + inUse : juce::String()));
}

juce::String CameraView::openCamera(int index)
{
    lastCameraIndex = index;
    const auto pref = preferredSizeFor(cameraBox.getItemText(index));
    camera.setPreferredSize(pref);
    if (camera.isRecording())
    {
        // during a take (owner 2026-12-02): the new camera takes over once it records, the old one records until then
        const auto name = cameraBox.getItemText(index);
        const auto err = camera.switchWhileRecording(index, player.getRecordingsFolder().getChildFile("Takes"));
        if (err.isNotEmpty())
        {
            if (camera.onInfo) camera.onInfo("Camera \"" + name + "\": shown to the user: " + err);
            cameraBox.setSelectedItemIndex(camera.getOpenIndex(), juce::dontSendNotification); // the camera that goes on
            // (a notice over the picture: the old camera's picture stays, so a message under it would not be seen)
            showNotice("CAMERA NOT CHANGED - " + name, 8.0, false);
            setStatus("The camera could not be changed: " + err + " The take goes on with the camera it had.");
            return {};
        }
        preview = camera.createPreview(); // (the old camera's picture goes before that camera is stopped)
        if (preview != nullptr) addAndMakeVisible(*preview);
        juce::PropertiesFile pf(settingsOptions());
        pf.setValue("videoCamera", name);
        pf.saveIfNeeded();
        resized();
        refreshSizeBox(name);
        showNotice("CAMERA: " + name, 3.0);
        return {};
    }
    preview.reset();
    const auto err = camera.open(index);
    if (err.isNotEmpty())
    {
        if (camera.onInfo) camera.onInfo("Camera \"" + cameraBox.getItemText(index) + "\": shown to the user: " + err);
        // nothing chosen any more: choosing the camera again tries again (SIZE stays usable for it)
        cameraBox.setSelectedId(0, juce::dontSendNotification);
        refreshSizeBox(cameraBox.getItemText(index));
        return "\"" + cameraBox.getItemText(index) + "\": " + err;
    }
    preview = camera.createPreview();
    if (preview != nullptr) addAndMakeVisible(*preview);
    cameraBox.setSelectedItemIndex(index, juce::dontSendNotification); // (also when SIZE opened it again)
    juce::PropertiesFile pf(settingsOptions());
    pf.setValue("videoCamera", cameraBox.getItemText(index));
    pf.saveIfNeeded();
    refreshSizeBox(cameraBox.getItemText(index));
    // the chosen SIZE gave no picture: AUTO took over - said, not hidden
    const auto inUse = camera.getSizeInUse();
    if (pref.isNotEmpty() && inUse.upToFirstOccurrenceOf(" ", false, false) != pref.upToFirstOccurrenceOf(" ", false, false))
        setStatus("SIZE " + pref + " gave no picture - AUTO is used" + (inUse.isNotEmpty() ? " (" + inUse + ")." : juce::String(".")));
    resized();
    return {};
}

void CameraView::resized()
{
    auto r = getLocalBounds().reduced(12, 10);
    {
        auto tabs = r.removeFromTop(28);
        recordTab.setBounds(tabs.removeFromLeft(110));
        tabs.removeFromLeft(4);
        editTab.setBounds(tabs.removeFromLeft(110));
        tabs.removeFromLeft(4);
        clipsTab.setBounds(tabs.removeFromLeft(110));
        r.removeFromTop(8);
    }
    if (tab == 2 && clipEditor != nullptr)
    {
        clipEditor->setBounds(r);
        return;
    }
    if (tab == 1 && editor != nullptr)
    {
        editor->setBounds(r);
        layoutPictures();
        if (playback != nullptr) playback->setBounds(playArea());
        return;
    }
    auto top = r.removeFromTop(26);
    top.removeFromLeft(70);
    const int sizeW = juce::jmin(150, juce::jmax(90, top.getWidth() - 138 - 128 - 8));
    const int cam2W = camera2 != nullptr ? juce::jmin(240, juce::jmax(0, top.getWidth() - 138 - 128 - sizeW - 8)) : 0;
    cameraBox.setBounds(top.removeFromLeft(juce::jmin(320, juce::jmax(120, top.getWidth() - 138 - sizeW - 8 - (cam2W > 0 ? cam2W + 8 : 0)))));
    top.removeFromLeft(8);
    sizeBox.setBounds(top.removeFromLeft(juce::jmin(sizeW, top.getWidth())));
    top.removeFromLeft(8);
    inRecButton.setBounds(top.removeFromLeft(juce::jmin(130, top.getWidth())));
    if (camera2 != nullptr)
    {
        top.removeFromLeft(8);
        camera2Box.setBounds(top.removeFromLeft(juce::jmin(cam2W, top.getWidth())));
    }
    r.removeFromTop(6);
    auto scr = r.removeFromTop(26);
    scr.removeFromLeft(70);
    screenBox.setBounds(scr.removeFromLeft(juce::jmin(320, juce::jmax(120, scr.getWidth() - 194 - 114))));
    scr.removeFromLeft(8);
    boxButton.setBounds(scr.removeFromLeft(juce::jmin(110, scr.getWidth())));
    scr.removeFromLeft(6);
    swapButton.setBounds(scr.removeFromLeft(juce::jmin(64, scr.getWidth())));
    scr.removeFromLeft(6);
    boxSizeBox.setBounds(scr.removeFromLeft(juce::jmin(108, scr.getWidth())));
    r.removeFromBottom(34); // status line (2 lines: camera problems say what to check)
    auto bottom = r.removeFromBottom(26);
    bottom.removeFromLeft(110);
    offsetSlider.setBounds(bottom.removeFromLeft(juce::jmin(300, bottom.getWidth())));
    r.removeFromBottom(24); // the note above the offset
    auto controls = r.removeFromBottom(34);
    auto tracks = r.removeFromBottom(32);
    auto watch = r.removeFromBottom(32);
    auto seek = r.removeFromBottom(24);
    seekTimeArea = seek.removeFromRight(92);
    seekBar.setBounds(seek.withSizeKeepingCentre(seek.getWidth(), 14));
    watch.removeFromLeft(70);
    const int ww = juce::jmin(420, watch.getWidth());
    watchBox.setBounds(watch.removeFromLeft(ww).withSizeKeepingCentre(ww, 26));
    tracks.removeFromLeft(70);
    for (auto& b : armButtons)
    {
        const int w = juce::jmin(150, tracks.getWidth());
        b.setBounds(tracks.removeFromLeft(w).withSizeKeepingCentre(w, 26));
        tracks.removeFromLeft(8);
    }
    {
        const int w = juce::jmin(150, tracks.getWidth());
        listenButton.setBounds(tracks.removeFromLeft(w).withSizeKeepingCentre(w, 26));
    }
    recButton.setBounds(controls.removeFromLeft(96).withSizeKeepingCentre(96, 30));
    controls.removeFromLeft(8);
    playButton.setBounds(controls.removeFromLeft(86).withSizeKeepingCentre(86, 30));
    controls.removeFromLeft(16);
    const int sw = juce::jmin(170, juce::jmax(0, controls.getWidth() - 104));
    soundBox.setBounds(controls.removeFromLeft(sw).withSizeKeepingCentre(sw, 26));
    controls.removeFromLeft(8);
    const int bw = juce::jmin(96, controls.getWidth());
    showButton.setBounds(controls.removeFromLeft(bw).withSizeKeepingCentre(bw, 30));
    r.reduce(0, 8);
    // CAMERA 2's picture right of the first camera's
    preview2Area = {};
    if (preview2 != nullptr && r.getWidth() > 300)
    {
        preview2Area = r.removeFromRight(r.getWidth() * 3 / 10);
        r.removeFromRight(6);
        const int h2 = juce::jmin(preview2Area.getHeight(), preview2Area.getWidth() * 9 / 16 + 18);
        preview2Area = preview2Area.withSizeKeepingCentre(preview2Area.getWidth(), h2);
        preview2->setBounds(preview2Area.withTrimmedTop(18));
    }
    if (preview2 != nullptr) preview2->setVisible(!preview2Area.isEmpty() && !playingBack);
    const double camAspect = cameraAspect();
    const bool areaChanged = previewArea != r || std::abs(camAspect - shownCameraAspect) > 1.0e-3;
    previewArea = r;
    shownCameraAspect = cameraAspect();
    layoutPictures();
    placeBox();
    if (areaChanged && camera.isRecording()) pushKey(); // maximised / resized during a take: the box as it is now
    if (boxView != nullptr && boxView->isVisible()) boxView->toFront(false);
    if (playback != nullptr) playback->setBounds(r);
}

void CameraView::paint(juce::Graphics& g)
{
    g.fillAll(background);
    auto r = getLocalBounds().reduced(12, 10);
    {
        auto tabs = r.removeFromTop(28);
        r.removeFromTop(8);
        g.setColour(line);
        g.drawHorizontalLine(tabs.getBottom() + 3, (float) tabs.getX(), (float) tabs.getRight());
    }
    if (tab >= 1) return; // the editors paint themselves
    g.setColour(textDim);
    g.setFont(Fonts::get().label(11.0f));
    g.drawText("CAMERA", r.removeFromTop(26).removeFromLeft(66), juce::Justification::centredLeft, false);
    r.removeFromTop(6);
    g.drawText("SCREEN", r.removeFromTop(26).removeFromLeft(66), juce::Justification::centredLeft, false);
    {
        auto st = r.removeFromBottom(34);
        g.setFont(Fonts::get().regular(12.0f));
        g.setColour(text);
        g.drawFittedText(status, st, juce::Justification::centredLeft, 2, 0.85f);
        g.setFont(Fonts::get().label(11.0f));
        g.setColour(textDim);
    }
    auto bottom = r.removeFromBottom(26);
    g.drawText("SOUND OFFSET", bottom.removeFromLeft(106), juce::Justification::centredLeft, false);
    auto note = r.removeFromBottom(24);
    g.setFont(Fonts::get().regular(12.0f));
    g.setColour(textFaint);
    g.drawText("The sound of the video is AMPSURD's own (as when you save audio), not the camera's microphone.", note,
               juce::Justification::centredLeft, true);
    r.removeFromBottom(34); // REC / SAVE row
    g.setFont(Fonts::get().label(11.0f));
    g.setColour(textDim);
    g.drawText("TRACKS", r.removeFromBottom(32).removeFromLeft(66), juce::Justification::centredLeft, false);
    g.drawText("WATCH", r.removeFromBottom(32).removeFromLeft(66), juce::Justification::centredLeft, false);
    r.removeFromBottom(24); // the bar under the video
    {
        auto mmss = [](double v) { const int t = (int) std::floor(juce::jmax(0.0, v)); return juce::String(t / 60) + ":" + juce::String(t % 60).paddedLeft('0', 2); };
        const double dur = videoDuration();
        g.setFont(Fonts::get().regular(12.0f));
        g.setColour(dur > 0.0 ? text : textFaint);
        g.drawText(dur > 0.0 ? mmss(seekBar.getValue()) + " / " + mmss(dur) : juce::String("-:-- / -:--"), seekTimeArea,
                   juce::Justification::centredRight, false);
        g.setFont(Fonts::get().label(11.0f));
    }
    r.reduce(0, 8);
    if (!preview2Area.isEmpty())
    {
        auto p2 = preview2Area;
        g.setColour(textDim);
        g.setFont(Fonts::get().label(11.0f));
        g.drawText(camera2 != nullptr && camera2->isRecording() ? "CAMERA 2 - RECORDING" : "CAMERA 2", p2.removeFromTop(18),
                   juce::Justification::centredLeft, false);
        g.setColour(line);
        g.drawRect(p2);
        r = previewArea;
    }
    g.setColour(line);
    g.drawRect(r);
    if (playingBack && !playingFile)
    {
        // the take plays: inside a picture-only cut it is black
        g.setColour(juce::Colours::black);
        g.fillRect(r.reduced(1));
    }
    else if (preview == nullptr || message.isNotEmpty())
    {
        g.setColour(textDim);
        g.setFont(Fonts::get().regular(13.0f));
        g.drawFittedText(message.isNotEmpty() ? message : juce::String("No camera"), r.reduced(20), juce::Justification::centred, 3);
    }
    if (camera.isRecording())
    {
        // shown as text, not only by colour; blinks like the PLAYER / REC button in the main window (owner 2026-11-29:
        // a clear sign that a take is being recorded)
        const bool on = (juce::Time::getMillisecondCounter() / 500) % 2 == 0;
        g.setColour(accent.withAlpha(on ? 1.0f : 0.45f));
        g.drawRect(r, 3);
        const auto tag = juce::Rectangle<int>(r.getRight() - 196, r.getY() + 8, 186, 30);
        g.setColour(accent.withAlpha(on ? 1.0f : 0.35f));
        g.fillRoundedRectangle(tag.toFloat(), 4.0f);
        g.setColour(juce::Colours::white);
        g.setFont(Fonts::get().semibold(15.0f));
        const int secs = (int) player.getPositionSeconds();
        g.drawText(juce::String::charToString((juce::juce_wchar) 0x25CF) + " RECORDING " + juce::String(secs / 60) + ":"
                       + juce::String(secs % 60).paddedLeft('0', 2),
                   tag, juce::Justification::centred, false);
    }
    if (notice.isNotEmpty())
    {
        // over the picture, at the bottom: shown as text, not only by colour
        g.setFont(Fonts::get().semibold(13.0f));
        const int w = juce::jmin(r.getWidth() - 20, juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), notice) + 40);
        const auto box = juce::Rectangle<int>(r.getCentreX() - w / 2, r.getBottom() - 46, w, 34);
        g.setColour(noticeOk ? juce::Colour(0xee1f6f43) : accent.withAlpha(0.93f));
        g.fillRoundedRectangle(box.toFloat(), 4.0f);
        g.setColour(juce::Colours::white);
        g.drawFittedText(notice, box.reduced(12, 0), juce::Justification::centred, 1, 0.8f);
    }
}

void CameraView::showNotice(const juce::String& text, double seconds, bool ok)
{
    notice = text;
    noticeOk = ok;
    noticeUntil = juce::Time::getMillisecondCounterHiRes() + seconds * 1000.0;
    if (editor != nullptr) editor->showNotice(text, seconds, ok);
    repaint();
}

void CameraView::refresh()
{
    using S = PlayerRecorder::State;
    const auto st = player.getState();
    const bool recording = st == S::recording || st == S::pausedRec;
    if (tab == 1 && camera.isRecording()) setTab(0); // a take / RE-FILM films: the camera's picture
    editTab.setEnabled(!camera.isRecording());
    clipsTab.setEnabled(!camera.isRecording());
    if (tab == 2 && camera.isRecording()) setTab(0);
    watchCamera();
    if (tab == 0 && std::abs(cameraAspect() - shownCameraAspect) > 1.0e-3) resized(); // the camera's shape became known / changed
    if (tab == 1 && editor != nullptr) editor->refresh();
    const juce::String recText = player.isCountingIn() ? "COUNT-IN " + juce::String(player.getCountInBeatsLeft())
                               : recording ? juce::String::charToString((juce::juce_wchar) 0x25A0) + " STOP"
                                           : juce::String::charToString((juce::juce_wchar) 0x25CF) + " REC";
    const juce::String recShown = (!recording && !player.isCountingIn() && replaceArmed && replaceArmed()) ? juce::String("REPLACE?") : recText;
    if (recButton.getButtonText() != recShown) recButton.setButtonText(recShown);
    recButton.setToggleState(recording, juce::dontSendNotification);
    recButton.setEnabled(camera.isOpen() || recording);
    for (int t = 0; t < 2; ++t)
    {
        const bool armed = player.isArmed(t);
        const auto txt = juce::String(armed ? "ARMED: " : "ARM ") + PlayerRecorder::trackName(t, player.isTwoPlayers());
        if (armButtons[t].getButtonText() != txt) armButtons[t].setButtonText(txt);
        armButtons[t].setToggleState(armed, juce::dontSendNotification);
    }
    {
        const bool listen = player.isInput2Listen();
        const juce::String txt = listen ? "INPUT 2: LISTEN" : "INPUT 2: MUTED";
        if (listenButton.getButtonText() != txt) listenButton.setButtonText(txt);
        listenButton.setToggleState(listen, juce::dontSendNotification);
        listenButton.setEnabled(!player.isTwoPlayers()); // TWO PLAYERS: player 2 is always heard
    }
    {
        // the blinking REC sign and the time, also in the window's title (seen in the taskbar)
        const bool rec = camera.isRecording();
        const bool blink = rec && (juce::Time::getMillisecondCounter() / 500) % 2 == 0;
        const int sec = rec ? (int) player.getPositionSeconds() : -1;
        if (blink != lastBlink || sec != lastRecSecond)
        {
            lastBlink = blink;
            lastRecSecond = sec;
            repaint();
            if (auto* w = dynamic_cast<juce::DocumentWindow*>(getTopLevelComponent()))
                w->setName(rec ? juce::String(blink ? juce::String::charToString((juce::juce_wchar) 0x25CF) : juce::String("  ")) + " RECORDING "
                                     + juce::String(sec / 60) + ":" + juce::String(sec % 60).paddedLeft('0', 2) + " - AMPSURD - Camera"
                               : windowTitle());
        }
    }
    // playback ends with the video, or when the player was stopped elsewhere
    if (playingBack)
    {
        const double v = videoNow();
        const bool ended = playingFile ? (fileDuration > 0.0 && v >= fileDuration - 0.05) || (fileWithSound && !player.isFileSoundPlaying())
                                       : st != S::playing || v >= takeDuration() - 0.05;
        if (ended) stopPlayback();
    }
    // VIDEO cuts while the take plays here: a part cut with the sound is skipped (picture and sound); a part cut
    // without it is black (its segment has no picture)
    if (playingBack && !playingFile)
    {
        const auto& cuts = player.getVideoCuts();
        const int i = ampsurd::video::cutAt(cuts, videoNow());
        if (i >= 0 && cuts[(size_t) i].withSound) seekTo(cuts[(size_t) i].to, true);
    }
    const juce::String playText = playingBack ? juce::String::charToString((juce::juce_wchar) 0x25A0) + " STOP"
                                              : juce::String::charToString((juce::juce_wchar) 0x25B6) + " PLAY";
    if (playButton.getButtonText() != playText) playButton.setButtonText(playText);
    playButton.setToggleState(playingBack, juce::dontSendNotification);
    if (++listCheck >= 60) { listCheck = 0; if (!recording) refreshVideoList(); } // ~every 2 s: new / deleted videos
    const auto chosen = selectedSavedVideo();
    playButton.setEnabled(!recording && (chosen != juce::File() ? chosen.existsAsFile() : player.takeHasVideo()));
    watchBox.setEnabled(!recording);
    if (noticeUntil > 0.0 && juce::Time::getMillisecondCounterHiRes() > noticeUntil) { noticeUntil = 0.0; notice.clear(); repaint(); }
    showButton.setEnabled(chosen.existsAsFile() || (hasSavedFile && hasSavedFile()));
    soundBox.setEnabled(!recording);
    // the camera stopped (unplugged, taken by another app ...): nothing chosen, so it can be chosen again
    if (!camera.isRecording() && !camera.isOpen() && cameraBox.getSelectedId() != 0)
        cameraBox.setSelectedId(0, juce::dontSendNotification);
    screenBox.setEnabled(ScreenCapture::isSupported() && !screen.isRecording());
    camera2Box.setEnabled(camera2 != nullptr && !camera2->isRecording());
    sizeBox.setEnabled(VideoCapture::isSupported() && !camera.isRecording() && lastCameraIndex >= 0);
    applyScreenRecVisibility();
    boxButton.setEnabled(screen.isOpen());
    swapButton.setEnabled(screen.isOpen());
    boxSizeBox.setEnabled(screen.isOpen());
    // the bar under the video: the chosen video's length (loaded in the background when stopped)
    if (!recording && !playingBack)
    {
        // a saved video's length is read once it is chosen (the take's length comes from the player)
        const auto want = selectedSavedVideo();
        if (want != juce::File() && want != preloadTried && want.existsAsFile())
        {
            preloadTried = want;
            seekStart = -1.0;
            probedDuration = ampsurd::video::toolsSupported() ? juce::jmax(0.0, ampsurd::video::probe(want).duration) : 0.0;
        }
    }
    {
        const double dur = videoDuration();
        seekBar.setEnabled(dur > 0.0 && !recording);
        if (dur > 0.0 && !juce::exactlyEqual(seekBar.getMaximum(), dur)) seekBar.setRange(0.0, dur, 0.0);
        if (!seekBar.isMouseButtonDown())
        {
            double pos = juce::jmax(0.0, seekStart);
            if (playingBack) pos = videoNow();
            if (dur <= 0.0) pos = 0.0;
            if (!juce::exactlyEqual(seekBar.getValue(), pos)) { seekBar.setValue(pos, juce::dontSendNotification); repaint(seekTimeArea); }
        }
        else repaint(seekTimeArea);
    }
    if (boxView != nullptr)
    {
        // hidden while a video plays here, when the window is minimised / hidden; on macOS it follows the window
        bool showing = isShowing();
        if (auto* peer = getPeer()) showing = showing && !peer->isMinimised();
        const bool want = boxShown && !playingBack && showing && tab == 0;
        if (boxView->isVisible() != want) { boxView->setVisible(want); if (want) boxView->toFront(false); }
       #if JUCE_MAC
        if (want && !boxView->isMouseButtonDown()) placeBox();
       #endif
    }
    // (the running time and the blinking sign repaint above, twice a second - not the whole window every tick: a
    // maximised camera window repainted 30 times a second kept the window thread busy during long takes)
}

void CameraView::makePlayback()
{
    if (playback != nullptr) return;
    playback = std::make_unique<VideoView>();
    playback->clock = [this] { return videoNow(); };
    addChildComponent(*playback);
    resized(); // its place: where the camera picture is
}

double CameraView::takeDuration() const
{
    if (!player.takeHasVideo()) return 0.0;
    return juce::jmax(0.0, player.videoTimeOfSong(player.getLengthSeconds()));
}

double CameraView::videoNow() const
{
    if (!playingBack) return juce::jmax(0.0, seekStart);
    if (playingFile)
    {
        if (fileWithSound) return player.getFileSoundSeconds();
        return fileClockFrom + (juce::Time::getMillisecondCounterHiRes() - fileClockMs) / 1000.0;
    }
    return player.videoTimeOfSong(player.getPositionSeconds()); // the take: where AMPSURD's sound is
}

std::vector<VideoView::Segment> CameraView::takeSegments() const
{
    // the moments where what is shown can change; between two of them one source is shown
    const auto& parts = player.getTakeScreen().cameraParts;
    const auto& uses = player.getVideoUses();
    const auto& angles = player.getVideoAngles();
    const auto& cuts = player.getVideoCuts();
    const double rate = player.getTakeScreen().clockRate; // the camera files run on the computer's clock
    const double end = juce::jmax(takeDuration(), 1.0) + 3600.0;
    std::vector<double> at { -3600.0, end };
    for (const auto& p : parts) at.push_back(p.start);
    for (const auto& u : uses) { at.push_back(u.from); at.push_back(u.to); }
    for (const auto& c : cuts) { at.push_back(c.from); at.push_back(c.to); }
    std::sort(at.begin(), at.end());
    at.erase(std::unique(at.begin(), at.end(), [](double x, double y) { return std::abs(x - y) < 1.0e-6; }), at.end());
    std::vector<VideoView::Segment> out;
    for (size_t i = 0; i + 1 < at.size(); ++i)
    {
        const double from = at[i], to = at[i + 1], mid = 0.5 * (from + to);
        VideoView::Segment sg { from, to, player.getTakeVideo(), 0.0 };
        sg.rate = rate;
        const int ci = ampsurd::video::cutAt(cuts, mid);
        const int ai = ampsurd::video::angleAt(uses, mid);
        if (ci >= 0 && !cuts[(size_t) ci].withSound) sg.file = juce::File(); // a picture-only cut: black
        else if (ai >= 0 && ai < (int) angles.size())
        {
            sg.file = angles[(size_t) ai].file;
            sg.start = angles[(size_t) ai].start;
            if (angles[(size_t) ai].kind == ampsurd::video::Angle::imported) sg.rate = 1.0; // (a phone video: its own clock, lined up by its sound)
        }
        else if (const auto pi = ampsurd::screen::partAt(parts, mid); pi > 0) { sg.file = parts[pi - 1].file; sg.start = parts[pi - 1].start; }
        if (!out.empty() && out.back().file == sg.file && juce::exactlyEqual(out.back().start, sg.start) && juce::exactlyEqual(out.back().rate, sg.rate)
            && juce::exactlyEqual(out.back().to, from))
            out.back().to = to;
        else out.push_back(sg);
    }
    return out;
}

void CameraView::startPlayback()
{
    if (!ampsurd::video::toolsSupported()) { setStatus("Video playback is not available on this system."); return; }
    const auto saved = selectedSavedVideo();
    if (saved != juce::File())
    {
        // a saved video: it has its sound inside (AMPSURD's, as saved) - its sound plays through AMPSURD, the song stays
        if (!saved.existsAsFile()) { setStatus("This video is no longer there."); refreshVideoList(); return; }
        const auto info = ampsurd::video::probe(saved);
        if (!info.ok) { setStatus("The video cannot be played: " + info.error); return; }
        fileDuration = info.duration;
        const double from = seekStart > 0.0 && (fileDuration <= 0.0 || seekStart < fileDuration - 0.2) ? seekStart : 0.0;
        player.stop();
        juce::String soundError;
        fileWithSound = false;
        if (auto reader = ampsurd::video::openSoundReader(saved, soundError))
            fileWithSound = player.playFileSound(std::move(reader), from).isEmpty();
        fileClockFrom = from;
        fileClockMs = juce::Time::getMillisecondCounterHiRes();
        makePlayback();
        playback->setSegments({ { -1.0, fileDuration + 3600.0, saved, 0.0 } });
        playingBack = playingFile = true;
        if (preview != nullptr) preview->setVisible(false);
        bigScreen.setVisible(false);
        playback->setVisible(true);
        playback->setPlaying(true);
        setStatus("Playing " + saved.getFileName() + (fileWithSound ? juce::String() : juce::String(" (no sound in it)")) + ". STOP: the same button.");
        if (camera.onInfo) camera.onInfo("Playing " + saved.getFileName() + " in AMPSURD's own player" + (fileWithSound ? "" : " - without sound: " + soundError));
        repaint();
        return;
    }
    if (!player.takeHasVideo()) { setStatus("No video take yet."); return; }
    if (player.isBusy()) { setStatus("Still saving - PLAY works again in a moment."); return; }
    // video time v belongs to song time v - lead (lead = how much earlier the song's start is than frame 0)
    const double lead = player.videoAudioLeadSeconds(0);
    double song0 = juce::jmax(0.0, -lead), video0 = song0 + lead;
    // the bar under the video (or the editor's playhead) chose where to start - anywhere in the take, also after a
    // camera switch (owner 2026-12-09: PLAY always went back to the start after the camera was switched)
    const double d = takeDuration();
    if (seekStart > video0 && (d <= 0.0 || seekStart < d - 0.2)) { video0 = seekStart; song0 = video0 - lead; }
    player.stop();
    player.setPositionSeconds(song0);
    makePlayback();
    playback->setSegments(takeSegments());
    playingBack = true;
    playingFile = false;
    if (preview != nullptr) preview->setVisible(false);
    bigScreen.setVisible(false);
    playback->setVisible(true);
    player.play();
    playback->setPlaying(true);
    setStatus("Playing the video take with AMPSURD's sound. STOP: the same button.");
    repaint();
}

void CameraView::stopPlayback()
{
    if (!playingBack) return;
    // the bar keeps the place: PLAY goes on from there (from the start when the video had ended)
    const double at = videoNow(), d = playingFile ? fileDuration : takeDuration();
    playingBack = false;
    const bool wasFile = std::exchange(playingFile, false);
    seekStart = (d > 0.0 && at < d - 0.2) ? at : -1.0;
    if (playback != nullptr)
    {
        playback->setPlaying(false);
        playback->setVisible(false);
    }
    if (wasFile) player.stopFileSound();
    else if (player.getState() == PlayerRecorder::State::playing) player.stop();
    layoutPictures();
    if (tab == 1 && editor != nullptr) editor->setPosition(editor->getPlayhead()); // its picture there
    repaint();
}

double CameraView::videoDuration() const
{
    if (playingBack) return playingFile ? fileDuration : takeDuration();
    const auto chosenFile = selectedSavedVideo();
    if (chosenFile != juce::File()) return chosenFile == preloadTried ? probedDuration : 0.0; // read without opening it
    return takeDuration();
}

void CameraView::seekTo(double v, bool withSound)
{
    if (playingBack)
    {
        v = juce::jmax(0.0, v);
        if (playingFile)
        {
            if (fileWithSound) player.seekFileSound(v);
            fileClockFrom = v;
            fileClockMs = juce::Time::getMillisecondCounterHiRes();
        }
        else if (withSound)
        {
            // the take: AMPSURD's sound follows (video time v = song time v - lead), the picture follows the sound
            const double lead = player.videoAudioLeadSeconds(0);
            player.setPositionSeconds(juce::jmax(0.0, v - lead));
        }
        return;
    }
    juce::ignoreUnused(withSound);
    seekStart = v; // stopped: PLAY starts here
    repaint(seekTimeArea);
}

void CameraView::refreshVideoList()
{
    auto files = player.getRecordingsFolder().findChildFiles(juce::File::findFiles, false, "*.mp4");
    std::sort(files.begin(), files.end(), [](const juce::File& a, const juce::File& b) {
        return a.getLastModificationTime() > b.getLastModificationTime();
    });
    juce::String key;
    for (auto& f : files) key << f.getFileName() << '|' << f.getLastModificationTime().toMilliseconds() << '\n';
    if (key == videoListKey && watchBox.getNumItems() > 0) return;
    videoListKey = key;
    const auto keep = selectedSavedVideo(); // stays chosen if it is still there
    savedVideos = files;
    watchBox.clear(juce::dontSendNotification);
    watchBox.addItem("Last take (with AMPSURD's sound)", 1);
    if (!savedVideos.isEmpty()) watchBox.addSectionHeading("Saved videos (Documents / AMPSURD / Recordings)");
    for (int i = 0; i < savedVideos.size(); ++i) watchBox.addItem(savedVideos[i].getFileNameWithoutExtension(), i + 2);
    const int idx = savedVideos.indexOf(keep);
    watchBox.setSelectedId(idx >= 0 ? idx + 2 : 1, juce::dontSendNotification);
}

juce::File CameraView::selectedSavedVideo() const
{
    const int id = watchBox.getSelectedId();
    return id >= 2 && id - 2 < savedVideos.size() ? savedVideos[id - 2] : juce::File();
}

void CameraView::setStatus(const juce::String& s)
{
    if (editor != nullptr) editor->setStatus(s);
    if (s == status) return;
    status = s;
    repaint();
}

void CameraView::setSoundChoice(int id)
{
    if (soundBox.getSelectedId() != id) soundBox.setSelectedId(id, juce::dontSendNotification);
}

CameraWindow::CameraWindow(VideoCapture& c, ScreenCapture& sc, PlayerRecorder& p, std::function<void()> onClosed)
    : juce::DocumentWindow("AMPSURD - Camera", background, juce::DocumentWindow::allButtons), // - MAXIMISE X (owner 2026-11-12)
      closed(std::move(onClosed))
{
    setLookAndFeel(&lnf);
    auto v = std::make_unique<CameraView>(c, sc, p);
    contentView = v.get();
    v->setSize(600, 714); // (+ the RECORD / EDIT tabs; EDIT makes the window bigger)
    setContentOwned(v.release(), true);
    setUsingNativeTitleBar(true);
    setResizable(true, false);
    setResizeLimits(480, 574, 16384, 16384); // maximised: the whole screen
    centreWithSize(getWidth(), getHeight());
    setAlwaysOnTop(true); // stays in front of AMPSURD's window while you play / save (owner, 2026-10-22)
    setVisible(true);
}
CameraWindow::~CameraWindow()
{
    if (contentView != nullptr) contentView->stopPlayback();
    clearContentComponent();
    setLookAndFeel(nullptr);
}
} // namespace ampsurd::ui
