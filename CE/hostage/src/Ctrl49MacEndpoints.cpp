#include "Ctrl49Endpoints.h"
#include "Ctrl49MacEndpoints.h"

#if defined (__APPLE__)
#include <atomic>
#include <CoreMIDI/CoreMIDI.h>
#include <algorithm>
#include <chrono>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

namespace conspire::ctrl49
{
namespace
{
std::string property (MIDIObjectRef object, CFStringRef key)
{
    CFStringRef value = nullptr;
    if (MIDIObjectGetStringProperty (object, key, &value) != noErr || value == nullptr) return {};
    // ported: the old framework's String::fromCFString; CoreFoundation's own UTF-8 copy now.
    std::string result;
    const auto length = CFStringGetLength (value);
    const auto room = CFStringGetMaximumSizeForEncoding (length, kCFStringEncodingUTF8) + 1;
    std::vector<char> buffer ((size_t) room);
    if (CFStringGetCString (value, buffer.data(), room, kCFStringEncodingUTF8))
        result = buffer.data();
    CFRelease (value);
    return result;
}

// ported: the old framework's String::removeCharacters (" -") and equalsIgnoreCase.
std::string withoutSpacesOrDashes (std::string text)
{
    text.erase (std::remove_if (text.begin(), text.end(), [] (char c) { return c == ' ' || c == '-'; }), text.end());
    return text;
}

bool isCtrl49Name (const std::string& text)
{
    return txt::equalsIgnoreCase (withoutSpacesOrDashes (text), "CTRL49");
}

std::string uniqueIdText (MIDIEndpointRef endpoint)
{
    SInt32 uniqueId = 0;
    if (MIDIObjectGetIntegerProperty (endpoint, kMIDIPropertyUniqueID, &uniqueId) != noErr) return {};
    return std::to_string (uniqueId);
}

// ported: the old code matched a CoreMIDI endpoint to the old framework's device identifier (the
// unique ID, sometimes with the device's ID in front). The identifier is now the program's own:
// the unique ID as text, or a cm::LivePort handle whose number is the endpoint or its unique ID.
bool endpointIs (MIDIEndpointRef endpoint, const std::string& identifier)
{
    if (identifier.empty()) return false;
    const auto id = uniqueIdText (endpoint);
    if (! id.empty() && (identifier == id || txt::endsWith (identifier, " " + id))) return true;
    const auto newline = identifier.find ('\n');
    if (newline == std::string::npos) return false;
    const auto number = identifier.substr (0, newline);
    return number == id || number == std::to_string ((unsigned long long) endpoint);
}

struct MacSurface final : IControllerOutput
{
    MIDIClientRef client = 0;
    MIDIPortRef outputPort = 0, inputPort = 0;
    MIDIEndpointRef display = 0, lights = 0, controls = 0;
    std::mutex mutex;
    std::deque<Bytes> messages;
    Bytes partialSysEx;
    bool overflowed = false;
    std::atomic<bool> unplugged { false };

    // CoreMIDI keeps an unplugged keyboard's endpoints, marks them offline and still accepts what
    // is sent to them. Plugged in again they come back as they were, but the keyboard has started
    // afresh and has no page. So offline once is the end of this connection, however short it was.
    bool lost()
    {
        SInt32 offline = 0;
        const auto status = MIDIObjectGetIntegerProperty (display, kMIDIPropertyOffline, &offline);
        if (status == kMIDIObjectNotFound || (status == noErr && offline != 0)) unplugged.store (true);
        return unplugged.load();
    }

    ~MacSurface() override
    {
        stopInput(); // callbacks must be gone before the mutex and queue are destroyed
        if (outputPort) MIDIPortDispose (outputPort);
        if (client) MIDIClientDispose (client);
    }

    // ported: the input was the old framework's MIDI input on the same endpoint; CoreMIDI's own
    // input port now, read here. Disposing the port stops its callbacks before it returns.
    void stopInput()
    {
        if (inputPort) MIDIPortDispose (inputPort);
        inputPort = 0;
    }

