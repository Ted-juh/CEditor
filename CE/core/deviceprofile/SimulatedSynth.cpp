#include "SimulatedSynth.h"
#include "Decode.h"
#include "ProfileChecksums.h"
#include "Request.h"
#include <algorithm>
#include <cctype>

namespace conspire::device
{
using namespace wire;

namespace
{
std::string trimmed (const std::string& s)
{
    auto from = s.find_first_not_of (" \t\r\n");
    if (from == s.npos) return {};
    return s.substr (from, s.find_last_not_of (" \t\r\n") - from + 1);
}

std::string upper (std::string s)
{
    for (auto& c : s) c = char (std::toupper ((unsigned char) c));
    return s;
}

int number (std::span<const std::uint8_t> bytes, std::size_t at, int count)
{
    int value = 0;
    for (int i = 0; i < count; ++i) value = (value << 7) | (bytes[at + std::size_t (i)] & 0x7f);
    return value;
}

SimulatedSynth::Bytes sevenBitBytes (int value, int count)
{
    SimulatedSynth::Bytes bytes;
    for (int i = count - 1; i >= 0; --i) bytes.push_back (std::uint8_t ((value >> (7 * i)) & 0x7f));
    return bytes;
}
}

SimulatedSynth::SimulatedSynth (const cv::Object& profile)
{
    const cv::Object* variables = nullptr;
    if (auto* v = profile.find ("variables"); v && v->isObject()) variables = &v->asObject();
    if (variables)
        if (auto* id = variables->find ("deviceId"); id && id->isInt() && id->asInt() >= 0 && id->asInt() <= 127)
            deviceId = int (id->asInt());

    // The identity reply: F0 7E <id> 06 02, maker (1 or 3), family (2), model (2), revision (4), F7.
    if (auto* identity = profile.find ("identity"); identity && identity->isObject())
        try
        {
            auto& block = identity->asObject();
            auto maker = pattern (profile, block.find ("manufacturerId"));
            auto family = pattern (profile, block.find ("familyCode"));
            auto model = pattern (profile, block.find ("modelNumber"));
            auto revision = pattern (profile, block.find ("revision"));
            if (maker.size() == 1 || maker.size() == 3)
            {
                family.resize (std::max<std::size_t> (family.size(), 2), 0);
                model.resize (std::max<std::size_t> (model.size(), 2), 0);
                if (revision.empty()) revision.assign (4, 0);
                identityReply = { 0xf0, 0x7e, std::uint8_t (deviceId), 0x06, 0x02 };
                for (auto* part : { &maker, &family, &model, &revision })
                    for (auto b : *part) identityReply.push_back (b & 0x7f);
                identityReply.push_back (0xf7);
            }
        }
        catch (const std::exception&) { identityReply.clear(); }

    // The addressed protocol: one write recipe ($encodedValue) and one request recipe ($size), each
    // header, $address, the value, $checksum, F7, with the same checksum.
    auto* recipes = profile.find ("messageRecipes");
    if (!recipes || !recipes->isArray()) return;
    std::string writeId, writeSum, requestSum;
    int writeOffset = 0xa5;
    bool haveWrite = false, haveRequest = false;
    for (auto& value : recipes->asArray())
    {
        if (!value.isObject()) continue;
        auto& recipe = value.asObject();
        auto* items = recipe.find ("template");
        auto* checksum = recipe.find ("checksum");
        if (text (recipe, "kind") != "sysex" || !items || !items->isArray() || !checksum || !checksum->isObject()) continue;
        std::vector<std::string> tokens;
        for (auto& item : items->asArray()) tokens.push_back (item.isString() ? trimmed (item.asString()) : std::string());
        auto at = std::size_t (std::find (tokens.begin(), tokens.end(), "$address") - tokens.begin());
        if (at < 1 || tokens.size() != at + 4 || tokens[at + 2] != "$checksum" || upper (tokens[at + 3]) != "F7") continue;
        const auto& kind = tokens[at + 1];
        if (kind != "$encodedValue" && kind != "$size") continue;
        auto& sum = checksum->asObject();
        if (text (sum, "from") != "$address" || text (sum, "to") != kind) continue;

        Shape shape;
        bool ok = true;
        for (std::size_t i = 0; i < at && ok; ++i)
        {
            if (tokens[i].starts_with ('$'))
            {
                auto* v = variables ? variables->find (tokens[i].substr (1)) : nullptr;
                if (!v || !v->isInt() || v->asInt() < 0 || v->asInt() > 127) ok = false;
                else
                {
                    shape.variablePositions.push_back (i);
                    shape.header.push_back (std::uint8_t (v->asInt()));
                }
            }
            else
                try
                {
                    auto b = parseHex (tokens[i]);
                    if (b.size() != 1) ok = false;
                    else shape.header.push_back (b.front());
                }
                catch (const std::exception&) { ok = false; }
        }
        if (!ok || shape.header.size() < 2 || shape.header.front() != 0xf0) continue;
        auto offset = sum.find ("offset");
        if (kind == "$encodedValue" && !haveWrite)
        {
            write = shape;
            haveWrite = true;
            writeId = std::string (text (recipe, "id"));
            writeSum = std::string (text (sum, "type"));
            writeOffset = offset && offset->isInt() ? int (offset->asInt()) : 0xa5;
        }
        else if (kind == "$size" && !haveRequest)
        {
            request = shape;
            haveRequest = true;
            requestSum = std::string (text (sum, "type"));
        }
    }
    if (!haveWrite || !haveRequest || writeSum != requestSum) return;
    const std::uint8_t zero = 0;
    checksumBytes = int (checksums::toBytes (writeSum, std::span (&zero, 1), writeOffset).size());
    if (checksumBytes < 1) return;
    checksumType = writeSum;
    checksumOffset = writeOffset;

    // How wide an address is: what the parameters written through the write recipe give.
    auto* parameters = profile.find ("parameters");
    const cv::Object* writeRecipe = nullptr;
    for (auto& value : recipes->asArray())
        if (value.isObject() && text (value.asObject(), "id") == writeId) writeRecipe = &value.asObject();
    if (parameters && parameters->isArray())
        for (auto& value : parameters->asArray())
            if (value.isObject() && text (value.asObject(), "messageRecipe") == writeId)
                try
                {
                    auto address = parseHex (text (value.asObject(), "address"));
                    if (!address.empty()) { addressBytes = int (address.size()); break; }
                }
                catch (const std::exception&) {}
    if (addressBytes < 1 || !writeRecipe) return;
    addressed = true;

    // Every parameter at its default: the write message the profile would send for it, stored.
    for (auto& value : parameters->asArray())
    {
        if (!value.isObject() || text (value.asObject(), "messageRecipe") != writeId) continue;
        auto* fallback = value.asObject().find ("default");
        if (!fallback) continue;
        try
        {
            auto message = sysexBytes (profile, value.asObject(), *writeRecipe, *fallback);
            int address = 0;
            Bytes data;
            if (readWrite (message, address, data))
                for (std::size_t i = 0; i < data.size(); ++i) memory[address + int (i)] = data[i] & 0x7f;
        }
        catch (const std::exception&) {} // a default the profile cannot encode: left out
    }
}

int SimulatedSynth::byteAt (int address) const
{
    auto found = memory.find (address);
    return found == memory.end() ? -1 : found->second;
}

bool SimulatedSynth::matches (std::span<const std::uint8_t> message, const Shape& shape) const
{
    if (message.size() < shape.header.size()) return false;
    for (std::size_t i = 0; i < shape.header.size(); ++i)
    {
        bool variable = std::find (shape.variablePositions.begin(), shape.variablePositions.end(), i) != shape.variablePositions.end();
        if (variable ? message[i] != deviceId && message[i] != 0x7f : message[i] != shape.header[i]) return false;
    }
    return true;
}

bool SimulatedSynth::checksumOk (std::span<const std::uint8_t> message, std::size_t from, std::size_t to) const
{
    auto expected = checksums::toBytes (checksumType, message.subspan (from, to - from), checksumOffset);
    if (int (expected.size()) != checksumBytes || to + expected.size() > message.size()) return false;
    return std::equal (expected.begin(), expected.end(), message.begin() + std::ptrdiff_t (to));
}

bool SimulatedSynth::readWrite (std::span<const std::uint8_t> message, int& address, Bytes& data) const
{
    const auto dataStart = write.header.size() + std::size_t (addressBytes);
    if (message.size() < dataStart + std::size_t (checksumBytes) + 2 || message.back() != 0xf7) return false;
    const auto checksumAt = message.size() - 1 - std::size_t (checksumBytes);
    if (checksumAt <= dataStart || !matches (message, write) || !checksumOk (message, write.header.size(), checksumAt))
        return false;
    address = number (message, write.header.size(), addressBytes);
    data.assign (message.begin() + std::ptrdiff_t (dataStart), message.begin() + std::ptrdiff_t (checksumAt));
    return true;
}

SimulatedSynth::Bytes SimulatedSynth::writeMessage (int address, const Bytes& data) const
{
    Bytes bytes = write.header;
    for (auto at : write.variablePositions) bytes[at] = std::uint8_t (deviceId);
    auto covered = sevenBitBytes (address, addressBytes);
    covered.insert (covered.end(), data.begin(), data.end());
    bytes.insert (bytes.end(), covered.begin(), covered.end());
    auto sum = checksums::toBytes (checksumType, covered, checksumOffset);
    bytes.insert (bytes.end(), sum.begin(), sum.end());
    bytes.push_back (0xf7);
    return bytes;
}

std::vector<SimulatedSynth::Bytes> SimulatedSynth::receive (std::span<const std::uint8_t> message)
{
    if (message.size() < 2 || message.front() != 0xf0 || message.back() != 0xf7) return {};

    if (message.size() == 6 && message[1] == 0x7e && message[3] == 0x06 && message[4] == 0x01)
    {
        if (!identityReply.empty() && (message[2] == deviceId || message[2] == 0x7f)) return { identityReply };
        return {};
    }
    if (!addressed) return {};

    int address = 0;
    Bytes data;
    if (readWrite (message, address, data))
    {
        for (std::size_t i = 0; i < data.size(); ++i) memory[address + int (i)] = data[i] & 0x7f;
        return {};
    }

    const auto headerSize = request.header.size();
    const auto expected = headerSize + std::size_t (2 * addressBytes + checksumBytes) + 1;
    if (message.size() != expected || !matches (message, request)
        || !checksumOk (message, headerSize, expected - 1 - std::size_t (checksumBytes)))
        return {};
    const auto start = number (message, headerSize, addressBytes);
    // No synth answers more than a few kilobytes to one request; a wild size is not a reason to
    // build megabytes of replies.
    const auto size = std::min (number (message, headerSize + std::size_t (addressBytes), addressBytes), 0x10000);
    std::vector<Bytes> replies;
    for (int chunk = start; chunk < start + size; chunk += maxReplyDataBytes)
    {
        Bytes reply;
        for (int a = chunk; a < std::min (start + size, chunk + maxReplyDataBytes); ++a)
            reply.push_back (std::uint8_t (std::max (0, byteAt (a))));
        replies.push_back (writeMessage (chunk, reply));
    }
    return replies;
}
}
