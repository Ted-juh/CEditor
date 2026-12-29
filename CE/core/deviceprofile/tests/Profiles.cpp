#include "Identity.h"
#include "Dump.h"
#include "Wire.h"
#include "ControlChange.h"
#include "Request.h"
#include <cv/Json.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>

namespace fs = std::filesystem;

// A path as UTF-8. path.string() converts through the Windows code page, and throws for a
// character it has no byte for ("♯" in a folder name, say); u8string() never does.
static std::string utf8Path (const fs::path& p)
{
    const auto u = p.u8string();
    return std::string (u.begin(), u.end());
}

std::string hex (const auto& bytes)
{
    constexpr char digits[] = "0123456789ABCDEF";
    std::string out;
    for (auto byte : bytes)
    {
        if (!out.empty()) out += ' ';
        out += digits[byte >> 4];
        out += digits[byte & 15];
    }
    return out;
}

const cv::Object& byId (const cv::Object& profile, std::string_view list, const cv::Value* id)
{
    const auto* entries = profile.find (list);
    if (entries && id)
        for (const auto& item : entries->asArray())
            if (auto* key = item.asObject().find ("id"); key && *key == *id) return item.asObject();
    throw std::runtime_error ("Unknown id in " + std::string (list));
}

int main (int argc, char** argv)
try
{
    using conspire::device::identityRequestBytes;
    if (argc != 2) throw std::runtime_error ("expected profile directory");
    for (const auto* bad : { "{}", R"({"identity":{"requestDeviceId":128}})",
                             R"({"identity":{"requestDeviceId":-1}})" })
    {
        try { (void) identityRequestBytes (cv::parse (bad).asObject()); }
        catch (const std::invalid_argument&) { continue; }
        throw std::runtime_error ("invalid identity accepted");
    }
    using conspire::device::requestBytes;
    using conspire::device::sysexBytes;
    const auto defaults = cv::parse (R"({"variables":{"id":3}})");
    const auto request = cv::parse (R"({"template":["F0","$id","F7"]})");
    const auto overrides = cv::parse (R"({"id":9})");
    if (hex (requestBytes (defaults.asObject(), request.asObject())) != "F0 03 F7"
        || hex (requestBytes (defaults.asObject(), request.asObject(), overrides.asObject())) != "F0 09 F7")
        throw std::runtime_error ("request variable precedence");
    for (const auto* bad : { R"({"template":[]})", R"({"template":["F0","80","F7"]})",
                             R"({"template":["F0","$missing","F7"]})", R"({"template":["F0","21"]})",
                             R"({"template":["1Z"]})", R"({"template":["100"]})" })
    {
        try { (void) requestBytes (defaults.asObject(), cv::parse (bad).asObject()); }
        catch (const std::invalid_argument&) { continue; }
        throw std::runtime_error ("invalid request accepted");
    }

    const auto parameter = cv::parse (R"({"type":"integer","encoding":{"type":"u7"}})");
    const auto rpn = cv::parse (R"({"kind":"rpn","channel":16,"parameterMsb":0,"parameterLsb":1,"nullAfterSend":true})");
    using conspire::device::ControlChange;
    const std::vector<ControlChange> expectedRpn { {191,101,0}, {191,100,1}, {191,6,64}, {191,101,127}, {191,100,127} };
    if (conspire::device::controlChanges ({}, parameter.asObject(), rpn.asObject(), 64) != expectedRpn)
        throw std::runtime_error ("RPN selection or close");
    for (const auto* bad : { R"({"kind":"cc","controller":128})", R"({"kind":"cc","channel":0,"controller":0})",
                             R"({"kind":"ccSequence","messages":[{"controller":6,"value":"$byte1"}]})" })
    {
        try { (void) conspire::device::controlChanges ({}, parameter.asObject(), cv::parse (bad).asObject(), 1); }
        catch (const std::invalid_argument&) { continue; }
        throw std::runtime_error ("invalid controller or byte reference accepted");
    }

    // Only expanded fields count towards the checksum, not the header or device id.
    const auto addressed = cv::parse (R"({"type":"integer","encoding":{"type":"nibbled","nibbles":2},"address":"01 02"})");
    const auto write = cv::parse (R"({"template":["F0","41","$id","$address","$encodedValue","$checksum","F7"],
                                      "checksum":{"type":"roland-7bit"}})");
    if (hex (sysexBytes (defaults.asObject(), addressed.asObject(), write.asObject(), 42)) != "F0 41 03 01 02 02 0A 71 F7")
        throw std::runtime_error ("SysEx checksum coverage");
    for (const auto* bad : { R"({"template":["F0","$encodedValue"]})",
                             R"({"template":["F0","80","$encodedValue","F7"]})",
                             R"({"template":["F0","$checksum","F7"],"checksum":{"type":"unknown"}})" })
    {
        try { (void) sysexBytes (defaults.asObject(), addressed.asObject(), cv::parse (bad).asObject(), 1); }
        catch (const std::invalid_argument&) { continue; }
        throw std::runtime_error ("invalid SysEx accepted");
    }

    size_t files = 0, vectors = 0, identities = 0, requests = 0, controls = 0, writes = 0, dumps = 0, replies = 0;
    for (const auto& entry : fs::recursive_directory_iterator (argv[1]))
    {
        if (!entry.is_regular_file() || !entry.path().filename().u8string().ends_with (u8".mo-device.json")) continue;
        std::ifstream input (entry.path(), std::ios::binary);
        if (!input) throw std::runtime_error ("cannot read profile");
        const std::string text { std::istreambuf_iterator<char> (input), {} };
        const auto profile = cv::parse (text);
        const auto* id = profile.asObject().find ("id");
        if (!id || !id->isString()) throw std::runtime_error ("missing profile id");
        const auto* tests = profile.asObject().find ("tests");
        if (!tests || !tests->isArray() || tests->asArray().empty())
            throw std::runtime_error ("missing tests in " + utf8Path (entry.path()));
        ++files;
        for (const auto& test : tests->asArray())
        {
            ++vectors;
            const auto* kind = test.asObject().find ("kind");
            std::string actual;
            if (!kind || kind->asString() == "parameter")
            {
                const auto& parameter = byId (profile.asObject(), "parameters", test.asObject().find ("parameter"));
                const auto& recipe = byId (profile.asObject(), "messageRecipes", parameter.find ("messageRecipe"));
                const auto* protocol = recipe.find ("kind");
                if (!protocol) throw std::runtime_error ("recipe without kind");
                const auto& name = protocol->asString();
                const auto* value = test.asObject().find ("value");
                if (!value) throw std::runtime_error ("missing parameter value");
                if (name == "sysex")
                {
                    actual = hex (conspire::device::sysexBytes (profile.asObject(), parameter, recipe, *value));
                    ++writes;
                }
                else
                {
                    for (const auto& cc : conspire::device::controlChanges (profile.asObject(), parameter, recipe, *value))
                    {
                        if (!actual.empty()) actual += '\n';
                        actual += hex (cc);
                    }
                    ++controls;
                }
            }
            else if (kind->asString() == "identityRequest")
            {
                actual = hex (identityRequestBytes (profile.asObject()));
                ++identities;
            }
            else if (kind->asString() == "request")
            {
                const auto& request = byId (profile.asObject(), "requests", test.asObject().find ("request"));
                const auto* vars = test.asObject().find ("variables");
                actual = hex (requestBytes (profile.asObject(), request, vars ? vars->asObject() : cv::Object{}));
                ++requests;
            }
            else if (kind->asString() == "dumpParse" || kind->asString() == "identityReply")
            {
                const auto bytes = conspire::device::wire::parseHex (conspire::device::wire::required (test.asObject(), "inputHex").asString());
                const bool reply = kind->asString() == "identityReply";
                const auto values = reply ? conspire::device::identityReply (profile.asObject(), bytes)
                                          : conspire::device::dumpValues (profile.asObject(), bytes);
                for (const auto& [key, expected] : conspire::device::wire::required (test.asObject(), "expectedValues").asObject())
                {
                    const auto* received = values.find (key);
                    if (!received || *received != expected)
                        throw std::runtime_error (utf8Path (entry.path()) + ": wrong decoded field " + key);
                }
                std::cout << cv::write (cv::Array { *id, values }) << '\n';
                if (reply) ++replies; else ++dumps;
                continue;
            }
            else throw std::runtime_error ("Unhandled test kind " + kind->asString());
            const auto* expected = test.asObject().find ("expectedHex");
            if (!expected || actual != expected->asString())
                throw std::runtime_error (utf8Path (entry.path()) + ": message mismatch " + actual);
            std::cout << cv::write (cv::Array { *id, actual }) << '\n';
        }
    }
    std::cerr << files << " profiles, " << vectors << " vectors found, " << identities << " identity and " << requests << " template requests, " << controls << " CCs, " << writes << " writes, " << dumps << " dumps, " << replies << " replies checked\n";
    return identities && requests && controls && writes && dumps && replies &&
           identities + requests + controls + writes + dumps + replies == vectors ? 0 : 1;
}
catch (const std::exception& e)
{
    std::cerr << e.what() << '\n';
    return 1;
}
