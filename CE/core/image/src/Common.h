#pragma once
// Small things the three decoders share.

#include "ci/Image.h"

namespace ci::detail
{

// Empty when a picture of this size may be decoded, else why not.
inline std::string sizeProblem (std::uint64_t width, std::uint64_t height, const Limits& limits)
{
    if (width == 0 || height == 0)
        return "The picture has no size.";
    if (width > std::uint64_t (limits.maxSide) || height > std::uint64_t (limits.maxSide))
        return "The picture is " + std::to_string (width) + " x " + std::to_string (height)
             + " pixels; the most allowed on a side is " + std::to_string (limits.maxSide) + ".";
    if (width * height > limits.maxPixels)
        return "The picture is " + std::to_string (width) + " x " + std::to_string (height)
             + " pixels, more than the " + std::to_string (limits.maxPixels) + " allowed.";
    return {};
}

inline Decoded failure (std::string why)
{
    Decoded d;
    d.error = std::move (why);
    return d;
}

inline Image blankImage (int width, int height)
{
    Image image;
    image.width = width;
    image.height = height;
    image.rgba.assign (std::size_t (width) * std::size_t (height) * 4, 0);
    return image;
}

} // namespace ci::detail
