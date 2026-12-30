// Decodes the small pictures in tests/pictures and checks their size and a few pixels, then
// checks that oversized and broken files are refused, not decoded.
//
// The "quad" pictures are 24 x 16: red top left, green top right, blue bottom left, white bottom
// right. JPEG is lossy, so its pixels are checked to within a few steps.

#include "ci/Image.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>

namespace
{
int failures = 0, checks = 0;
void check (bool ok, const std::string& what)
{
    ++checks;
    if (! ok) { ++failures; std::printf ("FAIL %s\n", what.c_str()); }
}

std::string load (const std::string& name)
{
    std::ifstream in (std::string (CI_PICTURES_DIR) + "/" + name, std::ios::binary);
    return std::string ((std::istreambuf_iterator<char> (in)), std::istreambuf_iterator<char>());
}

struct Rgba { int r, g, b, a; };

bool near (const ci::Image& image, int x, int y, Rgba want, int tolerance)
{
    const auto* p = image.rgba.data() + (std::size_t (y) * std::size_t (image.width) + std::size_t (x)) * 4;
    return std::abs (p[0] - want.r) <= tolerance && std::abs (p[1] - want.g) <= tolerance
        && std::abs (p[2] - want.b) <= tolerance && std::abs (p[3] - want.a) <= tolerance;
}

void checkQuad (const std::string& name, int tolerance, bool grey = false, bool clearWhite = false)
{
    const auto d = ci::decode (load (name));
    check (d.ok(), name + " decodes" + (d.error.empty() ? "" : ": " + d.error));
    if (! d.ok()) return;
    check (d.image.width == 24 && d.image.height == 16, name + " is 24 x 16");
    // Grey pictures: the 4-bit PNG was written with 3, 11, 1 and 15; the JPEG by ImageMagick's grey.
    const Rgba red   = grey ? Rgba { 54, 54, 54, 255 }    : Rgba { 255, 0, 0, 255 };
    const Rgba green = grey ? Rgba { 182, 182, 182, 255 } : Rgba { 0, 255, 0, 255 };
    const Rgba blue  = grey ? Rgba { 18, 18, 18, 255 }    : Rgba { 0, 0, 255, 255 };
    const Rgba white = clearWhite ? Rgba { 0, 0, 0, 0 } : Rgba { 255, 255, 255, 255 };
    check (near (d.image, 2, 2, red, tolerance), name + " top left");
    check (near (d.image, 21, 2, green, tolerance), name + " top right");
    check (near (d.image, 2, 13, blue, tolerance), name + " bottom left");
    check (near (d.image, 21, 13, white, tolerance), name + " bottom right");
}

// A PNG of the given size with nothing after its header: enough to be refused for its size.
std::string pngHeaderOnly (std::uint32_t w, std::uint32_t h)
{
    std::string s ("\x89PNG\r\n\x1a\n", 8);
    s += std::string ("\0\0\0\x0dIHDR", 8);
    for (auto v : { w, h })
        for (int shift = 24; shift >= 0; shift -= 8) s += char ((v >> shift) & 0xFF);
    s += std::string ("\x08\x06\0\0\0", 5);
    s += std::string (4, '\0');                           // CRC, not checked
    return s;
}
}

