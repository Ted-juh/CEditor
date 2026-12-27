#include "cv/Value.h"

#include <cstring>
#include <limits>

namespace cv
{

// ---------------------------------------------------------------------------------------------
// Object

Object::Object (std::initializer_list<Member> list)
{
    for (const auto& m : list)
        set (m.first, m.second);
}

void Object::set (std::string key, Value value)
{
    if (auto* existing = find (key))
        *existing = std::move (value);
    else
        members.emplace_back (std::move (key), std::move (value));
}

const Value* Object::find (std::string_view key) const
{
    for (const auto& m : members)
        if (m.first == key)
            return &m.second;
    return nullptr;
}

Value* Object::find (std::string_view key)
{
    for (auto& m : members)
        if (m.first == key)
            return &m.second;
    return nullptr;
}

bool Object::remove (std::string_view key)
{
    for (auto it = members.begin(); it != members.end(); ++it)
    {
        if (it->first == key)
        {
            members.erase (it);
            return true;
        }
    }
    return false;
}

bool Object::operator== (const Object& other) const
{
    return members == other.members;
}

// ---------------------------------------------------------------------------------------------
// Value

const char* typeName (Value::Type type)
{
    switch (type)
    {
        case Value::Type::null:    return "null";
        case Value::Type::boolean: return "boolean";
        case Value::Type::integer: return "whole number";
        case Value::Type::decimal: return "decimal number";
        case Value::Type::string:  return "text";
        case Value::Type::array:   return "list";
        case Value::Type::object:  return "object";
        case Value::Type::binary:  return "binary data";
    }
    return "unknown";
}

namespace
{
    [[noreturn]] void wrongType (Value::Type wanted, Value::Type actual)
    {
        throw TypeError (std::string ("expected ") + typeName (wanted) + ", found " + typeName (actual));
    }
}

Value Value::fromUnsigned (std::uint64_t u)
{
    if (u > static_cast<std::uint64_t> (std::numeric_limits<std::int64_t>::max()))
        throw TypeError ("an unsigned number past 2^63 - 1 has no exact whole-number value");
    return Value (static_cast<long long> (u));
}

bool Value::asBool() const
{
    if (auto* p = std::get_if<bool> (&data)) return *p;
    wrongType (Type::boolean, type());
}

std::int64_t Value::asInt() const
{
    if (auto* p = std::get_if<std::int64_t> (&data)) return *p;
    wrongType (Type::integer, type());
}

double Value::asDouble() const
{
    if (auto* p = std::get_if<double> (&data)) return *p;
    wrongType (Type::decimal, type());
}

double Value::asNumber() const
{
    if (auto* p = std::get_if<double> (&data)) return *p;
    if (auto* p = std::get_if<std::int64_t> (&data)) return static_cast<double> (*p);
    wrongType (Type::decimal, type());
}

const std::string& Value::asString() const
{
    if (auto* p = std::get_if<std::string> (&data)) return *p;
    wrongType (Type::string, type());
}

const Array& Value::asArray() const
{
    if (auto* p = std::get_if<Array> (&data)) return *p;
    wrongType (Type::array, type());
}

Array& Value::asArray()
{
    if (auto* p = std::get_if<Array> (&data)) return *p;
    wrongType (Type::array, type());
}

const Object& Value::asObject() const
{
    if (auto* p = std::get_if<Object> (&data)) return *p;
    wrongType (Type::object, type());
}

Object& Value::asObject()
{
    if (auto* p = std::get_if<Object> (&data)) return *p;
    wrongType (Type::object, type());
}

const Binary& Value::asBinary() const
{
    if (auto* p = std::get_if<Binary> (&data)) return *p;
    wrongType (Type::binary, type());
}

const Value* Value::find (std::string_view key) const
{
    if (auto* p = std::get_if<Object> (&data))
        return p->find (key);
    return nullptr;
}

bool Value::operator== (const Value& other) const
{
    if (data.index() != other.data.index())
        return false;

    // Doubles by their bits: equal values must write the same, so -0.0 is not 0.0, and a NaN
    // equals itself.
    if (auto* a = std::get_if<double> (&data))
    {
        const double b = std::get<double> (other.data);
        std::uint64_t x, y;
        std::memcpy (&x, a, sizeof x);
        std::memcpy (&y, &b, sizeof y);
        return x == y;
    }

    return data == other.data;
}

} // namespace cv
