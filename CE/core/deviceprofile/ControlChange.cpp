#include "ControlChange.h"
#include "Wire.h"

namespace conspire::device
{
using namespace wire;
std::vector<ControlChange> controlChanges (const cv::Object& profile, const cv::Object& parameter,
                                           const cv::Object& recipe, const cv::Value& input)
{
    const auto* channel = recipe.find ("channel");
    if (channel && channel->isString() && channel->asString().starts_with ('$'))
        channel = &required (required (profile, "variables").asObject(), channel->asString().substr (1));
    const auto ch = channel ? channel->asInt() : 1;
    if (ch < 1 || ch > 16) throw Error ("Channel outside 1-16");
    std::vector<ControlChange> result;
    const auto send = [&] (std::int64_t controller, std::int64_t value)
    {
        result.push_back ({ static_cast<Byte> (0xb0 + ch - 1), dataByte (controller), dataByte (value) });
    };
    const auto encoded = encode (parameter, input);
    if (encoded.empty() || encoded.size() > 2) throw Error ("Expected one or two control bytes");
    const auto& kind = required (recipe, "kind").asString();
    const bool wide = encoded.size() == 2;
    const bool reversed = wide && required (required (parameter, "encoding").asObject(), "type").asString().ends_with ("14-lsb-msb");
    const auto coarse = encoded[reversed ? 1 : 0];
    const auto fine = wide ? encoded[reversed ? 0 : 1] : 0;
    if (kind == "cc")
    {
        const auto cc = required (recipe, "controller").asInt();
        if (const auto* lsb = recipe.find ("lsbController"))
        {
            if (lsb->asInt() == cc) throw Error ("Duplicate coarse and fine controller");
            send (cc, coarse);
            send (lsb->asInt(), fine);
        }
        else send (cc, encoded.front());
    }
    else if (kind == "ccSequence")
    {
        const auto& steps = required (recipe, "messages").asArray();
        if (steps.empty()) throw Error ("Empty CC sequence");
        for (const auto& step : steps)
        {
            const auto cc = required (step.asObject(), "controller").asInt();
            const auto& source = required (step.asObject(), "value");
            if (source.isInt()) send (cc, source.asInt());
            else
            {
                const auto& ref = source.asString();
                if (ref.size() != 6 || !ref.starts_with ("$byte") || ref.back() < '0' || ref.back() > '9')
                    throw Error ("Invalid encoded byte reference");
                const auto index = static_cast<std::size_t> (ref.back() - '0');
                if (index >= encoded.size()) throw Error ("Missing encoded byte");
                send (cc, encoded[index]);
            }
        }
    }
    else if (kind == "nrpn" || kind == "rpn")
    {
        const int select = kind == "nrpn" ? 99 : 101;
        send (select, required (recipe, "parameterMsb").asInt());
        send (select - 1, required (recipe, "parameterLsb").asInt());
        if (recipe.find ("lowBitsController") || recipe.find ("lowBits"))
        {
            const auto bits = required (recipe, "lowBits").asInt();
            if (bits < 1 || bits > 7) throw Error ("Invalid low bit count");
            const int value = wide ? (coarse << 7) | fine : coarse;
            send (required (recipe, "lowBitsController").asInt(), value & ((1 << bits) - 1));
            send (6, value >> bits);
        }
        else if (number (recipe, "valueResolution", 7) == 14)
        {
            send (6, wide ? coarse : 0);
            send (38, wide ? fine : coarse);
        }
        else send (6, encoded.front());
        if (const auto* close = recipe.find ("nullAfterSend"); close && close->asBool())
        {
            send (select, 127);
            send (select - 1, 127);
        }
    }
    else throw Error ("Unsupported control change recipe " + kind);
    return result;
}
}
