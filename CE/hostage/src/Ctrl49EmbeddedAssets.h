// Embedded assets for HoSTage's CTRL49 front panel: the Lua display page, the four PNGs it draws
// with, and the window icon. Definitions are generated at build time by
// CE/hostage/cmake/EmbedCtrl49Assets.cmake from the authoritative files in tools/ctrl49 and
// tools/installer.
//
// ported: the old header also declared CONspire's bridge assets (its Lua pages, the default
// assignment and preset bank, the GAIA profile). Those belong to CONspire's bridge, not HoSTage,
// and are not embedded here.

#pragma once

namespace conspire::ctrl49::assets
{

extern const unsigned char kHostagePageLua[];     extern const unsigned int kHostagePageLuaSize;
extern const unsigned char kKnobStripPng[];       extern const unsigned int kKnobStripPngSize;
extern const unsigned char kLiveKnobsPng[];       extern const unsigned int kLiveKnobsPngSize;
extern const unsigned char kLiveNeonPng[]; extern const unsigned int kLiveNeonPngSize;
extern const unsigned char kHostageIconSvg[];     extern const unsigned int kHostageIconSvgSize;
extern const unsigned char kHostageLogoPng[];     extern const unsigned int kHostageLogoPngSize;

} // namespace conspire::ctrl49::assets
