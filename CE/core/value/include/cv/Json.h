// cv/Json.h — reading and writing cv::Value as JSON (RFC 8259), so that what is read writes back
// the same.
//
// Numbers. A number with no fraction and no exponent that fits in 64 bits is read as a whole
// number; any other number is read as a decimal number, by std::from_chars, so it gets the
// nearest double. A whole number too big for 64 bits becomes a decimal number. "-0" is read as
// the decimal -0.0, since a whole -0 would lose its sign.
//
// A decimal number is written as the shortest text that reads back to the same bits
// (std::to_chars), with ".0" added when that text has neither a point nor an exponent, so that
// 1.0 is written "1.0" and reads back as a decimal number, not as the whole number 1.
//
// Choices JSON leaves open, made here once for every program:
//   - A key given twice keeps its first place and its last value, as JavaScript's JSON.parse
//     does. ReadOptions::duplicateKeys = reject refuses such text instead.
//   - Infinity and NaN cannot be written: write() throws. WriteOptions::nonFinite = null writes
//     null in their place, as JavaScript's JSON.stringify does.
//   - Binary data cannot be written: write() throws. A program that stores binary data in JSON
//     decides its own encoding before writing. WriteOptions::binary = null writes null in its place.
//   - Text read must be valid UTF-8, and a \u escape must not leave half a surrogate pair: both are
//     refused, since UTF-8 has no way to hold them. Text written that is not valid UTF-8 has each
//     bad byte replaced by U+FFFD, so that what was written can always be read back.
//   - Nesting deeper than ReadOptions::maxDepth (512) is refused, rather than run out of stack,
//     and write() throws past WriteOptions::maxDepth.

#pragma once

#include "Value.h"

#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>

namespace cv
{

class ParseError : public std::runtime_error
{
public:
    ParseError (std::size_t offsetIn, const std::string& message);
    std::size_t offset; // the byte in the text where reading stopped
};

class WriteError : public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

struct ReadOptions
{
    enum class DuplicateKeys { lastWins, reject };
    DuplicateKeys duplicateKeys = DuplicateKeys::lastWins;
    int maxDepth = 512;
};

struct WriteOptions
{
    enum class NonFinite { reject, null };
    bool pretty = false;
    int indent = 2;          // spaces per level, when pretty
    NonFinite nonFinite = NonFinite::reject;
    enum class Binary { reject, null };
    Binary binary = Binary::reject;
    int maxDepth = 512;      // deeper nesting throws, rather than run out of stack
};

// Reads one JSON value. Whitespace around it is allowed; anything else after it is an error.
Value parse (std::string_view text, const ReadOptions& options = {});

std::string write (const Value& value, const WriteOptions& options = {});

// The text write() gives a single double, on its own: the shortest that reads back to the same
// bits, always with a point or an exponent. Throws WriteError for infinity and NaN.
std::string formatDouble (double d);

} // namespace cv
