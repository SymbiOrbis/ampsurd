// The platform-independent part of VideoCapture, included by VideoCapture.cpp (macOS / Linux) and VideoCapture_win.cpp
// after their own Impl: opening / recording, and switching the camera during a take (owner 2026-12-02: the first
// camera keeps recording until the second one takes over).

VideoCapture::VideoCapture() : impl(std::make_unique<Impl>()) {}
VideoCapture::~VideoCapture() { close(); }

juce::String VideoCapture::open(int index)
{
    close();
    const auto err = openInto(*impl, index);
    if (err.isEmpty()) openIndex = index;
    return err;
}

void VideoCapture::close()
{
    juce::File f;
    if (recording) stopRecording(f);
    retireNow();
    closeImpl(*impl);
    openIndex = -1;
}

bool VideoCapture::isOpen() const { return implOpen(*impl); }

juce::String VideoCapture::startRecording(const juce::File& folder)
{
    if (!isOpen()) return "No camera is open.";
    retireNow();
    parts.clear();
    folder.createDirectory();
    const auto err = startInto(*impl, folder);
    if (err.isEmpty()) recording = true;
    return err;
}

juce::int64 VideoCapture::stopRecording(juce::File& recordedFile)
{
    recordedFile = juce::File();
    if (!recording) return 0;
    recording = false;
    retireNow(); // the camera switched away from: its part comes first
    juce::File f;
    const auto first = stopImpl(*impl, f);
    if (f != juce::File()) parts.push_back({ f, first });
    if (parts.empty()) return 0;
    recordedFile = parts.front().file;
    return parts.front().firstFrameMs;
}

juce::String VideoCapture::switchWhileRecording(int index, const juce::File& folder)
{
    if (!recording) return open(index);
    if (index == openIndex && isOpen()) return {};
    retireNow(); // a switch a moment ago: that camera stops now
    // the new camera next to the recording one: the take goes on meanwhile (its own threads write the file)
    auto next = std::make_unique<Impl>();
    auto err = openInto(*next, index);
    if (err.isEmpty())
    {
        folder.createDirectory();
        err = startInto(*next, folder);
    }
    if (err.isNotEmpty())
    {
        closeImpl(*next);
        if (onInfo) onInfo("Camera switch during the take failed: " + err + " - the take goes on with the camera it had");
        return err;
    }
    // the new camera records: it is the camera from now on; the old one records a second longer (the cut is at the
    // new camera's first picture, so the overlap is never seen) and is then stopped
    std::swap(impl, next);
    retiring = std::move(next);
    openIndex = index;
    startTimer(1000);
    if (onInfo) onInfo("Camera switched during the take (the previous camera stops in 1 s)");
    return {};
}

void VideoCapture::retireNow()
{
    stopTimer();
    if (retiring == nullptr) return;
    juce::File f;
    const auto first = stopImpl(*retiring, f);
    if (f != juce::File()) parts.push_back({ f, first });
    closeImpl(*retiring);
    retiring.reset();
}
