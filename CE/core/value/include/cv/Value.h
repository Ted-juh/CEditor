// cv/Value.h — the value type of the Modus Operandi plan, step 7: one type for every value our code
// reads, writes and hands to scripts, with no framework under it.
//
// What it holds: null, true and false, whole numbers (64-bit), decimal numbers (double), text
// (UTF-8), lists, objects (keys kept in the order they were added) and binary data.
//
// Whole and decimal numbers are kept apart on purpose. 1 and 1.0 are different values here
// (operator== says so), a whole number never passes through a double, and a decimal number is
// written back so that it reads back as a decimal number with the same bits (cv/Json.h).

#pragma once

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace cv
{

class Value;

using Array = std::vector<Value>;
using Binary = std::vector<std::uint8_t>;

// An object keeps its keys in the order they were first added, as a JavaScript object does
// with keys that are not array indices, and as our saved files are written. Looking a key up
// walks the list: objects in panels and profiles hold tens of keys, not thousands.
class Object
{
public:
    using Member = std::pair<std::string, Value>;

    Object() = default;
    Object (std::initializer_list<Member> members);

    // Adds the key at the end, or replaces its value where it already is.
    void set (std::string key, Value value);

    // Returns nullptr when the key is absent.
    const Value* find (std::string_view key) const;
    Value* find (std::string_view key);

    bool contains (std::string_view key) const { return find (key) != nullptr; }
    bool remove (std::string_view key);

    // Defined after Value, below: Clang with libstdc++ instantiates the vector's members here,
    // where Value is still incomplete, and refuses (GCC and MSVC wait).
    std::size_t size() const;
    bool empty() const;

    std::vector<Member>::const_iterator begin() const;
    std::vector<Member>::const_iterator end() const;
    std::vector<Member>::iterator begin();
    std::vector<Member>::iterator end();

    // Order matters: two objects with the same members in another order are not equal, because
    // they are not written the same.
    bool operator== (const Object& other) const;

private:
    std::vector<Member> members;
};

class TypeError : public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

class Value
{
public:
    enum class Type { null, boolean, integer, decimal, string, array, object, binary };

    Value() = default;
    Value (std::nullptr_t) {}
    Value (bool b) : data (b) {}
    Value (int i) : data (static_cast<std::int64_t> (i)) {}
    Value (long i) : data (static_cast<std::int64_t> (i)) {}
    Value (long long i) : data (static_cast<std::int64_t> (i)) {}
    Value (unsigned int i) : data (static_cast<std::int64_t> (i)) {}
    Value (double d) : data (d) {}
    Value (const char* s) : data (std::string (s)) {}
    Value (std::string s) : data (std::move (s)) {}
    Value (std::string_view s) : data (std::string (s)) {}
    Value (Array a) : data (std::move (a)) {}
    Value (Object o) : data (std::move (o)) {}
    Value (Binary b) : data (std::move (b)) {}

    // An unsigned 64-bit number past the signed range has no exact home here; say so rather
    // than wrap it.
    static Value fromUnsigned (std::uint64_t u);

    Type type() const { return static_cast<Type> (data.index()); }

    bool isNull() const    { return type() == Type::null; }
    bool isBool() const    { return type() == Type::boolean; }
    bool isInt() const     { return type() == Type::integer; }
    bool isDouble() const  { return type() == Type::decimal; }
    bool isNumber() const  { return isInt() || isDouble(); }
    bool isString() const  { return type() == Type::string; }
    bool isArray() const   { return type() == Type::array; }
    bool isObject() const  { return type() == Type::object; }
    bool isBinary() const  { return type() == Type::binary; }

    // Each throws TypeError when the value is of another type. asNumber() reads either kind of
    // number as a double, which is exact for whole numbers up to 2^53 only.
    bool asBool() const;
    std::int64_t asInt() const;
    double asDouble() const;
    double asNumber() const;
    const std::string& asString() const;
    const Array& asArray() const;
    Array& asArray();
    const Object& asObject() const;
    Object& asObject();
    const Binary& asBinary() const;

    // A missing key, or a value that is not an object, gives nullptr.
    const Value* find (std::string_view key) const;

    // Exact: types must match (1 is not 1.0), doubles compare by value except that NaN equals
    // NaN with the same bits and 0.0 does not equal -0.0, so that equal values write the same.
    bool operator== (const Value& other) const;

private:
    std::variant<std::monostate, bool, std::int64_t, double, std::string, Array, Object, Binary> data;
};

inline std::size_t Object::size() const { return members.size(); }
inline bool Object::empty() const { return members.empty(); }
inline std::vector<Object::Member>::const_iterator Object::begin() const { return members.begin(); }
inline std::vector<Object::Member>::const_iterator Object::end() const { return members.end(); }
inline std::vector<Object::Member>::iterator Object::begin() { return members.begin(); }
inline std::vector<Object::Member>::iterator Object::end() { return members.end(); }

const char* typeName (Value::Type type);

} // namespace cv
