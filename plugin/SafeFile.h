// SafeFile: writes a file through a short temporary file and moves it into place.
//
// Why: Windows' classic file functions stop at 259 characters (MAX_PATH). JUCE's TemporaryFile(target) puts its
// temporary file next to the target and adds "_temp" + up to 8 hex digits to the name - a target of 247..259
// characters (owner 2026-12-12: an exported pack with a 249-character path) could therefore never be written,
// although the target itself would have fitted. Here the data goes into a short file in the system's temp folder
// first, and Windows moves it with the "\\?\" long-path form (up to ~32 000 characters, any drive, replacing an
// existing file). When something fails, the message says why and what to do.
#pragma once

#include <juce_core/juce_core.h>
#include <functional>

namespace ampsurd::files
{
// Writes target. writer() fills the stream and returns false if it could not. what = "the pack", "the preset" ...
// On failure returns false with error = one or two plain sentences (cause + what to do), the path included.
bool writeSafely(const juce::File& target, const std::function<bool(juce::OutputStream&)>& writer,
                 juce::String& error, const juce::String& what = "the file");

// Convenience: XML (presets, tones, EQ presets) and text.
bool writeXmlSafely(const juce::File& target, const juce::XmlElement& xml, juce::String& error, const juce::String& what);

// Long-path aware helpers (Windows: "\\?\" form; elsewhere plain). Used by the tests and for clean-up.
bool existsLong(const juce::File& f);
juce::int64 sizeLong(const juce::File& f);
bool readLong(const juce::File& f, juce::MemoryBlock& out);
bool deleteLong(const juce::File& f);
bool createDirectoryLong(const juce::File& dir); // creates missing parent folders too

// The message for a failed write of target (exposed for the tests). code = GetLastError() on Windows, errno elsewhere.
juce::String explainWriteError(const juce::File& target, int code, const juce::String& what);
} // namespace ampsurd::files
