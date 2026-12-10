// The CLIPS timeline's MP4 on platforms without a video framework (Linux test builds): not available.
#include "ArrangeRender.h"

namespace ampsurd::arrange
{
std::unique_ptr<VideoOut> openMp4Writer(const juce::File&, int, int) { return nullptr; }
} // namespace ampsurd::arrange
