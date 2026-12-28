// cr/Quantize.h — launch quantization: when a clip, scene or pattern change may take effect.
// (The transport's enum; it lives here because the saved model names it.)

#pragma once

#include <string_view>

namespace conspire::perf
{

enum class Quantize : int
{
    immediate = 0,
    sixteenth,
    eighth,
    beat,
    halfBar,
    bar,
    twoBars,
    fourBars,
};

inline const char* quantizeName (Quantize q) noexcept
{
    switch (q)
    {
        case Quantize::immediate: return "immediate";
        case Quantize::sixteenth: return "1/16";
        case Quantize::eighth:    return "1/8";
        case Quantize::beat:      return "beat";
        case Quantize::halfBar:   return "1/2 bar";
        case Quantize::bar:       return "bar";
        case Quantize::twoBars:   return "2 bars";
        case Quantize::fourBars:  return "4 bars";
    }
    return "bar";
}

inline Quantize quantizeFromName (std::string_view name) noexcept
{
    for (int i = 0; i <= (int) Quantize::fourBars; ++i)
        if (name == quantizeName ((Quantize) i))
            return (Quantize) i;
    return Quantize::bar;
}

} // namespace conspire::perf