    static void received (const MIDIPacketList* list, void* self, void*)
    {
        auto& surface = *static_cast<MacSurface*> (self);
        const MIDIPacket* packet = &list->packet[0];
        for (UInt32 p = 0; p < list->numPackets; ++p)
        {
            surface.take (packet->data, packet->length);
            packet = MIDIPacketNext (packet);
        }
    }

    // One packet's bytes into whole messages: a SysEx may span packets, the rest are short.
    void take (const Byte* bytes, UInt16 length)
    {
        for (UInt16 i = 0; i < length;)
        {
            const auto status = bytes[i];
            if (status == 0xf0 || ! partialSysEx.empty())
            {
                if (status == 0xf0) partialSysEx.clear();
                while (i < length)
                {
                    const auto b = bytes[i++];
                    if (b >= 0x80 && b != 0xf0 && b != 0xf7 && b < 0xf8) { partialSysEx.clear(); --i; break; }
                    if (b >= 0xf8) continue;   // real time inside a SysEx: not part of it
                    partialSysEx.push_back (b);
                    if (partialSysEx.size() > 65536) { partialSysEx.clear(); break; }
                    if (b == 0xf7) { push (std::exchange (partialSysEx, {})); break; }
                }
                continue;
            }
            if (status < 0x80) { ++i; continue; }   // running status is not used by the keyboard
            const int size = status >= 0xf8 ? 1 : status == 0xf1 || status == 0xf3 ? 2 : status == 0xf2 ? 3
                           : status >= 0xf0 ? 1 : (status & 0xf0) == 0xc0 || (status & 0xf0) == 0xd0 ? 2 : 3;
            if (i + size > length) break;
            push (Bytes (bytes + i, bytes + i + size));
            i = (UInt16) (i + size);
        }
    }

    void push (Bytes message)
    {
        const std::lock_guard<std::mutex> lock (mutex);
        if (messages.size() >= 1024) { overflowed = true; return; }
        messages.push_back (std::move (message));
    }

    bool sendPacket (MIDIEndpointRef destination, const uint8_t* bytes, size_t count)
    {
        MIDIPacketList list {};
        auto* packet = MIDIPacketListInit (&list);
        if (MIDIPacketListAdd (&list, sizeof (list), packet, 0, count, bytes) == nullptr) return false;
        return MIDISend (outputPort, destination, &list) == noErr;
    }

    std::optional<Bytes> dequeue()
    {
        const std::lock_guard<std::mutex> lock (mutex);
        if (messages.empty()) return {};
        auto result = std::move (messages.front());
        messages.pop_front();
        return result;
    }

    std::string failure()
    {
        {
            const std::lock_guard<std::mutex> lock (mutex);
            if (overflowed) return "CTRL49 control input overflowed; reconnecting";
        }
        if (lost()) return "CTRL49 MIDI endpoint disconnected";
        // ported: the old code also looked for its two devices in the old framework's lists; an
        // endpoint that is gone reads as offline or not found above, which is the same answer.
        SInt32 offline = 0;
        const auto status = MIDIObjectGetIntegerProperty (controls, kMIDIPropertyOffline, &offline);
        if (status == kMIDIObjectNotFound || (status == noErr && offline != 0))
            return "CTRL49 MIDI endpoint disconnected";
        return {};
    }

