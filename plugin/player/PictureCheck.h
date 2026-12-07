#pragma once

// Is a camera picture a real picture? (owner 2026-12-07: "every new source of video creates a problem" - DroidCam sent
// flat green pictures at sizes its phone app was not set to; a covered lens or a camera still starting sends black.)
// A picture that is one flat colour everywhere - no light, no noise - carries no video. A real scene, even a dark
// room or a green backdrop, has noise in it. A sample grid is enough. Used by the camera on Windows and macOS.

#include <cstdlib>
#include <juce_graphics/juce_graphics.h>

namespace ampsurd::video
{
// true = the picture is one flat colour (returned in `colour`)
inline bool isFlatPicture(const juce::Image& img, juce::Colour& colour)
{
    if (!img.isValid() || img.getWidth() < 16 || img.getHeight() < 12) return false;
    const juce::Image::BitmapData bd(img, juce::Image::BitmapData::readOnly);
    const auto first = bd.getPixelColour(img.getWidth() / 2, img.getHeight() / 2);
    for (int gy = 1; gy < 12; ++gy)
        for (int gx = 1; gx < 16; ++gx)
        {
            const auto c = bd.getPixelColour(gx * (img.getWidth() - 1) / 16, gy * (img.getHeight() - 1) / 12);
            if (std::abs(c.getRed() - first.getRed()) > 4 || std::abs(c.getGreen() - first.getGreen()) > 4
                || std::abs(c.getBlue() - first.getBlue()) > 4)
                return false;
        }
    colour = first;
    return true;
}

// "green", "black" ... for the messages
inline juce::String flatColourName(juce::Colour c)
{
    const int r = c.getRed(), g = c.getGreen(), b = c.getBlue();
    if (r < 40 && g < 40 && b < 40) return "black";
    if (g > 60 && r < 40 && b < 40) return "green";
    if (r > 215 && g > 215 && b > 215) return "white";
    if (b > 60 && r < 40 && g < 40) return "blue";
    return "one-colour";
}

// shown to the user when a camera sends only flat pictures at every size it was tried at
inline juce::String flatPictureMessage(juce::Colour c, bool sizeChoice)
{
    const auto name = flatColourName(c);
    juce::String s = "The camera sends only a plain " + name + " picture. ";
    if (name == "black")
        s << "Check that nothing covers the lens (a cover or privacy switch) and that no other app is using the camera. ";
    else
        s << "If it is a phone or virtual camera app (e.g. DroidCam), check that the app is running and set its video size "
             "in the app (640x480 or 1280x720). ";
    if (sizeChoice) s << "You can also choose another SIZE next to the camera.";
    else s << "Then choose the camera again.";
    return s;
}
} // namespace ampsurd::video
