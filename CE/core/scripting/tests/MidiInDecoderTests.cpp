// The plug-in's MIDI input decoder against the table both runtimes are held to
// (CE/core/scripting/tests/fixtures/midiInCases.json; the panel view's midiInDecoder.js runs the same table).
// The same test as CE/tests/MidiInDecoderTests.cpp, on cv::Value.
#include "MidiInDecoder.h"

#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
#include <vector>

using namespace conspire::scripting;

namespace
{
/** Two values the same: numbers within a hair (one double each side), objects key by key. */
bool same (const cv::Value& a, const cv::Value& b)
{
    if (a.isObject() || b.isObject())
    {
        auto* x = objectOf (a);
        auto* y = objectOf (b);
        if (x == nullptr || y == nullptr || x->size() != y->size()) return false;
        for (const auto& [name, value] : *x)
            if (! y->contains (name) || ! same (value, prop (y, name))) return false;
        return true;
    }
    if (a.isBool() || b.isBool()) return a.isBool() && b.isBool() && a.asBool() == b.asBool();
    if (isNumber (a) && isNumber (b))
        return std::abs (a.asNumber() - b.asNumber()) <= 1e-12;
    return textOf (a) == textOf (b) && a.isString() == b.isString();
}
}

int main (int argc, char** argv)
{
    if (argc < 2) { std::cerr << "usage: CONspireMidiInDecoderCoreTests <midiInCases.json>\n"; return 2; }
    std::ifstream file (argv[1], std::ios::binary);
    std::stringstream text;
    text << file.rdbuf();
    const auto table = cv::parse (text.str());
    int failures = 0, cases = 0;
    for (const auto& c : table.find ("cases")->asArray())
    {
        ++cases;
        MidiInDecoder d;
        cv::Array events;
        const auto keep = [&events] (const std::vector<MidiInDecoder::Event>& list)
        {
            for (const auto& e : list)
                events.push_back (cv::Object { { "event", e.name }, { "payload", e.payload } });
        };
        for (const auto& step : prop (c, "steps").asArray())
        {
            if (hasProp (step, "listen")) { d.listen (textOf (prop (step, "listen")), prop (step, "opts")); continue; }
            const auto at = doubleOf (propOr (step, "at", 0));
            if (boolOf (propOr (step, "flush", false))) { keep (d.flush (at)); continue; }
            std::vector<int> bytes;
            for (const auto& b : prop (step, "bytes").asArray()) bytes.push_back (intOf (b));
            keep (d.feed (textOf (prop (step, "role")), bytes, at).events);
        }
        const auto& want = prop (c, "events");
        bool ok = sizeOf (want) == static_cast<int> (events.size());
        for (std::size_t i = 0; ok && i < events.size(); ++i) ok = same (events[i], itemOf (want, static_cast<long long> (i)));
        std::cout << (ok ? "[PASS] " : "[FAIL] ") << "MIDI in :: " << textOf (prop (c, "name")) << "\n";
        if (! ok)
        {
            std::cout << "  got  " << toJson (cv::Value (events)) << "\n  want " << toJson (want) << "\n";
            ++failures;
        }
    }
    std::cout << cases - failures << " of " << cases << " cases passed\n";
    return failures == 0 && cases > 0 ? 0 : 1;
}
