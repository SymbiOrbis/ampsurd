// Platforms without video export (Linux test builds).
#include "VideoMux.h"

bool isVideoExportSupported() { return false; }

juce::String muxVideoToMp4(const juce::File&, const juce::AudioBuffer<float>&, double, double, const juce::File&,
                           const std::function<void(float)>&, const ampsurd::screen::Overlay*,
                           const std::vector<ampsurd::video::Cut>*)
{
    return "Saving videos is not available on this system.";
}
