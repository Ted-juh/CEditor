#include "Identity.h"
#include "Request.h"
#include <cv/Json.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>

namespace fs = std::filesystem;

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

    size_t files = 0, vectors = 0, identities = 0, requests = 0;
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
            throw std::runtime_error ("missing tests in " + entry.path().string());
        ++files;
        for (const auto& test : tests->asArray())
        {
            ++vectors;
            const auto* kind = test.asObject().find ("kind");
            if (!kind) continue;
            std::string actual;
            if (kind->asString() == "identityRequest")
            {
                actual = hex (identityRequestBytes (profile.asObject()));
                ++identities;
            }
            else if (kind->asString() == "request")
            {
                const auto* requested = test.asObject().find ("request");
                const auto* definitions = profile.asObject().find ("requests");
                const auto* overrides = test.asObject().find ("variables");
                if (!requested || !definitions) throw std::runtime_error ("missing request");
                for (const auto& definition : definitions->asArray())
                {
                    const auto* key = definition.asObject().find ("id");
                    if (!key || *key != *requested) continue;
                    actual = hex (conspire::device::requestBytes (profile.asObject(), definition.asObject(),
                                                                 overrides ? overrides->asObject() : cv::Object{}));
                    break;
                }
                if (actual.empty()) throw std::runtime_error ("unknown request in " + entry.path().string());
                ++requests;
            }
            else continue;
            const auto* expected = test.asObject().find ("expectedHex");
            if (!expected || actual != expected->asString())
                throw std::runtime_error (entry.path().string() + ": request mismatch " + actual);
            std::cout << id->asString() << " " << actual << '\n';
        }
    }
    std::cerr << files << " profiles, " << vectors << " vectors found, " << identities << " identity and " << requests << " template requests checked\n";
    return identities && requests ? 0 : 1;
}
catch (const std::exception& e)
{
    std::cerr << e.what() << '\n';
    return 1;
}
