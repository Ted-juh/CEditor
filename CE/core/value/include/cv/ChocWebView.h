// cv/ChocWebView.h — the one place a cv::Value crosses into choc's value type and back, for the
// callbacks choc's web view calls (choc::ui::WebView::bind). Nothing else of ours reads or writes
// choc values: each program hands bind() the function webViewCallback makes, and its own code sees
// a cv::Array of arguments and answers a cv::Value.
//
// For a program that already includes choc's web view; this library does not depend on choc. It
// goes when the window and web view are ours (Modus Operandi plan, step 17), and webViewCallback's
// callers then hand their function to that web view as it is.

#pragma once

#include "Value.h"

#include <choc/containers/choc_Value.h>

#include <cstdint>
#include <string>
#include <utility>

namespace cv
{
/** A choc value as ours: void is null, an int32 or int64 a whole number, a float32 or float64 a
    decimal one, a vector or an array a list, an object its members in order. */
inline Value fromChoc (const choc::value::ValueView& v)
{
    if (v.isBool())    return Value (v.getBool());
    if (v.isInt32())   return Value (static_cast<std::int64_t> (v.getInt32()));
    if (v.isInt64())   return Value (static_cast<std::int64_t> (v.getInt64()));
    if (v.isFloat32()) return Value (static_cast<double> (v.getFloat32()));
    if (v.isFloat64()) return Value (v.getFloat64());
    if (v.isString())  return Value (std::string (v.getString()));
    if (v.isArray() || v.isVector())
    {
        Array items;
        items.reserve (v.size());
        for (std::uint32_t i = 0; i < v.size(); ++i)
            items.push_back (fromChoc (v[i]));
        return Value (std::move (items));
    }
    if (v.isObject())
    {
        Object members;
        for (std::uint32_t i = 0; i < v.size(); ++i)
        {
            const auto member = v.getObjectMemberAt (i);
            members.set (member.name, fromChoc (member.value));
        }
        return Value (std::move (members));
    }
    return {};
}

/** Ours as a choc value. Binary data becomes a list of its bytes. */
inline choc::value::Value toChoc (const Value& v)
{
    switch (v.type())
    {
        case Value::Type::null:    return {};
        case Value::Type::boolean: return choc::value::createBool (v.asBool());
        case Value::Type::integer: return choc::value::createInt64 (v.asInt());
        case Value::Type::decimal: return choc::value::createFloat64 (v.asDouble());
        case Value::Type::string:  return choc::value::createString (v.asString());
        case Value::Type::array:
        {
            auto list = choc::value::createEmptyArray();
            for (const auto& item : v.asArray())
                list.addArrayElement (toChoc (item));
            return list;
        }
        case Value::Type::object:
        {
            auto object = choc::value::createObject ({});
            for (const auto& [key, member] : v.asObject())
                object.addMember (key, toChoc (member));
            return object;
        }
        case Value::Type::binary:
        {
            auto list = choc::value::createEmptyArray();
            for (const auto byte : v.asBinary())
                list.addArrayElement (static_cast<std::int32_t> (byte));
            return list;
        }
    }
    return {};
}

/** What choc's WebView::bind wants, from a function of ours: `fn (const cv::Array& args) -> cv::Value`. */
template <typename Function>
auto webViewCallback (Function fn)
{
    return [fn = std::move (fn)] (const choc::value::ValueView& args) -> choc::value::Value
    {
        Array list;
        if (args.isArray() || args.isVector())
            list = std::move (fromChoc (args).asArray());
        return toChoc (fn (static_cast<const Array&> (list)));
    };
}
}
