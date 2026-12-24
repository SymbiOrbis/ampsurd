// VideoTools on platforms without a video framework (Linux test builds): nothing can be read.
#include "VideoTools.h"

#include <juce_audio_formats/juce_audio_formats.h>

namespace ampsurd::video
{
bool toolsSupported() { return false; }
Info probe(const juce::File&)
{
    Info i;
    i.error = "Reading videos is not available on this system.";
    return i;
}
juce::String readSound(const juce::File&, double, std::vector<float>& mono, double)
{
    mono.clear();
    return "Reading videos is not available on this system.";
}
struct FrameGrabber::Impl {};
FrameGrabber::FrameGrabber(const juce::File& f) : file(f) {}
FrameGrabber::~FrameGrabber() = default;
juce::Image FrameGrabber::grab(double, int, int) { return {}; }
struct FrameReader::Impl {};
FrameReader::FrameReader(const juce::File& f) : file(f) {}
FrameReader::~FrameReader() = default;
bool FrameReader::isOk() const { return false; }
int FrameReader::getRotation() const { return 0; }
bool FrameReader::seek(double) { return false; }
juce::Image FrameReader::next(double&) { return {}; }
juce::Image FrameReader::nextFrom(double, double&, double) { return {}; }
std::unique_ptr<juce::AudioFormatReader> openSoundReader(const juce::File&, juce::String& error)
{
    error = "Reading videos is not available on this system.";
    return nullptr;
}
} // namespace ampsurd::video
