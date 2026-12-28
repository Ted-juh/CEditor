#pragma once

#include "Ctrl49SurfaceBroker.h"

#include <filesystem>

namespace conspire::ctrl49
{
    // The CTRL49's fourth USB MIDI cable carries four rows of eight Mackie switches.
    inline void bindDeskButtonLights (Ctrl49SurfaceEndpoints& endpoints, std::function<bool(int,bool)> send)
    {
        const auto row = [&send](int first) {
            return [send, first](int strip, bool lit) {
                return strip >= 0 && strip < 8 && send(first+strip,lit);
            };
        };
        endpoints.setRedButtonLight = row(0);
        endpoints.setYellowButtonLight = row(8);
        endpoints.setBlueButtonLight = row(16);
        endpoints.setGreenButtonLight = row(24);
    }
    /** Opens the CTRL49 display output and VIP control input on the broker's discovery thread. */
    std::unique_ptr<Ctrl49SurfaceEndpoints> discoverCtrl49Endpoints (const std::filesystem::path& connectionLog);
}
