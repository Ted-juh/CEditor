#pragma once

#include "HostTypes.h"

// EditorSnapshot — the plug-in's own window, turned into a thumbnail.
//
// WHY THIS IS NOT ONE LINE OF A COMPONENT SNAPSHOT. A hosted VST3 editor does not paint itself
// with the host's GUI toolkit. On Windows the old framework embedded it as a wrapper component
// whose own paint() filled black, and the plug-in drew into a foreign HWND that the OS composites
// on top. Ask that component for a snapshot and you get the black fill — a perfectly valid image
// of nothing, which would then be cached for ever as the plug-in's face. So the capture has to go
// to the window, not the component, and the result has to be checked before it is believed.
//
// THE RULE THAT DECIDES THE DESIGN: a wrong thumbnail is worse than no thumbnail. Every path
// here can return an empty image, and an empty image means the caller keeps the generated
// tile. Nothing is cached on a maybe.
//
// Native captures use the embedded HWND on Windows and the worker's X11 drawable on Linux.
//
// ported: the picture is EditorImage, plain 8-bit RGBA rows, and the PNG is written by our own
// small writer (zlib "stored" blocks, CRC-32 and Adler-32: bigger than a deflated file, read the
// same by every PNG reader). The editor is no longer a GUI component here: a caller hands
// capture() the ForeignWindowSource it has (the worker's editor window), and the in-process
// component snapshot the old capture fell back to is gone with the GUI toolkit.

namespace conspire::host
{

/** The editor pane's picture of a plug-in's window: width × height pixels, four bytes each, in
    the order red, green, blue, alpha, rows top to bottom. An image with no pixels is empty. */
struct EditorImage
{
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba;

    bool isValid() const noexcept
    {
        return width > 0 && height > 0 && rgba.size() == static_cast<size_t> (width) * static_cast<size_t> (height) * 4;
    }

    const std::uint8_t* pixel (int x, int y) const noexcept
    {
        return rgba.data() + (static_cast<size_t> (y) * static_cast<size_t> (width) + static_cast<size_t> (x)) * 4;
    }

    std::uint8_t* pixel (int x, int y) noexcept
    {
        return rgba.data() + (static_cast<size_t> (y) * static_cast<size_t> (width) + static_cast<size_t> (x)) * 4;
    }

    static EditorImage blank (int w, int h)
    {
        EditorImage image;
        image.width = std::max (0, w);
        image.height = std::max (0, h);
        image.rgba.assign (static_cast<size_t> (image.width) * static_cast<size_t> (image.height) * 4, 0);
        return image;
    }
};

namespace editorSnapshot
{

/** The largest edge a cached thumbnail is stored at. Big enough that a future larger tile
    still looks right, small enough that a hundred of them are a few megabytes. */
constexpr int thumbnailMaxEdge = 256;

/** True when every pixel is the same colour. That is what a plug-in that ignored WM_PRINT
    gives back, and what an editor captured before it painted gives back, and both would be
    cached as a solid square if nobody looked. Also true for an empty image. */
bool isBlank (const EditorImage& image);

/** The image scaled so its longest edge is at most maxEdge, preserving aspect. Smaller
    images are returned unchanged — upscaling a small editor into a big blurry thumbnail is
    not an improvement. (ported: an area average over each target pixel's source rectangle.) */
EditorImage downscaled (const EditorImage& image, int maxEdge);

/** The image as the bytes of a PNG file (ours: 8-bit RGBA, stored blocks). */
std::string encodePng (const EditorImage& image);

/** Writes the image as a PNG, creating parent directories. A blank image is refused by
    default, so a caller cannot accidentally cache the black rectangle a plug-in that ignored
    WM_PRINT hands back. Pass rejectBlank = false for a picture a PERSON chose: a flat orange
    square is a strange thing to want and it is still what they asked for, and there is no
    guessing involved to protect them from. */
bool writePng (const EditorImage& image, const fs::path& destination, bool rejectBlank = true);

/** An editor whose pixels live in a native window it borrows rather than wraps: the isolated
    worker's editor (IsolatedPluginProxy's editor window), a window owned by ANOTHER PROCESS and
    parented into ours. Without saying where that window is, a capture would photograph what is
    underneath — a flat fill once the plug-in covers it, or the "Opening …" placeholder before
    it does, which is the one picture that must never become a plug-in's face. 0 = the window is
    not there yet: nothing to capture. */
struct ForeignWindowSource
{
    virtual ~ForeignWindowSource() = default;
    virtual std::int64_t foreignWindowHandle() const = 0;
    // Platforms without cross-process window capture can supply the worker's pixels.
    virtual EditorImage foreignWindowSnapshot() { return {}; }
};

#if defined (__linux__)
EditorImage captureX11Editor (std::uint32_t window);
#endif

/** A native window's own pixels (an HWND on Windows, an X11 window on Linux), or an empty image
    when the platform could not get them or they are blank. */
EditorImage captureWindowHandle (std::int64_t handle);

/** The editor's own pixels, or an empty image when the platform could not get them. */
EditorImage capture (ForeignWindowSource& editor);

} // namespace editorSnapshot
} // namespace conspire::host
