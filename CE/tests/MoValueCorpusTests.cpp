// Characterisation only. Never write a corpus file. Inspect the original tokens as
// well as JSON::toString output, since parsing alone can already lose information.
#include "MoCorpusFiles.h"
#include "MoJsonComparison.h"
#include <juce_core/juce_core.h>
#include <algorithm>
#include <bit>
#include <charconv>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace
{
namespace fs = std::filesystem;
using Text = std::string_view;

struct Finding
{
    size_t count = 0;
    std::string example;
};

struct Report
{
    std::map<Text, Finding> rows;
    std::string file;

    Report()
    {
        for (auto name : { "BOM", "BOM removed", "integers beyond 2^53", "integers outside int64",
                           "integer changed", "decimal tokens", "double bits changed", "numeric type changed",
                           "unicode escapes", "escape spelling changed", "non-BMP characters", "string changed",
                           "key order or name changed", "duplicate keys", "empty object", "empty array", "null",
                           "structure changed", "parse rejected", "output rejected", "formatting only" })
            rows.emplace (name, Finding {});
    }

    void note (Text name, size_t offset, Text before = {}, Text after = {})
    {
        auto& row = rows.at (name);
        if (++row.count != 1) return;
        row.example = file + " byte " + std::to_string (offset);
        if (!before.empty()) row.example += " " + std::string (before.substr (0, 72));
        if (!after.empty()) row.example += " -> " + std::string (after.substr (0, 72));
    }
};

// A token cursor for already parsed JSON, not a second document model. It retains
// numeric spellings, duplicate keys and escape sequences absent from a var.
struct Cursor
{
    Text text;
    size_t pos = 0, start = 0;

    char peek()
    {
        pos = text.find_first_not_of (" \r\n\t", pos);
        if (pos == Text::npos) pos = text.size();
        return pos < text.size() ? text[pos] : '\0';
    }

    Text next()
    {
        const char c = peek();
        start = pos;
        if (!c) return {};
        ++pos;
        if (c == '"')
        {
            while (pos < text.size())
            {
                if (text[pos] == '\\') pos += 2;
                else if (text[pos++] == '"') return text.substr (start, pos - start);
            }
            throw std::runtime_error ("unterminated string");
        }
        if (Text ("{}[],:").find (c) == Text::npos)
        {
            pos = text.find_first_of (" \r\n\t,]}", pos);
            if (pos == Text::npos) pos = text.size();
        }
        return text.substr (start, pos - start);
    }
};

// Compare raw UTF-8 and escaped Unicode as code points, including surrogate pairs.
std::u32string decoded (Text token, Report* report, size_t offset)
{
    std::u32string result;
    for (size_t i = 1; i + 1 < token.size();)
    {
        auto at = i;
        char32_t c = static_cast<unsigned char> (token[i++]);
        if (c == '\\')
        {
            const char escape = token.at (i++);
            if (escape == 'u')
            {
                unsigned value = 0;
                if (i + 4 >= token.size()
                    || std::from_chars (token.data() + i, token.data() + i + 4, value, 16).ptr != token.data() + i + 4)
                    throw std::runtime_error ("invalid unicode escape");
                i += 4;
                if (report) report->note ("unicode escapes", offset + at, token.substr (at, 6));
                c = value;
                if (c >= 0xdc00 && c <= 0xdfff && !result.empty()
                    && result.back() >= 0xd800 && result.back() <= 0xdbff)
                {
                    c = 0x10000 + (result.back() - 0xd800) * 1024 + (c - 0xdc00);
                    result.pop_back();
                    at -= 6;
                }
            }
            else
            {
                auto index = Text ("\"\\/bfnrt").find (escape);
                c = Text ("\"\\/\b\f\n\r\t").at (index);
            }
        }
        else if (c >= 0x80)
        {
            const int extra = c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
            c &= (1u << (6 - extra)) - 1;
            for (int n = 0; n < extra; ++n)
                c = (c << 6) | (token.at (i++) & 63);
        }
        if (report && c > 0xffff) report->note ("non-BMP characters", offset + at, token.substr (at, i - at));
        result.push_back (c);
    }
    return result;
}

bool decimal (Text n) { return n.find_first_of (".eE") != Text::npos; }

double number (Text n)
{
    double value = 0;
    const auto end = n.data() + n.size();
    const auto parsed = std::from_chars (n.data(), end, value);
    if (parsed.ec != std::errc {} || parsed.ptr != end) throw std::runtime_error ("invalid double");
    return value;
}

void compareNumber (Text a, Text b, size_t at, Report& report)
{
    if (!decimal (a))
    {
        auto digits = a;
        if (digits.front() == '-') digits.remove_prefix (1);
        const auto exceeds = [digits] (Text limit)
        {
            return digits.size() > limit.size() || (digits.size() == limit.size() && digits > limit);
        };
        if (exceeds ("9007199254740992")) report.note ("integers beyond 2^53", at, a);
        if (exceeds (a.front() == '-' ? "9223372036854775808" : "9223372036854775807"))
            report.note ("integers outside int64", at, a);
        if (!b.empty() && a != b) report.note ("integer changed", at, a, b);
    }
    else
    {
        report.note ("decimal tokens", at, a);
        if (!b.empty() && a != b && std::bit_cast<uint64_t> (number (a)) != std::bit_cast<uint64_t> (number (b)))
            report.note ("double bits changed", at, a, b);
    }
    if (!b.empty() && decimal (a) != decimal (b)) report.note ("numeric type changed", at, a, b);
}

void compare (Text input, Text output, Report& report)
{
    Cursor src { input }, dst { output };
    constexpr Text bom = "\xef\xbb\xbf";
    if (input.starts_with (bom))
    {
        report.note ("BOM", 0);
        if (!output.starts_with (bom)) report.note ("BOM removed", 0);
        src.pos = 3;
    }
    if (output.starts_with (bom)) dst.pos = 3;
    std::vector<std::unordered_set<std::u32string>> keys;
    bool aligned = !output.empty(), exact = aligned;
    const auto numeric = [] (Text t) { return !t.empty() && (t.front() == '-' || (t.front() >= '0' && t.front() <= '9')); };
    while (src.peek())
    {
        const auto a = src.next();
        auto b = aligned ? dst.next() : Text {};
        if (a != b) exact = false;
        if (aligned && a != b && !(numeric (a) && numeric (b)) && !(a.starts_with ('"') && b.starts_with ('"')))
        {
            report.note ("structure changed", src.start, a, b);
            aligned = false; // never compare later values against the wrong position
            b = {};
        }
        if (a == "{")
        {
            keys.emplace_back();
            if (src.peek() == '}') report.note ("empty object", src.start, "{}");
        }
        else if (a == "}")
        {
            if (keys.empty()) throw std::runtime_error ("unmatched object close");
            keys.pop_back();
        }
        else if (a == "[" && src.peek() == ']') report.note ("empty array", src.start, "[]");
        else if (a == "null") report.note ("null", src.start, a);
        else if (numeric (a)) compareNumber (a, b, src.start, report);
        else if (a.starts_with ('"'))
        {
            const bool key = src.peek() == ':';
            auto value = decoded (a, &report, src.start);
            if (aligned && a != b)
            {
                if (value == decoded (b, nullptr, 0)) report.note ("escape spelling changed", src.start, a, b);
                else if (key)
                {
                    report.note ("key order or name changed", src.start, a, b);
                    aligned = false;
                }
                else report.note ("string changed", src.start, a, b);
            }
            if (key && keys.empty()) throw std::runtime_error ("key outside object");
            if (key && !keys.back().insert (std::move (value)).second)
                report.note ("duplicate keys", src.start, a);
        }
    }
    if (aligned && dst.peek()) report.note ("structure changed", src.pos);
    else if (exact && input != output) report.note ("formatting only", 0);
}

struct Migration
{
    Report tokens;
    moCorpus::Comparison original, oldSave, newSave;
};

void measure (const fs::path& file, Report& report, Migration& migration)
{
    const auto name = file.generic_u8string();
    report.file.assign (reinterpret_cast<const char*> (name.data()), name.size());
    const auto input = moCorpus::read (file);
    juce::var root;
    const auto result = juce::JSON::parse (juce::String::fromUTF8 (input.data(), static_cast<int> (input.size())), root);
    if (result.failed())
    {
        // A leading UTF-8 BOM can itself be why parsing failed.
        if (input.starts_with ("\xef\xbb\xbf")) report.note ("BOM", 0);
        report.note ("parse rejected", 0, result.getErrorMessage().toStdString());
        return;
    }
    migration.original.file = migration.oldSave.file = migration.newSave.file = report.file;
    const auto value = cv::parse (input);
    migration.original.compare (root, value, "$");
    const auto saved = juce::JSON::toString (root, true).toStdString();
    compare (input, saved, report);
    {
        const auto again = moCorpus::readOld (saved);
        migration.oldSave.compare (again, cv::parse (saved), "$");
    }

    const auto rewritten = cv::write (value);
    if (cv::parse (rewritten) != value) throw std::runtime_error ("cv round trip changed a value");
    migration.newSave.compare (moCorpus::readOld (rewritten), value, "$");
    // The existing token observer uses from_chars independently of both
    // readers. A reader and writer agreeing on a wrong value must still fail.
    migration.tokens.file = report.file;
    compare (input, rewritten, migration.tokens);
}

// Keep boundary examples separate so a zero in the real corpus stays a zero.
void showBoundaryCases()
{
    std::cout << "Independent probes (excluded from counts), input -> current output\n";
    for (auto sample : { "[9007199254740993]", "[9223372036854775808]", "[-9223372036854775809]",
                         "[0.10000000000000002]", R"(["\u0041","\ud83c\udfb9"])",
                         R"({"b":1,"a":2})", R"({"x":1,"x":2})", "[{},[],null]", "\xef\xbb\xbf[1]" })
    {
        juce::var value;
        auto result = juce::JSON::parse (juce::String::fromUTF8 (sample), value);
        std::cout << (Text (sample).starts_with ("\xef\xbb\xbf") ? "BOM [1]" : sample) << " -> "
                  << (result.failed() ? result.getErrorMessage() : juce::JSON::toString (value, true)).toStdString() << '\n';
    }
}

// Check the observer separately. Never add synthetic findings to corpus counts.
void checkObserver()
{
    Report check;
    compare ("\xef\xbb\xbf" R"([9007199254740992,-9007199254740993,-9223372036854775808,9223372036854775808,0.1,"\ud83c\udfb9",{},[],null,{"x":1,"\u0078":2}])",
             R"([9007199254740992,-9007199254740993,-9223372036854775808,0,0.10000000000000002,")"
             "\xf0\x9f\x8e\xb9" R"(",{},[],null,{"x":1,"x":2}])", check);
    compare (R"({"a":1,"b":2})", R"({"b":2,"a":1})", check);
    for (auto key : { "BOM removed", "integers outside int64", "integer changed", "double bits changed",
                      "non-BMP characters", "empty object", "empty array", "null", "duplicate keys",
                      "key order or name changed" })
        if (check.rows.at (key).count != 1) throw std::runtime_error (key);
    if (check.rows.at ("integers beyond 2^53").count != 3 || check.rows.at ("unicode escapes").count != 3
        || check.rows.at ("string changed").count != 0)
        throw std::runtime_error ("number or escape calibration failed");
}
}

int main()
{
    Report report;
    try
    {
        checkObserver();
        showBoundaryCases();
        Migration migration;
        const auto total = moCorpus::forEachDocument ([&] (const fs::path& file) { measure (file, report, migration); });
        std::cout << "Documents " << total << "\nObservation | count | first example (zero-based offset)\n";
        for (const auto& [name, row] : report.rows)
            std::cout << name << " | " << row.count << " | " << row.example << '\n';
        migration.original.report ("Readers on original");
        migration.oldSave.report ("Readers on JUCE output");
        migration.newSave.report ("Readers on cv output");
        for (auto name : { "integer changed", "double bits changed", "numeric type changed", "structure changed",
                           "string changed", "key order or name changed" })
        {
            const auto& row = migration.tokens.rows.at (name);
            if (row.count) throw std::runtime_error (std::string ("cv ") + name + " " + row.example);
        }
        if (report.rows.at ("parse rejected").count) return 1;
        std::cout << "cv preserved all types, values and order\n";
        return 0;
    }
    catch (const std::exception& e)
    {
        std::cerr << report.file << " " << e.what() << '\n';
        return 1;
    }
}
