#pragma once

// Test-only comparison. Neither implementation has to depend on the other.
#include <cv/Json.h>
#include <juce_core/juce_core.h>
#include <bit>
#include <iostream>
#include <sstream>
#include <iomanip>
#include <cstdint>
#include <stdexcept>
#include <string>

namespace moCorpus
{
struct Comparison
{
    size_t decimalDifferences = 0;
    std::string first;
    std::string file;

    // Compare by position, including object members. A lookup by key would
    // overlook reordering. JUCE's two integer widths map to one signed int64.
    void compare (const juce::var& old, const cv::Value& value, const std::string& path)
    {
        if (old.isVoid() && value.isNull()) return;
        if (old.isBool() && value.isBool() && bool (old) == value.asBool()) return;
        if ((old.isInt() || old.isInt64()) && value.isInt() && static_cast<juce::int64> (old) == value.asInt()) return;
        if (old.isString() && value.isString() && old.toString().toStdString() == value.asString()) return;
        if (old.isDouble() && value.isDouble())
        {
            if (std::bit_cast<std::uint64_t> (double (old)) != std::bit_cast<std::uint64_t> (value.asDouble()))
            {
                if (++decimalDifferences == 1)
                {
                    std::ostringstream out;
                    out << file << " " << path << std::setprecision (17)
                        << " JUCE " << double (old) << ", cv " << value.asDouble();
                    first = out.str();
                }
            }
            return;
        }
        if (auto* list = old.getArray(); list && value.isArray() && size_t (list->size()) == value.asArray().size())
        {
            for (int i = 0; i < list->size(); ++i)
                compare (list->getReference (i), value.asArray()[size_t (i)], path + "/" + std::to_string (i));
            return;
        }
        if (auto* object = old.getDynamicObject(); object && value.isObject())
        {
            const auto& properties = object->getProperties();
            int i = 0;
            for (const auto& [key, child] : value.asObject())
            {
                if (i >= properties.size() || properties.getName (i).toString().toStdString() != key)
                    throw std::runtime_error (path + ": key or order differs at " + key);
                compare (properties.getValueAt (i++), child, path + "/" + key);
            }
            if (i == properties.size()) return;
        }
        throw std::runtime_error (path + ": type, size or value differs");
    }

    void report (const char* label) const
    {
        std::cout << label << " double bit differences: " << decimalDifferences;
        if (! first.empty()) std::cout << " (first " << first << ")";
        std::cout << '\n';
    }
};

inline juce::var readOld (const std::string& json)
{
    juce::var result;
    auto status = juce::JSON::parse (juce::String::fromUTF8 (json.data(), static_cast<int> (json.size())), result);
    if (status.failed()) throw std::runtime_error (status.getErrorMessage().toStdString());
    return result;
}
}
