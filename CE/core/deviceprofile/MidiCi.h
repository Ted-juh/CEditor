#pragma once
#include "Wire.h"
#include <cv/Value.h>
#include <functional>
#include <memory>
#include <span>
#include <string>

namespace conspire::device
{
// One app's side of MIDI-CI (version 1.2) over Universal SysEx, on our own code. It finds devices
// (Discovery), reads, sets and follows their properties (Property Exchange) and reads and switches
// their profiles. What it sends is what the old program sent, byte for byte (MUIDs, chunks, header
// JSON; CE/conspire/tests/MidiCiTests.cpp holds some of the bytes), but for two of its mistakes:
// an Mcoded7 body is encoded once, not twice, and a character past ASCII is written \u00e9, not \ue9.
//
// Outgoing messages go to `Send`, whole SysEx from F0 to F7. Incoming SysEx goes to receive(); a
// message that is not MIDI-CI, or not for us, is ignored. Everything on one thread.
class MidiCiSession
{
public:
    using Send = std::function<void (const wire::Bytes&)>;
    using Answer = std::function<void (const cv::Value&)>;

    struct Events
    {
        std::function<void (std::uint32_t muid)> added;      // a device answered a Discovery
        std::function<void (std::uint32_t muid)> described;  // its ResourceList, DeviceInfo and ChannelList are in
        std::function<void (std::uint32_t muid)> removed;    // it invalidated its MUID
        // A profile went on or off. channel 0 is the whole device, else 1 to 16.
        std::function<void (std::uint32_t muid, const std::string& profileHex, int channel, bool enabled)> profileChanged;
    };

    // muid 0 picks a random one.
    explicit MidiCiSession (Send, std::uint32_t muid = 0);
    ~MidiCiSession();     // says goodbye: invalidates its MUID
    MidiCiSession (const MidiCiSession&) = delete;
    MidiCiSession& operator= (const MidiCiSession&) = delete;

    void setEvents (Events);
    void setClock (std::function<double()> milliseconds);

    static wire::Bytes discoveryInquiry (std::uint32_t muid);

    void startDiscovery();
    void receive (std::span<const std::uint8_t> sysex);
    std::uint32_t muid() const;
    std::vector<std::uint32_t> devices() const;

    // { muid, manufacturer, family, model, version, propertyExchange, profiles, names? }, codes as hex
    // text the way device profiles write them; null for a MUID that has not answered.
    cv::Value describe (std::uint32_t muid) const;
    cv::Value deviceInfo (std::uint32_t muid) const;
    cv::Value channelList (std::uint32_t muid) const;
    void fetch (std::uint32_t muid, const std::string& resource);       // kept for fetched()
    cv::Value fetched (std::uint32_t muid, const std::string& resource) const;

    // Answers { ok, status, message, mediaType, body? }; false (0) when the device has no property exchange.
    bool get (std::uint32_t muid, const std::string& resource, const cv::Value& opts, Answer done);
    bool set (std::uint32_t muid, const std::string& resource, const cv::Value& body, const cv::Value& opts, Answer done);
    int subscribe (std::uint32_t muid, const std::string& resource, const cv::Value& opts, Answer update);
    bool unsubscribe (int id);

    cv::Value profiles (std::uint32_t muid) const;        // [{ id, address, enabled }] on the device and every channel
    cv::Value blockProfiles (std::uint32_t muid) const;   // [{ id, active }] on the whole device
    void inquireProfiles (std::uint32_t muid, Answer done = {});
    void setProfile (std::uint32_t muid, const std::string& profileHex, bool on, int channel);

    bool tick();          // ends requests past their time, sends waiting ones; true while anything waits
    bool busy() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
}
