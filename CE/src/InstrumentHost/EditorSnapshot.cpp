#include "EditorSnapshot.h"

#include <cstring>

#if JUCE_WINDOWS
 // HWNDComponent is how JUCE wraps a foreign window, which is what a vendor editor is.
 #include <juce_gui_extra/juce_gui_extra.h>
 #include <windows.h>
#elif JUCE_LINUX
 #include <xcb/xcb.h>
 #include <cstdlib>
#endif

namespace conspire::host::editorSnapshot
{

bool isBlank (const juce::Image& image)
{
    if (! image.isValid() || image.getWidth() < 2 || image.getHeight() < 2)
        return true;

    const juce::Image::BitmapData pixels (image, juce::Image::BitmapData::readOnly);
    const auto first = pixels.getPixelColour (0, 0);

    // A sparse walk, not every pixel: a solid fill is solid everywhere, and this runs on the
    // message thread right after an editor opens. Prime-ish steps so a regular pattern of
    // stripes cannot align with the sampling and read as flat.
    for (int y = 0; y < image.getHeight(); y += juce::jmax (1, image.getHeight() / 37))
        for (int x = 0; x < image.getWidth(); x += juce::jmax (1, image.getWidth() / 41))
            if (pixels.getPixelColour (x, y) != first)
                return false;

    return true;
}

juce::Image downscaled (const juce::Image& image, int maxEdge)
{
    if (! image.isValid() || maxEdge <= 0)
        return {};

    const auto longest = juce::jmax (image.getWidth(), image.getHeight());
    if (longest <= maxEdge)
        return image;

    const auto scale = (double) maxEdge / (double) longest;
    return image.rescaled (juce::jmax (1, juce::roundToInt (image.getWidth()  * scale)),
                           juce::jmax (1, juce::roundToInt (image.getHeight() * scale)),
                           juce::Graphics::highResamplingQuality);
}

bool writePng (const juce::Image& image, const juce::File& destination, bool rejectBlank)
{
    // The blank check lives here as well as at the call site on purpose: this is the last
    // place before a picture becomes permanent, and "cached a black square for ever" is the
    // failure that has no recovery short of the user finding the cache folder.
    if (rejectBlank && isBlank (image))
        return false;

    if (! image.isValid())
        return false;

    destination.getParentDirectory().createDirectory();
    juce::TemporaryFile temp (destination);

    {
        juce::FileOutputStream stream (temp.getFile());
        if (! stream.openedOk())
            return false;

        juce::PNGImageFormat png;
        if (! png.writeImageToStream (image, stream))
            return false;
    }

    return temp.overwriteTargetFileWithTemporary();
}

#if JUCE_WINDOWS
namespace
{
/** The embedded window a hosted editor draws into, or null when the editor is ordinary JUCE.
    Found by type rather than by format: JUCE wraps every foreign Windows view in an
    HWNDComponent, so this works for whatever the editor turns out to be without this file
    knowing anything about VST3. */
HWND findEmbeddedWindow (juce::Component& component)
{
    if (auto* embedded = dynamic_cast<juce::HWNDComponent*> (&component))
        if (auto* handle = embedded->getHWND())
            return (HWND) handle;

    for (auto* child : component.getChildren())
        if (auto found = findEmbeddedWindow (*child))
            return found;

    return {};
}

/** Copies a device-independent bitmap's pixels into a JUCE image.

    The alpha channel is forced opaque. PrintWindow and BitBlt both leave it at zero for
    windows that never had one, and a fully transparent image is not obviously wrong until it
    renders as nothing at all — which is a much harder bug to see than a black square. */
juce::Image imageFromDib (const void* bits, int width, int height)
{
    juce::Image image (juce::Image::ARGB, width, height, false);
    const juce::Image::BitmapData destination (image, juce::Image::BitmapData::writeOnly);
    const auto* source = static_cast<const juce::uint8*> (bits);

    for (int y = 0; y < height; ++y)
    {
        const auto* in = source + (size_t) y * (size_t) width * 4;
        auto* out = destination.getLinePointer (y);

        for (int x = 0; x < width; ++x)
        {
            juce::PixelARGB pixel;
            pixel.setARGB (255, in[x * 4 + 2], in[x * 4 + 1], in[x * 4 + 0]);
            ((juce::PixelARGB*) out)[x] = pixel;
        }
    }

    return image;
}

juce::Image captureWindow (HWND window)
{
    RECT rect {};
    if (! GetWindowRect (window, &rect))
        return {};

    const int width  = rect.right - rect.left;
    const int height = rect.bottom - rect.top;

    // An editor 8000 pixels wide is a plug-in reporting nonsense, not a thumbnail worth
    // allocating 250MB for.
    if (width < 2 || height < 2 || width > 4096 || height > 4096)
        return {};

    auto* screenDc = GetDC (nullptr);
    auto* memoryDc = CreateCompatibleDC (screenDc);

    BITMAPINFO info {};
    info.bmiHeader.biSize        = sizeof (BITMAPINFOHEADER);
    info.bmiHeader.biWidth       = width;
    info.bmiHeader.biHeight      = -height;    // negative: top-down, matching JUCE's row order
    info.bmiHeader.biPlanes      = 1;
    info.bmiHeader.biBitCount    = 32;
    info.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    auto* dib = CreateDIBSection (screenDc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    juce::Image result;

    if (dib != nullptr && bits != nullptr)
    {
        auto* previous = SelectObject (memoryDc, dib);

        // Three attempts, cheapest and most correct first.
        //
        //   PW_RENDERFULLCONTENT is what reaches a plug-in drawing through DirectComposition
        //   or Direct3D, which most modern GUIs do. It is Windows 8.1 and later; an older
        //   system ignores the flag rather than failing, which is the same as attempt two.
        //
        //   Plain PrintWindow covers a plug-in that answers WM_PRINT the old way.
        //
        //   The blit from the window's own DC covers a plain GDI plug-in that answers
        //   neither. It reads what is currently on that window's surface, so it is last: it
        //   is the one that can pick up whatever is overlapping.
        const auto attempt = [&] (auto&& body)
        {
            if (result.isValid())
                return;

            std::memset (bits, 0, (size_t) width * (size_t) height * 4);
            if (! body())
                return;

            auto candidate = imageFromDib (bits, width, height);
            if (! isBlank (candidate))
                result = std::move (candidate);
        };

        attempt ([&] { return PrintWindow (window, memoryDc, 2 /* PW_RENDERFULLCONTENT */) != 0; });
        attempt ([&] { return PrintWindow (window, memoryDc, 0) != 0; });
        attempt ([&]
        {
            auto* windowDc = GetDC (window);
            if (windowDc == nullptr)
                return false;

            const auto ok = BitBlt (memoryDc, 0, 0, width, height, windowDc, 0, 0, SRCCOPY) != 0;
            ReleaseDC (window, windowDc);
            return ok;
        });

        SelectObject (memoryDc, previous);
        DeleteObject (dib);
    }

    DeleteDC (memoryDc);
    ReleaseDC (nullptr, screenDc);
    return result;
}
} // namespace
#elif JUCE_LINUX
namespace
{
template <typename T> auto ownReply (T* reply)
{
    return std::unique_ptr<T, decltype (&std::free)> (reply, &std::free);
}

juce::Image captureWindow (xcb_window_t window)
{
    std::unique_ptr<xcb_connection_t, decltype (&xcb_disconnect)> connection (xcb_connect (nullptr, nullptr), &xcb_disconnect);
    auto* server = connection.get();
    if (!server || xcb_connection_has_error (server)) return {};

    const auto geometryRequest = xcb_get_geometry (server, window);
    const auto attrsRequest = xcb_get_window_attributes (server, window);
    auto geometry = ownReply (xcb_get_geometry_reply (server, geometryRequest, nullptr));
    auto attrs = ownReply (xcb_get_window_attributes_reply (server, attrsRequest, nullptr));
    if (!geometry || !attrs || attrs->map_state != XCB_MAP_STATE_VIEWABLE) return {};
    const int width = geometry->width, height = geometry->height;
    if (width < 2 || height < 2 || width > 4096 || height > 4096 || window == geometry->root) return {};

    const auto* setup = xcb_get_setup (server);
    const xcb_visualtype_t* visual = nullptr;
    for (auto screen = xcb_setup_roots_iterator (setup); screen.rem; xcb_screen_next (&screen))
    {
        if (screen.data->root != geometry->root) continue;
        for (auto depth = xcb_screen_allowed_depths_iterator (screen.data); depth.rem; xcb_depth_next (&depth))
            for (auto v = xcb_depth_visuals_iterator (depth.data); v.rem; xcb_visualtype_next (&v))
                if (v.data->visual_id == attrs->visual) visual = v.data;
    }
    if (!visual || visual->_class != XCB_VISUAL_CLASS_TRUE_COLOR) return {};

    auto format = xcb_setup_pixmap_formats_iterator (setup);
    while (format.rem && format.data->depth != geometry->depth) xcb_format_next (&format);
    if (!format.rem) return {};
    const int bits = format.data->bits_per_pixel, pad = format.data->scanline_pad;
    if ((bits != 16 && bits != 24 && bits != 32) || (pad != 8 && pad != 16 && pad != 32)) return {};
    const int stride = ((width * bits + pad - 1) / pad) * (pad / 8);
    // Request only the worker's editor drawable. Resizing or closing it can invalidate the request.
    const auto request = xcb_get_image (server, XCB_IMAGE_FORMAT_Z_PIXMAP, window, 0, 0,
                                        geometry->width, geometry->height, UINT32_MAX);
    auto reply = ownReply (xcb_get_image_reply (server, request, nullptr));
    if (!reply || reply->depth != geometry->depth || xcb_get_image_data_length (reply.get()) < stride * height) return {};
    const auto* source = xcb_get_image_data (reply.get());
    const auto channel = [] (uint32_t value, uint32_t mask) -> uint8_t
    {
        if (!mask) return 0;
        const auto unit = mask & (0u - mask);
        return static_cast<uint8_t> ((uint64_t ((value & mask) / unit) * 255) / (mask / unit));
    };
    const bool littleEndian = setup->image_byte_order == XCB_IMAGE_ORDER_LSB_FIRST;
    const int bytes = bits / 8;
    juce::Image image (juce::Image::ARGB, width, height, false);
    {
        juce::Image::BitmapData pixels (image, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < height; ++y)
        {
            auto* row = reinterpret_cast<juce::PixelARGB*> (pixels.getLinePointer (y));
            const auto* in = source + y * stride;
            for (int x = 0; x < width; ++x, in += bytes)
            {
                uint32_t value = 0;
                for (int b = 0; b < bytes; ++b)
                    value |= uint32_t (in[b]) << (8 * (littleEndian ? b : bytes - b - 1));
                row[x].setARGB (255, channel (value, visual->red_mask), channel (value, visual->green_mask),
                                channel (value, visual->blue_mask));
            }
        }
    }
    return isBlank (image) ? juce::Image() : image;
}
} // namespace

juce::Image captureX11Editor (juce::uint32 window) { return captureWindow (window); }
#endif

juce::Image capture (juce::Component& editor)
{
    if (editor.getWidth() < 2 || editor.getHeight() < 2)
        return {};

    // A borrowed window from another process: its pixels are there and nowhere else. Until it
    // exists there is nothing to photograph, and the component underneath is a placeholder.
    if (auto* foreign = dynamic_cast<ForeignWindowSource*> (&editor))
    {
        if (auto snapshot = foreign->foreignWindowSnapshot(); snapshot.isValid())
            return isBlank (snapshot) ? juce::Image() : snapshot;
       #if JUCE_WINDOWS
        if (const auto handle = foreign->foreignWindowHandle(); handle != 0)
            return captureWindow ((HWND) (juce::pointer_sized_int) handle);
       #elif JUCE_LINUX
        if (const auto handle = foreign->foreignWindowHandle(); handle > 0 && handle <= UINT32_MAX)
            return captureWindow (static_cast<xcb_window_t> (handle));
       #endif
        return {};
    }

   #if JUCE_WINDOWS
    // The embedded window first: for a vendor editor that is where the pixels actually are,
    // and the component on top of it paints black.
    if (auto window = findEmbeddedWindow (editor))
        if (auto captured = captureWindow (window); captured.isValid())
            return captured;
   #endif

    // A JUCE-drawn editor — the generic parameter editor, or a plug-in written in JUCE drawn in-process.
    auto snapshot = editor.createComponentSnapshot (editor.getLocalBounds(), false);
    return isBlank (snapshot) ? juce::Image() : snapshot;
}

} // namespace conspire::host::editorSnapshot
