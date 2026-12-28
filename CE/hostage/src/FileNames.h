#pragma once
#include "HostTypes.h"

// FileNames — a name made fit to be a file's (ported: the old framework's legal-file-name
// function, which shows, players, products and sample pads used; ours).
//
// Taken out: control characters and what Windows refuses in a name (" * / : < > ? \ |). Cut to
// 128 characters, the extension kept. Nothing else changes: spaces, dots and every other letter
// stay, so a name that was already fine comes back as it was.

namespace conspire::host
{
inline std::string legalFileName (const std::string& name)
{
    std::vector<std::uint32_t> kept;
    for (const auto c : txt::codePoints (name))
        if (c >= 32 && c != 127 && ! (c < 128 && txt::containsChar ("\"*/:<>?\\|", (char) c)))
            kept.push_back (c);

    constexpr std::size_t maxLength = 128;
    if (kept.size() > maxLength)
    {
        std::size_t dot = kept.size();
        for (std::size_t i = kept.size(); i-- > 0;)
            if (kept[i] == '.') { dot = i; break; }
        const auto extension = dot < kept.size() && kept.size() - dot <= 12 ? kept.size() - dot : 0;
        std::vector<std::uint32_t> cut (kept.begin(), kept.begin() + (std::ptrdiff_t) (maxLength - extension));
        cut.insert (cut.end(), kept.end() - (std::ptrdiff_t) extension, kept.end());
        kept.swap (cut);
    }
    return txt::fromCodePoints (kept);
}
}