int main()
{
    checkQuad ("quad-rgb-interlaced.png", 0);
    checkQuad ("quad-palette-2bit.png", 0);
    checkQuad ("quad-baseline-420.jpg", 8);
    checkQuad ("quad-progressive.jpg", 8);
    checkQuad ("quad-grey-progressive.jpg", 8, true);
    checkQuad ("quad-interlaced.gif", 0, false, true);

    {
        const auto d = ci::decode (load ("quad-grey-4bit.png"));
        check (d.ok() && d.image.width == 24, "4-bit grey PNG decodes");
        if (d.ok())
        {
            check (near (d.image, 2, 2, { 51, 51, 51, 255 }, 0), "4-bit grey 3 reads 51");
            check (near (d.image, 21, 13, { 255, 255, 255, 255 }, 0), "4-bit grey 15 reads 255");
        }
    }
    {
        // 13 x 11, 16-bit RGBA, pixel (x, y) = (5000x, 6000y, 700xy mod 65536, 65535 - 3000x).
        const auto d = ci::decode (load ("rgba-16bit.png"));
        check (d.ok() && d.image.width == 13 && d.image.height == 11, "16-bit RGBA PNG decodes");
        if (d.ok())
        {
            check (near (d.image, 1, 1, { 5000 >> 8, 6000 >> 8, 700 >> 8, (65535 - 3000) >> 8 }, 0), "16-bit pixel (1, 1)");
            check (near (d.image, 12, 10, { 60000 >> 8, 60000 >> 8, 84000 % 65536 >> 8, (65535 - 36000) >> 8 }, 0), "16-bit pixel (12, 10)");
        }
    }
    {
        // 7 x 5 RGB, all red but (1, 1) blue, and tRNS makes blue the transparent colour.
        const auto d = ci::decode (load ("rgb-key.png"));
        check (d.ok() && d.image.width == 7 && d.image.height == 5, "RGB PNG with tRNS decodes");
        if (d.ok())
        {
            check (near (d.image, 0, 0, { 255, 0, 0, 255 }, 0), "tRNS: red stays");
            check (near (d.image, 1, 1, { 0, 0, 255, 0 }, 0), "tRNS: blue is clear");
        }
    }

    // Refusals: too big for the limits, and before any pixels are made.
    {
        const auto d = ci::decode (pngHeaderOnly (20000, 10));
        check (! d.ok() && d.error.find ("16384") != std::string::npos, "PNG over 16384 a side refused: " + d.error);
        const auto e = ci::decode (pngHeaderOnly (16000, 16000));
        check (! e.ok() && e.error.find ("allowed") != std::string::npos, "PNG over 64 MP refused: " + e.error);

        std::string gif ("GIF89a", 6);
        gif += std::string ("\x10\x27\x10\x27\0\0\0", 7);  // 10000 x 10000 screen
        gif += std::string ("\x2c\0\0\0\0\x10\x27\x10\x27\0\x02\x02\x44\x01\0\x3b", 16);
        const auto g = ci::decode (gif);
        check (! g.ok() && g.error.find ("allowed") != std::string::npos, "GIF over 64 MP refused: " + g.error);

        std::string jpeg ("\xff\xd8\xff\xc0\0\x11\x08\x75\x30\x75\x30\x03\x01\x22\0\x02\x11\x01\x03\x11\x01\xff\xd9", 23);
        const auto j = ci::decode (jpeg);
        check (! j.ok() && j.error.find ("16384") != std::string::npos, "JPEG of 30000 x 30000 refused: " + j.error);

        // A file of little but scan headers: each scan has no data, and there are more than any picture has.
        std::string scans ("\xff\xd8\xff\xc4\0\x14\0\x01\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 24);
        scans += std::string ("\xff\xc2\0\x0b\x08\0\x10\0\x10\x01\x01\x11\0", 13);
        for (int i = 0; i < 300; ++i) scans += std::string ("\xff\xda\0\x08\x01\x01\0\0\0\0", 10);
        scans += "\xff\xd9";
        const auto many = ci::decode (scans);
        check (! many.ok() && many.error.find ("scans") != std::string::npos, "JPEG of 300 empty scans refused: " + many.error);

        ci::Limits small;
        small.maxSide = 16;
        const auto s = ci::decode (load ("quad-rgb-interlaced.png"), small);
        check (! s.ok(), "a caller's own smaller limit is kept");
    }

    // Broken files: refused or decoded, never a crash.
    {
        check (! ci::decode (std::string ("not a picture")).ok(), "text refused");
        check (! ci::decode (std::string()).ok(), "nothing refused");
        for (const char* name : { "quad-rgb-interlaced.png", "quad-progressive.jpg", "quad-interlaced.gif" })
        {
            const auto bytes = load (name);
            for (std::size_t cut = 0; cut < bytes.size(); cut += 7)
                ci::decode (bytes.substr (0, cut));
        }
        check (true, "cut-short files do not crash");
    }

    std::printf ("%d of %d checks passed\n", checks - failures, checks);
    return failures == 0 ? 0 : 1;
}
