// VideoCapture on macOS (AVFoundation via JUCE) and Linux test builds (no camera). Windows: VideoCapture_win.cpp.
#include "VideoCapture.h"

#if ! JUCE_WINDOWS

#if JUCE_MAC
  #include <juce_video/juce_video.h>
#endif

struct VideoCapture::Impl
{
   #if JUCE_USE_CAMERA
    std::unique_ptr<juce::CameraDevice> device;
    juce::File file;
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
    // up to 1280 x 720 first (the size used so far); a camera without such a size is opened at its own size
    const int maxSizes[][2] = { { 1280, 720 }, { 1920, 1080 }, { 4096, 4096 } };
    for (const auto& m : maxSizes)
    {
        im.device.reset(juce::CameraDevice::openDevice(index, 1, 1, m[0], m[1], true));
        if (im.device != nullptr) break;
        if (onInfo) onInfo("Camera: JUCE could not open it with sizes up to " + juce::String(m[0]) + " x " + juce::String(m[1]));
    }
    // JUCE does not say why a camera could not be opened, so no cause is guessed here
    if (im.device == nullptr) return "The camera could not be started.";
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

void VideoCapture::closeImpl(Impl& im)
{
   #if JUCE_USE_CAMERA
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
    if (impl->device != nullptr) return std::unique_ptr<juce::Component>(impl->device->createViewerComponent());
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
