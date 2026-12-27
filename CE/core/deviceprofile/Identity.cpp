#include "Identity.h"
#include <stdexcept>

namespace conspire::device
{
std::array<std::uint8_t, 6> identityRequestBytes (const cv::Object& profile)
{
    const auto* identity = profile.find ("identity");
    if (!identity || !identity->isObject())
        throw std::invalid_argument ("Profile has no identity declaration");

    const auto* id = identity->asObject().find ("requestDeviceId");
    std::uint8_t device = 0x7f; // broadcast
    if (id && !id->isNull())
    {
        if (id->isString() && id->asString().starts_with ('$'))
        {
            const auto* variables = profile.find ("variables");
            const auto name = id->asString().substr (1);
            id = variables && variables->isObject() ? variables->asObject().find (name) : nullptr;
        }
        if (!id || !id->isInt() || id->asInt() < 0 || id->asInt() > 127)
            throw std::invalid_argument ("Identity request device id must be 0-127");
        device = static_cast<std::uint8_t> (id->asInt());
    }
    return { 0xf0, 0x7e, device, 0x06, 0x01, 0xf7 };
}
}
