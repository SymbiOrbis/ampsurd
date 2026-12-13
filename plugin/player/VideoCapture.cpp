// VideoCapture on macOS (AVFoundation via JUCE) and Linux test builds (no camera). Windows: VideoCapture_win.cpp.
#include "VideoCapture.h"
#include "PictureCheck.h"

#if ! JUCE_WINDOWS

#if JUCE_MAC
  #include <juce_video/juce_video.h>
#endif

#if JUCE_USE_CAMERA
namespace
{
// The first pictures after the preview started (owner 2026-12-07): one flat colour for 3 s = no video in them (a
// covered lens, a phone app at another size ...) - said to the user. JUCE's pictures come from a still-picture
// output, so it only listens for those 3 s.
struct PictureWatch final : juce::CameraDevice::Listener, private juce::Timer
{
    PictureWatch(juce::CameraDevice& d, std::function<void(const juce::String&)> report, juce::String cam, std::atomic<double>& aspectOut)
        : device(d), onFlat(std::move(report)), name(std::move(cam)), aspect(aspectOut)
    {
        device.addListener(this);
        startTimer(3000);
    }
    ~PictureWatch() override { stopTimer(); device.removeListener(this); }

    void imageReceived(const juce::Image& img) override
    {
        frames.fetch_add(1);
        if (img.getWidth() > 0 && img.getHeight() > 0) aspect.store((double) img.getWidth() / img.getHeight());
        juce::Colour c;
        if (!ampsurd::video::isFlatPicture(img, c)) real = true;
        else flatArgb = c.getARGB();
    }

    std::function<void(const juce::String&)> onInfo;

private:
    void timerCallback() override
    {
        stopTimer();
        device.removeListener(this);
        const int n = frames.load();
        if (onInfo) onInfo("Camera \"" + name + "\": picture check - " + juce::String(n) + " pictures, "
                           + (n == 0 ? juce::String("none to check") : real.load() ? juce::String("real") : juce::String("only flat")));
        if (n > 0 && !real.load() && onFlat) onFlat(ampsurd::video::flatPictureMessage(juce::Colour(flatArgb.load()), true));
    }

    juce::CameraDevice& device;
    std::function<void(const juce::String&)> onFlat;
    juce::String name;
    std::atomic<double>& aspect;
    std::atomic<int> frames { 0 };
    std::atomic<bool> real { false };
    std::atomic<juce::uint32> flatArgb { 0 };
};
} // namespace
#endif

struct VideoCapture::Impl
{
   #if JUCE_USE_CAMERA
    std::unique_ptr<juce::CameraDevice> device;
    std::atomic<double> aspect { 0.0 }; // the picture's shape, from the first picture (PictureWatch)
    std::unique_ptr<PictureWatch> watch;
    juce::File file;
    juce::String name, inUse;
   #endif
};

bool VideoCapture::isSupported()
{
   #if JUCE_USE_CAMERA
    return true;
   #else
    return false;
   #endif
}

juce::StringArray VideoCapture::cameras()
{
   #if JUCE_USE_CAMERA
    return juce::CameraDevice::getAvailableDevices();
   #else
    return {};
   #endif
}

