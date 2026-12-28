#include "Identity.h"
#include "Decode.h"
#include <algorithm>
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

cv::Object identityReply (const cv::Object& profile, wire::View bytes)
{
    using namespace wire;
    const auto& declaration = required (profile, "identity").asObject();
    if (bytes.size() < 11 || bytes.front() != 0xf0 || bytes[1] != 0x7e ||
        bytes[3] != 6 || bytes[4] != 2 || bytes.back() != 0xf7)
        throw Error ("Invalid universal identity reply");
    for (const auto b : bytes.subspan (1, bytes.size() - 2)) dataByte (b);

    cv::Object result;
    auto body = bytes.first (bytes.size() - 1);
    const auto field = [&] (const char* key, std::size_t offset, std::size_t size)
    {
        const auto actual = slice (body, offset, size);
        const auto expected = std::string_view (key) == "deviceId" ? Bytes{} : pattern (profile, declaration.find (key));
        if ((std::string_view (key) == "manufacturerId" || !expected.empty()) && !std::ranges::equal (expected, actual))
            throw Error (std::string ("Identity mismatch: ") + key);
        constexpr char digits[] = "0123456789ABCDEF";
        std::string hex;
        for (const auto byte : actual)
        {
            if (!hex.empty()) hex += ' ';
            hex += digits[byte >> 4];
            hex += digits[byte & 15];
        }
        result.set (std::string ("identity.") + key, hex);
    };
    const std::size_t makerSize = bytes[5] == 0 ? 3 : 1;
    const auto family = 5 + makerSize;
    field ("deviceId", 2, 1);
    field ("manufacturerId", 5, makerSize);
    field ("familyCode", family, 2);
    field ("modelNumber", family + 2, 2);
    field ("revision", family + 4, body.size() - family - 4);
    return result;
}
}
