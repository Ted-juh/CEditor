// SimulatedSynth.h — a synth that is not there: what the device a profile describes would answer,
// so a profile can be made and tried without the hardware. It is the "Simulated synth" output in
// the device service's port list (Decoy, in the plan's names).
//
// All of it is read from the profile:
//   - The Universal Identity Request (F0 7E <id> 06 01 F7) is answered from the profile's identity
//     block.
//   - A profile that writes by address (Roland's DT1 and RQ1 shape: header, $address, value,
//     $checksum, F7) gets a memory. It starts with every parameter at its default, a write is
//     stored at its address, and a request is answered with write messages for the range asked
//     for, at most 256 data bytes each. A message with a wrong checksum is ignored, as hardware
//     ignores one.
// It answers on its own device id or the broadcast id 7F. It makes no sound and sends nothing by
// itself. Bytes in, bytes out: when the replies arrive is the service's business.

#pragma once
#include <cv/Value.h>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace conspire::device
{
class SimulatedSynth
{
public:
    using Bytes = std::vector<std::uint8_t>;
    explicit SimulatedSynth (const cv::Object& profile);

    // What the synth sends back for one complete message: nothing, or its replies in order.
    std::vector<Bytes> receive (std::span<const std::uint8_t> message);

    bool holdsMemory() const { return addressed; }
    int byteAt (int address) const;

    static constexpr int maxReplyDataBytes = 256;

private:
    struct Shape
    {
        Bytes header;
        std::vector<std::size_t> variablePositions; // the device id, in every protocol of this shape
    };
    bool addressed = false;
    Shape write, request;
    int addressBytes = 0, checksumBytes = 0, checksumOffset = 0xa5;
    std::string checksumType;
    int deviceId = 0x10;
    Bytes identityReply;
    std::map<int, std::uint8_t> memory;

    bool matches (std::span<const std::uint8_t> message, const Shape&) const;
    bool checksumOk (std::span<const std::uint8_t> message, std::size_t from, std::size_t to) const;
    bool readWrite (std::span<const std::uint8_t> message, int& address, Bytes& data) const;
    Bytes writeMessage (int address, const Bytes& data) const;
};
}
