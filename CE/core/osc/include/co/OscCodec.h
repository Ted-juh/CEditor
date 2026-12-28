// OscCodec.h — reading and writing Open Sound Control 1.0, for ce.osc (docs/design/ce-osc-module.md).
//
// Every type the design lists, read and written:
//
//   i h  whole numbers (32 and 64 bit)   -> a number
//   f d  decimal numbers (32 and 64 bit) -> a number
//   s S  text, symbol                    -> text
//   T F  true, false                     -> true, false
//   N I  nothing, impulse                -> nothing; true
//   b    bytes                           -> a list of numbers
//   r    colour                          -> "#RRGGBBAA"
//   m    MIDI message                    -> a list of four bytes
//   t    time                            -> a number of seconds since 1900 (1 / 2^32 is "at once")
//   c    character                       -> text
//   [ ]  an array                        -> a list
//
// A message is { address, args, types[, time] }; `types` keeps the tags as sent, so a script can tell
// 1 from 1.0. Pure: no socket, no thread, so the tests drive it with captured packets.

#pragma once

#include "cv/Value.h"

#include <cstdint>
#include <string>
#include <vector>

namespace co
{

using Bytes = std::vector<std::uint8_t>;

double timeTagToNumber (std::uint64_t tag);
std::uint64_t numberToTimeTag (double seconds);

// The messages in one packet, a bundle's in order, each with the bundle's time. A message that
// cannot be read is left out and counted in `bad`; the rest of a bundle still arrives.
cv::Array decodePacket (const void* data, std::size_t size, int& bad, std::string& firstError);

// Whether `tag` can carry `v`, as ce.osc's checks read it (oscCore.js says the same in words).
bool fits (char tag, const cv::Value& v);

// One message as bytes. Empty, with `error`, when `types` does not fit `args`.
Bytes encodeMessage (const std::string& address, const cv::Array& args, const std::string& types, std::string& error);

// Several messages as one bundle, to be acted on at `time` (0: at once).
Bytes encodeBundle (const std::vector<Bytes>& messages, double time);

// Whether an OSC address matches a pattern, part by part between the slashes: * ? [a-z] [!a] {one,two}.
bool addressMatches (const std::string& pattern, const std::string& address);

} // namespace co
