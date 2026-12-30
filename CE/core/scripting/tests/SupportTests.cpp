// SupportTests — the pieces under the runtime: text helpers, value conversions and the timers.
//
// The conversions are the ones scripts see when a value becomes text or a number on its way to the
// host (log lines, cc values, settings). The expected results were taken from the old runtime's
// value type by a probe program on 2026-12-27, so what is pinned here is what panels already got.
// Where this library differs on purpose, the check says so.

#include "BridgeScriptHost.h"
#include "MidiInDecoder.h"
#include "ScriptColours.h"
#include "TimerManager.h"
#include <cb/Values.h>

#include <cmath>
#include <iostream>
#include <limits>

using namespace conspire::scripting;
namespace txt = conspire::txt;

static int failures = 0;
static int passes = 0;
static void check (bool ok, const std::string& name)
{
    std::cout << (ok ? "  PASS  " : "  FAIL  ") << name << "\n";
    if (ok) ++passes; else ++failures;
}

static void same (const std::string& got, const std::string& expected, const std::string& name)
{
    check (got == expected, name + " (expected [" + expected + "], got [" + got + "])");
}

int main()
{
    std::cout << "Scripting support\n-----------------\n";

    // ---- a number as text ---------------------------------------------------------------------
    same (textOf (cv::Value (5)), "5", "an integer is its digits");
    same (textOf (cv::Value (std::int64_t (5000000000))), "5000000000", "…a large one too");
    same (textOf (cv::Value (64.0)), "64.0", "a whole decimal keeps its .0");
    same (textOf (cv::Value (0.5)), "0.5", "a decimal is its shortest digits");
    same (textOf (cv::Value (1.0 / 3.0)), "0.3333333333333333", "…all of them that read back");
    same (textOf (cv::Value (0.1 + 0.2)), "0.30000000000000004", "…which is what JavaScript prints too");
    same (textOf (cv::Value (1.0e21)), "1.0e21", "1e21 has an exponent");
    same (textOf (cv::Value (1.0e15)), "1.0e15", "…so does 1e15");
    same (textOf (cv::Value (1.0e-7)), "1.0e-7", "…and 1e-7");
    same (textOf (cv::Value (2.5e-5)), "0.000025", "2.5e-5 is written out");
    same (textOf (cv::Value (123456.789)), "123456.789", "a decimal below a million is written out");
    same (textOf (cv::Value (-0.0)), "-0.0", "minus zero keeps its sign");
    same (textOf (cv::Value (-2.0)), "-2.0", "a negative whole decimal");
    same (textOf (cv::Value (true)), "1", "true is 1");
    same (textOf (cv::Value (false)), "0", "false is 0");
    same (textOf (cv::Value()), "", "nothing is empty text");
    same (textOf (cv::Value (cv::Array {})), "[Array]", "a list is [Array]");
    same (txt::of (0.5), "0.5", "txt::of a double is printf %g");
    same (txt::of (1.0 / 3.0), "0.333333", "…six significant digits");
    same (txt::of (123456.789), "123457", "…rounded");
    same (txt::of (1.0e21), "1e+21", "…with C's exponent");
    same (txt::fromDouble (1.0 / 3.0, 2), "0.33", "fromDouble with decimals");
    same (txt::toHexString (255), "ff", "hex is lower case");
    same (txt::toHexString (-1), "ffffffff", "…and a negative is its 32-bit two's complement");

    // ---- text as a number ---------------------------------------------------------------------
    struct Case { const char* text; int asInt; double asDouble; bool asBool; };
    const Case cases[] = {
        { "12", 12, 12.0, true },    { "12.7", 12, 12.7, true }, { " 12", 12, 12.0, true },
        { "abc", 0, 0.0, false },    { "12abc", 12, 12.0, true }, { "-3", -3, -3.0, true },
        { "true", 0, 0.0, true },    { "false", 0, 0.0, false },  { "0", 0, 0.0, false },
        { "", 0, 0.0, false },       { "1e3", 1, 1000.0, true },  { " -1 ", -1, -1.0, true },
        { "0x10", 0, 0.0, false },   { ".5", 0, 0.5, false },     { "2e1", 2, 20.0, true },
        { "yes", 0, 0.0, true },     { "0.0", 0, 0.0, false },    { "00", 0, 0.0, false },
    };
    for (const auto& c : cases)
    {
        const cv::Value v (std::string (c.text));
        const auto name = std::string ("\"") + c.text + "\"";
        check (intOf (v) == c.asInt, name + " as a whole number is " + std::to_string (c.asInt));
        check (std::abs (doubleOf (v) - c.asDouble) < 1e-12, name + " as a number is " + txt::of (c.asDouble));
        check (boolOf (v) == c.asBool, name + " is " + (c.asBool ? "true" : "false"));
    }
    check (intOf (cv::Value (1.0e21)) == std::numeric_limits<int>::min(), "a decimal past an int's range is INT_MIN");
    check (int64Of (cv::Value (1.0e16)) == 10000000000000000LL, "…but fits a 64-bit integer");
    check (intOf (cv::Value (std::int64_t (5000000000))) == 705032704, "a large integer wraps to 32 bits");
    check (boolOf (cv::Value (std::nan (""))), "NaN is true");
    check (! boolOf (cv::Value (-0.0)), "minus zero is false");
    check (boolOf (cv::Value (cv::Array {})), "a list is true, even an empty one");

    // ---- loose equality -------------------------------------------------------------------------
    check (looselyEqual (cv::Value (1), cv::Value (1.0)), "1 equals 1.0");
    check (looselyEqual (cv::Value ("1"), cv::Value (1)), "\"1\" equals 1");
    check (! looselyEqual (cv::Value(), cv::Value (0)), "nothing is not 0");

    // ---- text helpers -------------------------------------------------------------------------
    same (txt::join (txt::tokens ("a, b,,c", ","), "|"), "a| b||c", "tokens keeps the empty piece between two breaks");
    same (txt::trim ("  a b \t"), "a b", "trim");
    same (txt::upToFirstOccurrenceOf ("a.b.c", ".", false, false), "a", "upToFirstOccurrenceOf");
    same (txt::fromLastOccurrenceOf ("a.b.c", ".", false, false), "c", "fromLastOccurrenceOf");
    check (txt::equalsIgnoreCase ("TypeScript", "typescript"), "equalsIgnoreCase");
    check (txt::characterCount ("café") == 4, "characters are counted, not bytes");
    same (txt::paddedLeft ("7", '0', 2), "07", "paddedLeft");

    // ---- JSON -----------------------------------------------------------------------------------
    // The new writer is compact and round-trips doubles exactly; the old one put a space after
    // each comma and colon and wrote 15 decimals. Nothing in a panel reads the spacing back.
    same (toJson (fromJson (R"({"k": 1, "s": "x"})")), R"({"k":1,"s":"x"})", "JSON is written compactly, in key order");
    same (toJson (cv::Value (std::nan (""))), "null", "a NaN is written as null");
    check (fromJson ("not json").isNull(), "text that is not JSON reads as nothing");

    // ---- timers -----------------------------------------------------------------------------------
    {
        TimerManager timers;
        std::uint32_t now = 1000;
        timers.setClock ([&now] { return now; });
        std::vector<std::string> fired;
        timers.setFireCallback ([&fired] (const std::string& id) { fired.push_back (id); });
        std::vector<bool> ticks;
        timers.setTicker ([&ticks] (bool wanted) { ticks.push_back (wanted); });

        timers.start ("a", 100);
        check (timers.isTicking() && ticks.size() == 1 && ticks[0], "a timer asks the host to start ticking");
        timers.pollAt (1050);
        check (fired.empty(), "…and does not fire early");
        timers.pollAt (1100);
        check (fired.size() == 1 && fired[0] == "a", "…fires on time");
        timers.pollAt (1199);
        check (fired.size() == 1, "…at a fixed rate");
        timers.pollAt (1200);
        check (fired.size() == 2, "…every interval");
        timers.pollAt (1650);
        check (fired.size() == 3, "missed fires are coalesced into one");
        timers.pollAt (1700);
        check (fired.size() == 3, "…and the schedule realigns to the late fire");
        timers.pollAt (1750);
        check (fired.size() == 4, "…from where it fired");

        now = 2000;
        timers.start ("once", 10, true);
        timers.pollAt (2010);
        check (fired.back() == "once" && ! timers.isRunning ("once"), "a one-shot fires and is gone");
        timers.start ("tiny", 0);
        timers.pollAt (2004);
        check (fired.back() != "tiny", "an interval under the floor is raised to it");
        timers.pollAt (2005);
        check (fired.back() == "tiny", "…of 5 ms");

        timers.stop ("a");
        timers.stop ("tiny");
        check (! timers.isTicking() && ticks.back() == false, "with no timer left, the host is told to stop ticking");

        // A callback that restarts the timer it was fired by wins over the removal of a one-shot.
        timers.setFireCallback ([&timers, &fired] (const std::string& id)
        {
            fired.push_back (id);
            if (id == "again" && fired.size() < 100) timers.start ("again", 10, true);
        });
        const auto before = fired.size();
        timers.start ("again", 10, true);
        timers.pollAt (2010);
        check (fired.size() == before + 1 && timers.isRunning ("again"), "a one-shot restarted from its own callback keeps running");
        timers.stopAll();
        check (! timers.isTicking(), "stopAll stops the ticking");
    }

    // ---- colours (the editor's rule, models/colourValue.js) -------------------------------------
    {
        namespace col = conspire::scripting::colours;
        check (col::isPanelColour (cv::Value ("FF0000")) && col::isPanelColour (cv::Value ("#80FF0000")),
               "six or eight hex digits are a panel colour, with or without #");
        check (! col::isPanelColour (cv::Value ("red")) && ! col::isPanelColour (cv::Value (16711680)),
               "…a name or a number is not");
        same (col::longForm (cv::Value ("red")), "#FF0000", "a CSS name in the panel's form");
        same (col::longForm (cv::Value ("rgb(0, 128, 255)")), "#0080FF", "rgb() in the panel's form");
        same (col::longForm (cv::Value ("hsl(120, 100%, 25%)")), "#008000", "hsl() in the panel's form");
        same (col::longForm (cv::Value ("#abc")), "#AABBCC", "#RGB written out");
        same (col::longForm (cv::Value ("rgba(255, 0, 0, 0.5)")), "80FF0000", "a translucent colour puts alpha first");
        same (col::hexHint (cv::Value (16711680)), " As text, 16711680 is \"#FF0000\".", "a number's hint");
        same (col::tokenNameOf (cv::Value ("{accent.hot}")), "accent.hot", "a control-set token's name");
    }

    // A list of bytes with nothing at one place, which a Lua list with a hole in it is by the time
    // it gets here ({0xF0, nil, 0x41}) and a JavaScript one with a null: the place is no byte, so
    // sendSysex and sendMidi refuse the list and send none of it.
    {
        check (scriptListByte (cv::Value()) < 0, "nothing in a list of bytes is not a byte");
        check (scriptListByte (cv::Value (0x41)) == 0x41 && scriptListByte (cv::Value ("F7")) == 0xF7,
               "a number and a hex byte in a list of bytes are bytes");
    }

    // …and the whole way, from a Lua script through a runtime to the host: the list with a hole in
    // it sends nothing and says which place is no byte; the list without one is sent.
    {
        StringList said, sent;
        BridgeScriptHost::Callbacks callbacks;
        callbacks.sendSysex = [&] (const cv::Value& bytes)
        {
            std::string hex;
            if (auto* list = arrayOf (bytes)) for (const auto& b : *list) hex += txt::toHexString (intOf (b)) + " ";
            sent.push_back (hex);
        };
        callbacks.log = [&] (const std::string& message, const cv::Value&) { said.push_back (message); };
        BridgeScriptHost host (std::move (callbacks));
        ScriptRuntime runtime (host);
        host.attachRuntime (&runtime);
        runtime.setErrorLogger ([&] (const std::string& line) { said.push_back (line); });
        cv::Object script;
        script.set ("id", "hole");
        script.set ("name", "hole");
        script.set ("language", "lua");
        script.set ("scope", "panel");
        script.set ("event", "onPanelReady");
        script.set ("target", "*");
        script.set ("source", "function onPanelReady(info)\n"
                              "  sendSysex({0xF0, nil, 0x41})\n"
                              "  log(\"went on\")\n"
                              "  sendSysex({0xF0, 0x41, 0xF7})\n"
                              "end\n");
        script.set ("enabled", true);
        cv::Array scripts;
        scripts.push_back (cv::Value (std::move (script)));
        runtime.loadScripts (cv::Value (scripts));
        runtime.onPanelReady (true);
        const auto all = txt::join (said, " | ");
        check (sent.size() == 1 && sent[0] == "f0 41 f7 ", "a Lua list of bytes with a hole in it is not sent, a whole one is (sent "
                                                               + txt::join (sent, "| ") + ")");
        check (txt::contains (all, "sendSysex: nothing at position 1 is not a byte, so nothing was sent") && txt::contains (all, "went on"),
               "…and the script is told which place is no byte, and runs on (got " + all + ")");
    }

    std::cout << "\n" << passes << " passed, " << failures << " failed\n";
    return failures == 0 ? 0 : 1;
}
