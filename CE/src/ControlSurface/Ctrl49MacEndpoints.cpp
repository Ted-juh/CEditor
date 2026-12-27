#include "Ctrl49Endpoints.h"
#include "Ctrl49MacEndpoints.h"

#if JUCE_MAC
#include <atomic>
#include <CoreMIDI/CoreMIDI.h>
#include <algorithm>
#include <chrono>
#include <deque>
#include <mutex>
#include <vector>

namespace conspire::ctrl49
{
namespace
{
juce::String property (MIDIObjectRef object, CFStringRef key)
{
    CFStringRef value = nullptr;
    if (MIDIObjectGetStringProperty (object, key, &value) != noErr || value == nullptr) return {};
    const auto result = juce::String::fromCFString (value);
    CFRelease (value);
    return result;
}

juce::String juceIdentifier (MIDIEndpointRef endpoint, const juce::Array<juce::MidiDeviceInfo>& devices)
{
    SInt32 uniqueId = 0;
    if (MIDIObjectGetIntegerProperty (endpoint, kMIDIPropertyUniqueID, &uniqueId) != noErr) return {};
    const auto id = juce::String (uniqueId);
    juce::String found;
    for (const auto& device : devices)
        // JUCE 8.0.7 may prefix the device ID to the endpoint's ID (CoreMidiHelpers).
        if (device.identifier == id || device.identifier.endsWith (" " + id))
        {
            if (found.isNotEmpty()) return {}; // ambiguous: never route to a guessed cable
            found = device.identifier;
        }
    return found;
}

struct MacSurface final : IControllerOutput, juce::MidiInputCallback
{
    std::unique_ptr<juce::MidiInput> input;
    MIDIClientRef client = 0;
    MIDIPortRef outputPort = 0;
    MIDIEndpointRef display = 0, lights = 0;
    juce::String inputId, outputId;
    std::mutex mutex;
    std::deque<Bytes> messages;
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
        if (input) input->stop();
        input.reset(); // callbacks must be gone before the mutex and queue are destroyed
        if (outputPort) MIDIPortDispose (outputPort);
        if (client) MIDIClientDispose (client);
    }

    bool sendPacket (MIDIEndpointRef destination, const uint8_t* bytes, size_t count)
    {
        MIDIPacketList list {};
        auto* packet = MIDIPacketListInit (&list);
        if (MIDIPacketListAdd (&list, sizeof (list), packet, 0, count, bytes) == nullptr) return false;
        return MIDISend (outputPort, destination, &list) == noErr;
    }

    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& message) override
    {
        if (message.getRawDataSize() > 65536) return;
        const std::lock_guard<std::mutex> lock (mutex);
        if (messages.size() >= 1024) { overflowed = true; return; }
        messages.emplace_back (message.getRawData(), message.getRawData() + message.getRawDataSize());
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
        const auto present = [] (const auto& devices, const auto& id)
        {
            for (const auto& device : devices) if (device.identifier == id) return true;
            return false;
        };
        if (! present (juce::MidiInput::getAvailableDevices(), inputId)
            || ! present (juce::MidiOutput::getAvailableDevices(), outputId))
            return "CTRL49 MIDI endpoint disconnected";
        return {};
    }

    void sendSysEx (const Bytes& frame) override
    {
        // Preserve the Linux transport's USB pacing. JUCE/CoreMIDI sends raw MIDI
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

bool isCtrl49MacControlInput (const juce::String& identifier)
{
    const auto inputs = juce::MidiInput::getAvailableDevices();
    for (ItemCount d = 0; d < MIDIGetNumberOfDevices(); ++d)
    {
        const auto device = MIDIGetDevice (d);
        const auto model = property (device, kMIDIPropertyModel).removeCharacters (" -");
        const auto name = property (device, kMIDIPropertyName).removeCharacters (" -");
        if (! model.equalsIgnoreCase ("CTRL49") && ! name.equalsIgnoreCase ("CTRL49")) continue;
        std::vector<MIDIEndpointRef> sources;
        for (ItemCount e = 0; e < MIDIDeviceGetNumberOfEntities (device); ++e)
        {
            const auto entity = MIDIDeviceGetEntity (device, e);
            for (ItemCount i = 0; i < MIDIEntityGetNumberOfSources (entity); ++i)
                sources.push_back (MIDIEntityGetSource (entity, i));
        }
        if (sources.size() == 4 && juceIdentifier (sources[2], inputs) == identifier) return true;
    }
    return false;
}

std::unique_ptr<Ctrl49SurfaceEndpoints> discoverCtrl49Endpoints (const juce::File&)
{
    MIDIDeviceRef selected = 0;
    for (ItemCount i = 0; i < MIDIGetNumberOfDevices(); ++i)
    {
        const auto device = MIDIGetDevice (i);
        SInt32 offline = 0;
        if (MIDIObjectGetIntegerProperty (device, kMIDIPropertyOffline, &offline) == noErr && offline) continue;
        const auto model = property (device, kMIDIPropertyModel).removeCharacters (" -");
        const auto name = property (device, kMIDIPropertyName).removeCharacters (" -");
        if (! model.equalsIgnoreCase ("CTRL49") && ! name.equalsIgnoreCase ("CTRL49")) continue;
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
    const auto inputs = juce::MidiInput::getAvailableDevices();
    const auto outputs = juce::MidiOutput::getAvailableDevices();
    surface->inputId = juceIdentifier (sources[2], inputs);
    surface->outputId = juceIdentifier (destinations[0], outputs);
    if (surface->inputId.isEmpty() || surface->outputId.isEmpty())
        throw Ctrl49DiscoveryProblem ("captureFailed", "Cannot match CTRL49 CoreMIDI endpoints to JUCE devices");
    surface->input = juce::MidiInput::openDevice (surface->inputId, surface.get());
    surface->display = destinations[0];
    surface->lights = destinations[3];
    if (! surface->input
        || MIDIClientCreate (CFSTR ("HoSTage CTRL49"), nullptr, nullptr, &surface->client) != noErr
        || MIDIOutputPortCreate (surface->client, CFSTR ("Display and lights"), &surface->outputPort) != noErr)
        throw Ctrl49DiscoveryProblem ("portBusy", "Could not open CTRL49 display/control MIDI endpoints");
    surface->input->start();
    auto ends = std::make_unique<Ctrl49SurfaceEndpoints>();
    auto* link = surface.get();
    ends->dequeueInput = [link] { return link->dequeue(); };
    ends->inputRunning = [link] { return link->failure().empty(); };
    ends->inputFailure = [link] { return link->failure(); };
    ends->closeInput = [link]
    {
        if (link->input) link->input->stop();
        link->input.reset();
    };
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
