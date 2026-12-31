// Tests for cv::Value and its JSON (plan step 7.1 and 7.2): what is read writes back the same,
// whole numbers stay exact, and every finite double comes back with the same bits.

#include "cv/Json.h"

#include <bit>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <limits>
#include <random>
#include <string>

namespace
{
int failures = 0;
int checks = 0;

void check (bool ok, const std::string& what)
{
    ++checks;
    if (! ok)
    {
        ++failures;
        std::printf ("FAIL %s\n", what.c_str());
    }
}

bool throwsParse (std::string_view text, const cv::ReadOptions& o = {})
{
    try { cv::parse (text, o); return false; }
    catch (const cv::ParseError&) { return true; }
}

bool throwsWrite (const cv::Value& v, const cv::WriteOptions& o = {})
{
    try { cv::write (v, o); return false; }
    catch (const cv::WriteError&) { return true; }
}

std::uint64_t bitsOf (double d) { return std::bit_cast<std::uint64_t> (d); }

// A double written and read back must have the same bits.
bool roundTrips (double d)
{
    const cv::Value back = cv::parse (cv::write (cv::Value (d)));
    return back.isDouble() && bitsOf (back.asDouble()) == bitsOf (d);
}

void testTypes()
{
    check (cv::parse ("null").isNull(), "null");
    check (cv::parse ("true").asBool() == true, "true");
    check (cv::parse ("false").asBool() == false, "false");
    check (cv::parse ("1").isInt(), "1 is whole");
    check (cv::parse ("1.0").isDouble(), "1.0 is decimal");
    check (cv::parse ("1e0").isDouble(), "1e0 is decimal");
    check (! (cv::Value (1) == cv::Value (1.0)), "1 is not 1.0");
    check (cv::parse ("\"a\"").asString() == "a", "string");
    check (cv::parse ("[]").asArray().empty(), "empty list");
    check (cv::parse ("{}").asObject().empty(), "empty object");

    bool threw = false;
    try { (void) cv::Value (1).asString(); } catch (const cv::TypeError&) { threw = true; }
    check (threw, "asString on a number throws TypeError");

    check (cv::Value (2).asNumber() == 2.0 && cv::Value (2.5).asNumber() == 2.5, "asNumber reads both kinds");
}

void testIntegers()
{
    const auto mx = std::numeric_limits<std::int64_t>::max();
    const auto mn = std::numeric_limits<std::int64_t>::min();
    check (cv::parse ("9223372036854775807").asInt() == mx, "int64 max");
    check (cv::parse ("-9223372036854775808").asInt() == mn, "int64 min");
    check (cv::write (cv::Value (static_cast<long long> (mx))) == "9223372036854775807", "write int64 max");
    check (cv::write (cv::Value (static_cast<long long> (mn))) == "-9223372036854775808", "write int64 min");

    const auto over = cv::parse ("9223372036854775808");
    check (over.isDouble() && over.asDouble() == 9223372036854775808.0, "past int64 becomes decimal");
    const auto under = cv::parse ("-9223372036854775809");
    check (under.isDouble(), "below int64 becomes decimal");

    // 2^53 + 1 has no double; as a whole number it stays exact.
    check (cv::parse ("9007199254740993").asInt() == 9007199254740993LL, "2^53+1 exact");
    check (cv::write (cv::parse ("9007199254740993")) == "9007199254740993", "2^53+1 writes back");

    const auto z = cv::parse ("-0");
    check (z.isDouble() && std::signbit (z.asDouble()), "-0 is the decimal -0.0");
    check (cv::write (z) == "-0.0", "-0.0 writes -0.0");
    check (cv::parse ("0").isInt() && cv::parse ("0").asInt() == 0, "0 is whole");

    bool threw = false;
    try { (void) cv::Value::fromUnsigned (std::uint64_t (1) << 63); } catch (const cv::TypeError&) { threw = true; }
    check (threw, "fromUnsigned past 2^63-1 throws");
}

void testDoubles()
{
    const double specials[] = {
        0.0, -0.0, 0.1, 0.2, 0.3, 1.0, -1.0, 1.5, 3.141592653589793, 2.718281828459045,
        1e-7, 1e21, 1e22, 1e23, 123456789012345680.0, 5e-324, -5e-324,
        2.2250738585072014e-308,                            // smallest normal
        2.2250738585072009e-308,                            // largest subnormal
        1.7976931348623157e308, -1.7976931348623157e308,    // largest
        9007199254740992.0, 9007199254740994.0,
        0.30000000000000004, 1.0000000000000002, 0.9999999999999999,
    };
    for (double d : specials)
        check (roundTrips (d), "round trip " + cv::formatDouble (d));

    // Adjacent doubles must stay apart.
    for (double d : { 1.0, 0.1, 1e300, 1e-300, 5e-324, 123.456 })
    {
        const double up = std::nextafter (d, INFINITY);
        const double down = std::nextafter (d, -INFINITY);
        check (roundTrips (up) && roundTrips (down), "neighbours of " + cv::formatDouble (d));
        check (cv::formatDouble (up) != cv::formatDouble (d), "neighbour writes differently: " + cv::formatDouble (d));
    }

    check (cv::formatDouble (1.0) == "1.0", "1.0 keeps its point");
    check (cv::formatDouble (100.0) == "100.0", "100.0 keeps its point");
    check (cv::formatDouble (0.1) == "0.1", "0.1 is shortest");
    check (cv::formatDouble (1e21).find ('e') != std::string::npos, "1e21 uses an exponent");
    check (cv::parse ("1E+2").asDouble() == 100.0 && cv::parse ("1e-2").asDouble() == 0.01, "exponent forms");

    // Long input: the nearest double, as from_chars reads it.
    const char* longs[] = { "0.1000000000000000055511151231257827021181583404541015625",
                            "2.4703282292062327208828439643411068618252990130716238221279284125033775364e-324",
                            "1.00000000000000011102230246251565404236316680908203125",
                            "179769313486231580793728971405301e276" };
    for (const char* s : longs)
    {
        double expected = 0;
        std::from_chars (s, s + std::strlen (s), expected);
        const auto v = cv::parse (s);
        check (v.isDouble() && bitsOf (v.asDouble()) == bitsOf (expected), std::string ("nearest double for ") + s);
    }

    // Underflow reads as zero with its sign; overflow is refused.
    check (cv::parse ("1e-400").asDouble() == 0.0 && ! std::signbit (cv::parse ("1e-400").asDouble()), "1e-400 is 0");
    check (std::signbit (cv::parse ("-1e-400").asDouble()), "-1e-400 is -0");
    check (throwsParse ("1e400"), "1e400 is refused");
    check (throwsParse ("-1e400") && throwsParse ("1000e306") && throwsParse ("0.001e312"), "other overflows refused");
    check (cv::parse ("0.0001e-320").asDouble() == 0.0 && cv::parse ("1e-324").asDouble() == 0.0, "other underflows are 0");
    check (cv::parse ("0e999").asDouble() == 0.0, "zero with a big exponent is 0");

    // Many random bit patterns: every finite one round-trips.
    std::mt19937_64 rng (20261227);
    int tested = 0, bad = 0;
    for (int i = 0; i < 200000; ++i)
    {
        const double d = std::bit_cast<double> (rng());
        if (! std::isfinite (d)) continue;
        ++tested;
        if (! roundTrips (d)) ++bad;
    }
    check (bad == 0, "random doubles round-trip (" + std::to_string (bad) + " of " + std::to_string (tested) + " failed)");

    check (throwsWrite (cv::Value (INFINITY)), "infinity is refused");
    check (throwsWrite (cv::Value (std::nan (""))), "NaN is refused");
    cv::WriteOptions toNull;
    toNull.nonFinite = cv::WriteOptions::NonFinite::null;
    check (cv::write (cv::Value (INFINITY), toNull) == "null", "infinity as null when asked");
}

void testStrings()
{
    check (cv::parse (R"("\"\\\/\b\f\n\r\t")").asString() == "\"\\/\b\f\n\r\t", "escapes");
    check (cv::parse (R"("\u00e9")").asString() == "\xC3\xA9", "\\u00e9");
    check (cv::parse (R"("\u20AC")").asString() == "\xE2\x82\xAC", "\\u20AC");
    check (cv::parse (R"("\uD83C\uDFB9")").asString() == "\xF0\x9F\x8E\xB9", "surrogate pair");
    check (cv::parse ("\"\xF0\x9F\x8E\xB9 \xE2\x99\xAF\"").asString() == "\xF0\x9F\x8E\xB9 \xE2\x99\xAF", "raw UTF-8");
    check (throwsParse (R"("\uD83C")"), "lone high surrogate refused");
    check (throwsParse (R"("\uDFB9")"), "lone low surrogate refused");
    check (throwsParse ("\"\xC3\""), "cut UTF-8 refused");
    check (throwsParse ("\"\xC0\xAF\""), "overlong UTF-8 refused");
    check (throwsParse ("\"\xED\xA0\x80\""), "UTF-8 surrogate refused");
    check (throwsParse ("\"a\nb\""), "raw newline refused");
    check (throwsParse (R"("\x")"), "unknown escape refused");

    const std::string tricky = std::string ("a\x01" "b\"c\\d\n\xE2\x82\xAC", 11);
    check (cv::parse (cv::write (cv::Value (tricky))).asString() == tricky, "string round trip");
    check (cv::write (cv::Value (std::string ("\x1f", 1))) == "\"\\u001f\"", "control escaped");
    check (cv::write (cv::Value ("\xE2\x82\xAC")) == "\"\xE2\x82\xAC\"", "UTF-8 written as is");
    check (cv::write (cv::Value ("caf\xE9 \xE2\x82")) == "\"caf\xEF\xBF\xBD \xEF\xBF\xBD\xEF\xBF\xBD\"", "bytes that are not UTF-8 are written as U+FFFD");
    check (cv::parse (cv::write (cv::Value ("\xC0\xAF\xED\xA0\x80\xFF"))).isString(), "  and what was written reads back");
    cv::Value deep (1);
    for (int i = 0; i < 600; ++i) deep = cv::Value (cv::Array { std::move (deep) });
    check (throwsWrite (deep), "a value nested too deeply is refused, not written");
    cv::WriteOptions binaryAsNull;
    binaryAsNull.binary = cv::WriteOptions::Binary::null;
    check (cv::write (cv::Value (cv::Array { cv::Value (1), cv::Value (cv::Binary { 1, 2 }) }), binaryAsNull) == "[1,null]", "binary data can be written as null");
}

void testStructure()
{
    const auto v = cv::parse (R"({"z":1,"a":[1,2.5,"x",null,true],"m":{"k":{}}})");
    std::string order;
    for (const auto& [k, _] : v.asObject()) order += k;
    check (order == "zam", "keys keep their order");
    check (cv::write (v) == R"({"z":1,"a":[1,2.5,"x",null,true],"m":{"k":{}}})", "compact writes back exactly");
    check (cv::parse (cv::write (v)) == v, "object round trip");
    check (v.find ("a")->asArray().size() == 5, "find");
    check (v.find ("missing") == nullptr && cv::Value (1).find ("a") == nullptr, "find missing");

    const auto dup = cv::parse (R"({"a":1,"b":2,"a":3})");
    std::string dupOrder;
    for (const auto& [k, _] : dup.asObject()) dupOrder += k;
    check (dupOrder == "ab" && dup.find ("a")->asInt() == 3, "duplicate key: first place, last value");
    cv::ReadOptions strict;
    strict.duplicateKeys = cv::ReadOptions::DuplicateKeys::reject;
    check (throwsParse (R"({"a":1,"a":3})", strict), "duplicate key refused when asked");

    cv::Object o { { "b", 1 }, { "a", 2 } };
    o.set ("b", 3);
    o.set ("c", 4);
    check (cv::write (cv::Value (o)) == R"({"b":3,"a":2,"c":4})", "set replaces in place, adds at end");
    check (o.remove ("a") && ! o.remove ("a") && o.size() == 2, "remove");
    check (! (cv::Value (cv::Object { { "a", 1 }, { "b", 2 } }) == cv::Value (cv::Object { { "b", 2 }, { "a", 1 } })),
           "order is part of equality");

    cv::WriteOptions pretty;
    pretty.pretty = true;
    check (cv::write (cv::parse (R"({"a":[1,{}],"b":{}})"), pretty) == "{\n  \"a\": [\n    1,\n    {}\n  ],\n  \"b\": {}\n}",
           "pretty layout");
    check (cv::parse (cv::write (v, pretty)) == v, "pretty round trip");

    check (throwsWrite (cv::Value (cv::Binary { 1, 2, 3 })), "binary refused by the writer");
    check (cv::Value (cv::Binary { 1, 2 }) == cv::Value (cv::Binary { 1, 2 }), "binary equality");
}

void testErrors()
{
    for (const char* bad : { "", " ", "nul", "tru", "01", "+1", "1.", ".5", "-", "1e", "1e+", "0x10",
                             "[1,]", "[1 2]", "{\"a\"}", "{\"a\":1,}", "{a:1}", "\"abc", "[", "{",
                             "1 2", "NaN", "Infinity", "'a'" })
        check (throwsParse (bad), std::string ("refused: ") + bad);

    try { cv::parse ("[1, 2, x]"); check (false, "offset error thrown"); }
    catch (const cv::ParseError& e) { check (e.offset == 7, "error offset " + std::to_string (e.offset)); }

    check (cv::parse (" \t\r\n[ 1 , 2 ] \n").asArray().size() == 2, "whitespace allowed");

    std::string deep (600, '[');
    deep += std::string (600, ']');
    check (throwsParse (deep), "600 levels refused");
    std::string ok (500, '[');
    ok += std::string (500, ']');
    check (! throwsParse (ok), "500 levels read");
}
} // namespace

int main()
{
    testTypes();
    testIntegers();
    testDoubles();
    testStrings();
    testStructure();
    testErrors();
    std::printf ("%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