juce::String VideoCapture::openInto(Impl& im, int index)
{
   #if JUCE_USE_CAMERA
    const auto names = juce::CameraDevice::getAvailableDevices();
    const auto name = juce::isPositiveAndBelow(index, names.size()) ? names[index] : juce::String("camera " + juce::String(index + 1));
    if (onInfo) onInfo("Camera: opening \"" + name + "\" (AVFoundation)");
    // macOS chooses the camera's format itself (JUCE passes no size to AVFoundation): SIZE is AUTO (high quality) or
    // SMALLER (medium); SMALLER that does not open falls back to AUTO
    const bool smaller = preferredSize == "SMALLER";
    if (smaller)
    {
        im.device.reset(juce::CameraDevice::openDevice(index, 1, 1, 4096, 4096, false));
        if (onInfo) onInfo(im.device != nullptr ? juce::String("Camera: SIZE SMALLER (medium quality)")
                                                : juce::String("Camera: SIZE SMALLER could not be opened - AUTO"));
    }
    // up to 1280 x 720 first (the size used so far); a camera without such a size is opened at its own size
    const int maxSizes[][2] = { { 1280, 720 }, { 1920, 1080 }, { 4096, 4096 } };
    for (const auto& m : maxSizes)
    {
        if (im.device != nullptr) break;
        im.device.reset(juce::CameraDevice::openDevice(index, 1, 1, m[0], m[1], true));
        if (im.device != nullptr) { im.inUse = {}; break; }
        if (onInfo) onInfo("Camera: JUCE could not open it with sizes up to " + juce::String(m[0]) + " x " + juce::String(m[1]));
    }
    // JUCE does not say why a camera could not be opened, so no cause is guessed here - only what to check
    if (im.device == nullptr)
        return "The camera could not be started. Check: System Settings > Privacy & Security > Camera allows AMPSURD; no other "
               "app is using it; a phone or virtual camera app is running.";
    im.name = name;
    im.inUse = smaller ? juce::String("SMALLER") : juce::String();
    im.device->onErrorOccurred = [this](const juce::String& e) {
        if (onInfo) onInfo("Camera error: " + e);
        if (onError) onError(e);
    };
    if (onInfo) onInfo("Camera: \"" + name + "\" open");
    return {};
   #else
    juce::ignoreUnused(im, index);
    return "Video recording is not available on this system.";
   #endif
}

juce::StringArray VideoCapture::getSizeChoices() const
{
   #if JUCE_USE_CAMERA
    if (impl->device != nullptr) return { "SMALLER" };
   #endif
    return {};
}

double VideoCapture::getPictureAspect() const
{
   #if JUCE_USE_CAMERA
    return impl != nullptr && impl->device != nullptr ? impl->aspect.load() : 0.0;
   #else
    return 0.0;
   #endif
}

juce::String VideoCapture::getSizeInUse() const
{
   #if JUCE_USE_CAMERA
    return impl->inUse;
   #else
    return {};
   #endif
}

void VideoCapture::closeImpl(Impl& im)
{
   #if JUCE_USE_CAMERA
    im.aspect = 0.0;
    im.watch.reset(); // before the camera it listens to
    im.device.reset();
   #else
    juce::ignoreUnused(im);
   #endif
}

bool VideoCapture::implOpen(const Impl& im)
{
   #if JUCE_USE_CAMERA
    return im.device != nullptr;
   #else
    juce::ignoreUnused(im);
    return false;
   #endif
}

std::unique_ptr<juce::Component> VideoCapture::createPreview()
{
   #if JUCE_USE_CAMERA
    if (impl->device != nullptr)
    {
        std::unique_ptr<juce::Component> view(impl->device->createViewerComponent());
        // the check listens only after the preview started the camera (JUCE wants the preview first)
        if (impl->watch == nullptr)
        {
            impl->watch = std::make_unique<PictureWatch>(*impl->device, onError, impl->name, impl->aspect);
            impl->watch->onInfo = onInfo;
        }
        return view;
    }
   #endif
    return {};
}

juce::String VideoCapture::startInto(Impl& im, const juce::File& folder)
{
   #if JUCE_USE_CAMERA
    if (im.device == nullptr) return "No camera is open.";
    im.file = folder.getNonexistentChildFile("Video " + juce::Time::getCurrentTime().formatted("%Y-%m-%d %H-%M-%S"),
                                             juce::CameraDevice::getFileExtension());
    im.device->startRecordingToFile(im.file, 2); // 2 = high quality
    return {};
   #else
    juce::ignoreUnused(im, folder);
    return "Video recording is not available on this system.";
   #endif
}

juce::int64 VideoCapture::stopImpl(Impl& im, juce::File& recordedFile)
{
    recordedFile = juce::File();
   #if JUCE_USE_CAMERA
    if (im.device == nullptr) return 0;
    im.device->stopRecording();
    recordedFile = im.file;
    return im.device->getTimeOfFirstRecordedFrame().toMilliseconds();
   #else
    juce::ignoreUnused(im);
    return 0;
   #endif
}

#include "VideoCapture_common.inl"

#endif // ! JUCE_WINDOWS