    void sendSysEx (const Bytes& frame) override
    {
        // Preserve the Linux transport's USB pacing. CoreMIDI sends raw MIDI
        // packets; continuation packets need not begin a new SysEx message.
        if (lost()) throw std::runtime_error ("CTRL49 MIDI endpoint disconnected");
        for (size_t offset = 0; offset < frame.size();)
        {
            const auto count = std::min<size_t> (48, frame.size() - offset);
            if (! sendPacket (display, frame.data() + offset, count))
                throw std::runtime_error ("CoreMIDI could not send the CTRL49 display packet");
            offset += count;
            if (offset < frame.size()) std::this_thread::sleep_for (std::chrono::milliseconds (1));
        }
    }
};
}

bool isCtrl49MacControlInput (const std::string& identifier)
{
    for (ItemCount d = 0; d < MIDIGetNumberOfDevices(); ++d)
    {
        const auto device = MIDIGetDevice (d);
        if (! isCtrl49Name (property (device, kMIDIPropertyModel)) && ! isCtrl49Name (property (device, kMIDIPropertyName))) continue;
        std::vector<MIDIEndpointRef> sources;
        for (ItemCount e = 0; e < MIDIDeviceGetNumberOfEntities (device); ++e)
        {
            const auto entity = MIDIDeviceGetEntity (device, e);
            for (ItemCount i = 0; i < MIDIEntityGetNumberOfSources (entity); ++i)
                sources.push_back (MIDIEntityGetSource (entity, i));
        }
        if (sources.size() == 4 && endpointIs (sources[2], identifier)) return true;
    }
    return false;
}

std::unique_ptr<Ctrl49SurfaceEndpoints> discoverCtrl49Endpoints (const std::filesystem::path&)
{
    MIDIDeviceRef selected = 0;
    for (ItemCount i = 0; i < MIDIGetNumberOfDevices(); ++i)
    {
        const auto device = MIDIGetDevice (i);
        SInt32 offline = 0;
        if (MIDIObjectGetIntegerProperty (device, kMIDIPropertyOffline, &offline) == noErr && offline) continue;
        if (! isCtrl49Name (property (device, kMIDIPropertyModel)) && ! isCtrl49Name (property (device, kMIDIPropertyName))) continue;
        if (selected != 0)
            throw Ctrl49DiscoveryProblem ("captureFailed", "More than one CTRL49 is connected; select one before using the Mac preview");
        selected = device;
    }
    if (selected == 0) return nullptr;

    std::vector<MIDIEndpointRef> sources, destinations;
    for (ItemCount e = 0; e < MIDIDeviceGetNumberOfEntities (selected); ++e)
    {
        const auto entity = MIDIDeviceGetEntity (selected, e);
        for (ItemCount i = 0; i < MIDIEntityGetNumberOfSources (entity); ++i)
            sources.push_back (MIDIEntityGetSource (entity, i));
        for (ItemCount i = 0; i < MIDIEntityGetNumberOfDestinations (entity); ++i)
            destinations.push_back (MIDIEntityGetDestination (entity, i));
    }
    // Provisional CoreMIDI mapping of the four USB MIDI cables established on Linux:
    // display out 1, controls in 3, Mackie lights out 4. Must be verified on hardware.
    if (sources.size() != 4 || destinations.size() != 4)
        throw Ctrl49DiscoveryProblem ("captureFailed", "CTRL49 does not expose four MIDI cables; capture the CoreMIDI endpoint inventory");
    auto surface = std::make_unique<MacSurface>();
    surface->display = destinations[0];
    surface->lights = destinations[3];
    surface->controls = sources[2];
    if (MIDIClientCreate (CFSTR ("HoSTage CTRL49"), nullptr, nullptr, &surface->client) != noErr
        || MIDIOutputPortCreate (surface->client, CFSTR ("Display and lights"), &surface->outputPort) != noErr
        || MIDIInputPortCreate (surface->client, CFSTR ("Controls"), &MacSurface::received, surface.get(), &surface->inputPort) != noErr
        || MIDIPortConnectSource (surface->inputPort, surface->controls, nullptr) != noErr)
        throw Ctrl49DiscoveryProblem ("portBusy", "Could not open CTRL49 display/control MIDI endpoints");
    auto ends = std::make_unique<Ctrl49SurfaceEndpoints>();
    auto* link = surface.get();
    ends->dequeueInput = [link] { return link->dequeue(); };
    ends->inputRunning = [link] { return link->failure().empty(); };
    ends->inputFailure = [link] { return link->failure(); };
    ends->closeInput = [link] { link->stopInput(); };
    if (link->lights)
        ends->setBlueButtonLight = [link] (int strip, bool on)
        {
            if (strip < 0 || strip >= 8) return false;
            const uint8_t bytes[] { 0x90, static_cast<uint8_t> (16 + strip), static_cast<uint8_t> (on ? 127 : 0) };
            return link->sendPacket (link->lights, bytes, sizeof (bytes));
        };
    ends->description = "CTRL49 CoreMIDI (Mac preview)";
    ends->output = std::move (surface);
    return ends;
}
}
#endif
