#include "EditorSnapshot.h"
#include "ZipWriter.h"

#include <cstring>

#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#elif defined (__linux__) && defined (HOSTAGE_HAVE_XCB)
 #include <xcb/xcb.h>
 #include <cstdlib>
#endif

namespace conspire::host::editorSnapshot
{

bool isBlank (const EditorImage& image)
{
    if (! image.isValid() || image.width < 2 || image.height < 2)
        return true;

    const auto* first = image.pixel (0, 0);

    // A sparse walk, not every pixel: a solid fill is solid everywhere, and this runs on the
    // message thread right after an editor opens. Prime-ish steps so a regular pattern of
    // stripes cannot align with the sampling and read as flat.
    for (int y = 0; y < image.height; y += std::max (1, image.height / 37))
        for (int x = 0; x < image.width; x += std::max (1, image.width / 41))
            if (std::memcmp (image.pixel (x, y), first, 4) != 0)
                return false;

    return true;
}

EditorImage downscaled (const EditorImage& image, int maxEdge)
{
    if (! image.isValid() || maxEdge <= 0)
        return {};

    const auto longest = std::max (image.width, image.height);
    if (longest <= maxEdge)
        return image;

    const auto scale = (double) maxEdge / (double) longest;
    auto result = EditorImage::blank (std::max (1, roundToInt (image.width  * scale)),
                                      std::max (1, roundToInt (image.height * scale)));

    // Each target pixel is the average of the source pixels its area covers, whole pixels only:
    // at these ratios (a 1000-pixel editor to 256) the fractions at the edges do not show.
    for (int y = 0; y < result.height; ++y)
    {
        const int y0 = (int) ((long long) y * image.height / result.height);
        const int y1 = std::max (y0 + 1, (int) ((long long) (y + 1) * image.height / result.height));
        for (int x = 0; x < result.width; ++x)
        {
            const int x0 = (int) ((long long) x * image.width / result.width);
            const int x1 = std::max (x0 + 1, (int) ((long long) (x + 1) * image.width / result.width));
            std::uint64_t sum[4] {};
            for (int sy = y0; sy < y1; ++sy)
                for (int sx = x0; sx < x1; ++sx)
                {
                    const auto* p = image.pixel (sx, sy);
                    for (int c = 0; c < 4; ++c) sum[c] += p[c];
                }
            const auto count = (std::uint64_t) (y1 - y0) * (std::uint64_t) (x1 - x0);
            auto* out = result.pixel (x, y);
            for (int c = 0; c < 4; ++c)
                out[c] = (std::uint8_t) ((sum[c] + count / 2) / count);
        }
    }
    return result;
}

namespace
{
void putBigEndian32 (std::string& out, std::uint32_t value)
{
    out += (char) (value >> 24); out += (char) (value >> 16); out += (char) (value >> 8); out += (char) value;
}

void addChunk (std::string& png, const char* type, std::string_view data)
{
    putBigEndian32 (png, (std::uint32_t) data.size());
    std::string typed (type, 4);
    typed.append (data);
    png += typed;
    putBigEndian32 (png, ZipWriter::crc32 (typed));
}

std::uint32_t adler32 (std::string_view bytes)
{
    std::uint32_t a = 1, b = 0;
    constexpr std::uint32_t modulus = 65521;
    std::size_t at = 0;
    while (at < bytes.size())
    {
        // 5552 is the most bytes that cannot overflow the sums before the modulus is taken.
        const auto run = std::min<std::size_t> (5552, bytes.size() - at);
        for (std::size_t i = 0; i < run; ++i)
        {
            a += (std::uint8_t) bytes[at + i];
            b += a;
        }
        a %= modulus;
        b %= modulus;
        at += run;
    }
    return (b << 16) | a;
}
}

std::string encodePng (const EditorImage& image)
{
    if (! image.isValid())
        return {};

    // The rows, each with filter type 0 (none) in front.
    const auto rowBytes = (size_t) image.width * 4;
    std::string raw;
    raw.reserve ((rowBytes + 1) * (size_t) image.height);
    for (int y = 0; y < image.height; ++y)
    {
        raw += '\0';
        raw.append (reinterpret_cast<const char*> (image.pixel (0, y)), rowBytes);
    }

    // zlib: a header for no compression, the rows in stored blocks of at most 65,535 bytes,
    // and the Adler-32 of the rows.
    std::string zlib;
    zlib += (char) 0x78;
    zlib += (char) 0x01;
    size_t at = 0;
    do
    {
        const auto length = std::min<size_t> (65535, raw.size() - at);
        const bool last = at + length == raw.size();
        zlib += (char) (last ? 1 : 0);
        zlib += (char) (length & 0xff);
        zlib += (char) (length >> 8);
        zlib += (char) (~length & 0xff);
        zlib += (char) ((~length >> 8) & 0xff);
        zlib.append (raw, at, length);
        at += length;
    } while (at < raw.size());
    putBigEndian32 (zlib, adler32 (raw));

    std::string png ("\x89PNG\r\n\x1a\n", 8);
    std::string header;
    putBigEndian32 (header, (std::uint32_t) image.width);
    putBigEndian32 (header, (std::uint32_t) image.height);
    header += (char) 8;    // bits per channel
    header += (char) 6;    // RGBA
    header += (char) 0;    // compression: deflate (here, stored blocks)
    header += (char) 0;    // filter method
    header += (char) 0;    // no interlace
    addChunk (png, "IHDR", header);
    addChunk (png, "IDAT", zlib);
    addChunk (png, "IEND", {});
    return png;
}

bool writePng (const EditorImage& image, const fs::path& destination, bool rejectBlank)
{
    // The blank check lives here as well as at the call site on purpose: this is the last
    // place before a picture becomes permanent, and "cached a black square for ever" is the
    // failure that has no recovery short of the user finding the cache folder.
    if (rejectBlank && isBlank (image))
        return false;

    if (! image.isValid())
        return false;

    // ported: the old temporary file and its overwrite are writeTextAtomically's (beside the
    // target, then moved over it), which also makes the parent directories.
    return writeTextAtomically (destination, encodePng (image));
}

#if defined (_WIN32)
namespace
{
/** Copies a device-independent bitmap's pixels into an image.

    The alpha channel is forced opaque. PrintWindow and BitBlt both leave it at zero for
    windows that never had one, and a fully transparent image is not obviously wrong until it
    renders as nothing at all — which is a much harder bug to see than a black square. */
EditorImage imageFromDib (const void* bits, int width, int height)
{
    auto image = EditorImage::blank (width, height);
    const auto* source = static_cast<const std::uint8_t*> (bits);

    for (int y = 0; y < height; ++y)
    {
        const auto* in = source + (size_t) y * (size_t) width * 4;

        for (int x = 0; x < width; ++x)
        {
            auto* out = image.pixel (x, y);
            out[0] = in[x * 4 + 2];
            out[1] = in[x * 4 + 1];
            out[2] = in[x * 4 + 0];
            out[3] = 255;
        }
    }

    return image;
}

EditorImage captureWindow (HWND window)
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
    info.bmiHeader.biHeight      = -height;    // negative: top-down, matching our row order
    info.bmiHeader.biPlanes      = 1;
    info.bmiHeader.biBitCount    = 32;
    info.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    auto* dib = CreateDIBSection (screenDc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    EditorImage result;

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
#elif defined (__linux__)
#if defined (HOSTAGE_HAVE_XCB)
namespace
{
template <typename T> auto ownReply (T* reply)
{
    return std::unique_ptr<T, decltype (&std::free)> (reply, &std::free);
}

EditorImage captureWindow (xcb_window_t window)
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
    auto image = EditorImage::blank (width, height);
    for (int y = 0; y < height; ++y)
    {
        const auto* in = source + y * stride;
        for (int x = 0; x < width; ++x, in += bytes)
        {
            uint32_t value = 0;
            for (int b = 0; b < bytes; ++b)
                value |= uint32_t (in[b]) << (8 * (littleEndian ? b : bytes - b - 1));
            auto* out = image.pixel (x, y);
            out[0] = channel (value, visual->red_mask);
            out[1] = channel (value, visual->green_mask);
            out[2] = channel (value, visual->blue_mask);
            out[3] = 255;
        }
    }
    return isBlank (image) ? EditorImage() : image;
}
} // namespace

EditorImage captureX11Editor (std::uint32_t window) { return captureWindow (window); }
#else
// ported: built without the X11 client library (libxcb's headers were not found at configure
// time), so there is no capture: every editor keeps its generated tile.
EditorImage captureX11Editor (std::uint32_t) { return {}; }
#endif
#endif

EditorImage captureWindowHandle (std::int64_t handle)
{
   #if defined (_WIN32)
    if (handle != 0)
        return captureWindow ((HWND) (std::intptr_t) handle);
   #elif defined (__linux__)
    if (handle > 0 && handle <= UINT32_MAX)
        return captureX11Editor (static_cast<std::uint32_t> (handle));
   #else
    (void) handle;
   #endif
    return {};
}

EditorImage capture (ForeignWindowSource& editor)
{
    // A borrowed window from another process: its pixels are there and nowhere else. Until it
    // exists there is nothing to photograph, and the component underneath is a placeholder.
    if (auto snapshot = editor.foreignWindowSnapshot(); snapshot.isValid())
        return isBlank (snapshot) ? EditorImage() : snapshot;
    return captureWindowHandle (editor.foreignWindowHandle());
}

} // namespace conspire::host::editorSnapshot
