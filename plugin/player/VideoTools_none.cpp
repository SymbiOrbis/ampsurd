// VideoTools on platforms without a video framework (Linux test builds): nothing can be read.
#include "VideoTools.h"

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
} // namespace ampsurd::video
