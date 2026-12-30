#include "Decode.h"
#include "Dump.h"
#include "Identity.h"
#include <cv/Json.h>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace
{
using namespace conspire::device;
using Bytes = std::vector<std::uint8_t>;

void rejects (auto call)
{
    try { call(); }
    catch (const std::invalid_argument&) { return; }
    throw std::runtime_error ("Unexpectedly accepted malformed input");
}

void checkDump()
{
    const auto profile = cv::parse (R"({
        "parameters":[{"id":"level","type":"integer"}],
        "dumpDefinitions":[{
            "matcher":{"prefix":["F0","7D"],"suffix":["F7"]},
            "checksum":{"type":"sum-7bit","fromOffset":2,"toOffset":3,"byteOffset":4},
            "payload":{"offset":2,"size":1,"pack":{"type":"packed8to7","groupSize":7,"packOrder":"msb-low-first"}},
            "mappings":[{"parameter":"level","offset":0,"codec":{"type":"u8"}}]
        }]
    })");
    const auto read = [&] (const Bytes& bytes) { return dumpValues (profile.asObject(), bytes); };
    const auto result = read ({ 0xf0, 0x7d, 1, 42, 43, 0xf7 });
    const auto* level = result.find ("level");
    if (!level || level->asInt() != 170) throw std::runtime_error ("Last partial packed group");
    rejects ([&] { read ({ 0xf0, 0x7d, 1, 42, 42, 0xf7 }); });
    rejects ([&] { read ({ 0xf0, 0x7d, 1, 0xf7 }); });
    rejects ([&] { read ({ 0xf0, 0x7c, 1, 42, 43, 0xf7 }); });
    rejects ([&] { read ({ 0xf0, 0x7d, 1, 42, 43 }); });
}

// What encode writes under the codec "14bit" (two bytes, the high seven bits first), decode reads back.
void checkWideCodec()
{
    const auto parameter = cv::parse (R"({"id":"wide","type":"integer","encoding":{"type":"14bit"}})");
    const Bytes field { 0x02, 0x05 };
    if (wire::decode (parameter.asObject(), nullptr, field).asInt() != 261) throw std::runtime_error ("14bit codec read back");
}

void checkIdentity()
{
    const auto profile = cv::parse (R"({"identity":{"manufacturerId":["00","21","12"],"familyCode":["01","02"]}})");
    const Bytes good { 0xf0, 0x7e, 0x10, 6, 2, 0, 0x21, 0x12, 1, 2, 3, 4, 5, 6, 7, 8, 0xf7 };
    const auto fields = identityReply (profile.asObject(), good);
    const auto* revision = fields.find ("identity.revision");
    if (!revision || revision->asString() != "05 06 07 08") throw std::runtime_error ("Extended manufacturer ID");
    for (auto index : { 0, 1, 3, 4, 6, 8, 16 })
    {
        auto wrong = good;
        wrong[index] ^= 1;
        rejects ([&] { identityReply (profile.asObject(), wrong); });
    }
    auto wrong = good;
    wrong[2] = 0x80;
    rejects ([&] { identityReply (profile.asObject(), wrong); });
    rejects ([&] { identityReply (profile.asObject(), Bytes { 0xf0, 0x7e, 1, 6, 2, 0, 0, 1, 2, 3, 0xf7 }); });
}
}

int main()
try
{
    checkDump();
    checkWideCodec();
    checkIdentity();
}
catch (const std::exception& e)
{
    std::cerr << e.what() << '\n';
    return 1;
}
