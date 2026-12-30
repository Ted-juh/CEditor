#include "Native.h"
#include <CoreMIDI/CoreMIDI.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace cm
{
std::string MidiSystem::apiName() { return "core"; }
std::string MidiSystem::apiDisplayName() { return "CoreMIDI"; }

namespace nativeMidi
{
static void check (OSStatus rc)
{
    if (rc) throw std::runtime_error ("CoreMIDI error " + std::to_string (rc));
}

static std::string property (MIDIObjectRef object, CFStringRef key)
{
    CFStringRef value = nullptr;
    if (! object || MIDIObjectGetStringProperty (object, key, &value) || ! value) return {};
    auto size = CFStringGetMaximumSizeForEncoding (CFStringGetLength (value), kCFStringEncodingUTF8) + 1;
    std::string result (size, 0);
    if (! CFStringGetCString (value, result.data(), size, kCFStringEncodingUTF8)) result.clear();
    else result.resize (std::char_traits<char>::length (result.data()));
    CFRelease (value);
    return result;
}

struct Client
{
    MIDIClientRef ref {};
    Client (const std::string& name, MIDINotifyProc notify = nullptr, void* context = nullptr)
    {
        auto title = CFStringCreateWithCString (nullptr, name.c_str(), kCFStringEncodingUTF8);
        if (! title) throw std::runtime_error ("Invalid MIDI client name");
        auto rc = MIDIClientCreate (title, notify, context, &ref);
        CFRelease (title);
        check (rc);
    }
    ~Client() { MIDIClientDispose (ref); }
};

// What a listener's read callback works on. CoreMIDI calls read on a thread of its own, and
// nothing says that disposing the port or the client waits for a call under way, or that none
// comes after it. So the callback is given a number, not a pointer, and looks this up in a
// table: a listener that has gone is not found, and nothing of it is touched. A call that did
// find it keeps it alive until it returns, the stream and the function it calls included.
struct Reading
{
    std::mutex feeding;                          // held while a packet list is fed to the stream
    std::atomic<bool> open { true };             // false once the listener is going
    std::atomic<std::thread::id> feeder {};      // the thread inside read, when there is one
    Stream stream;

    Reading (Receive fn, Report said)
        : stream ([this, receive = std::move (fn)] (std::vector<uint8_t>&& bytes)
                  {
                      // A listener destroyed by the message before this one gets no more.
                      if (open.load()) receive (std::move (bytes));
                  },
                  std::move (said)) {}
};

static std::mutex& readingsLock()
{
    static auto& lock = *new std::mutex;      // never destroyed: a callback may come at exit
    return lock;
}

static std::map<std::uintptr_t, std::shared_ptr<Reading>>& readings()
{
    static auto& table = *new std::map<std::uintptr_t, std::shared_ptr<Reading>>;
    return table;
}

/** A listener's entry in the table, taken out when the listener goes (or never finished
    being made). */
struct Registration
{
    std::uintptr_t token = 0;

    explicit Registration (std::shared_ptr<Reading> reading)
    {
        static std::atomic<std::uintptr_t> next { 1 };
        token = next.fetch_add (1);
        std::lock_guard guard (readingsLock());
        readings().emplace (token, std::move (reading));
    }
    Registration (const Registration&) = delete;
    Registration& operator= (const Registration&) = delete;
    ~Registration() { remove(); }

    void remove()
    {
        std::lock_guard guard (readingsLock());
        readings().erase (token);
    }
};

struct Listener final : Input
{
    std::shared_ptr<Reading> reading;
    Registration registration;
    Client client;
    MIDIPortRef input {};
    MIDIEndpointRef source {};

    static void read (const MIDIPacketList* list, void* context, void*)
    {
        std::shared_ptr<Reading> state;
        {
            std::lock_guard guard (readingsLock());
            const auto found = readings().find (reinterpret_cast<std::uintptr_t> (context));
            if (found == readings().end()) return;
            state = found->second;
        }
        std::lock_guard guard (state->feeding);
        if (! state->open.load()) return;
        state->feeder.store (std::this_thread::get_id());
        auto packet = &list->packet[0];
        for (UInt32 i = 0; i < list->numPackets && state->open.load(); ++i)
        {
            state->stream.feed ({ packet->data, packet->length });
            packet = MIDIPacketNext (packet);
        }
        state->feeder.store (std::thread::id {});
    }

    Listener (const std::string& name, Id id, Receive fn, Report said)
        : reading (std::make_shared<Reading> (std::move (fn), std::move (said))),
          registration (reading), client (name), source (id)
    {
        check (MIDIInputPortCreate (client.ref, CFSTR ("Input"), read,
                                    reinterpret_cast<void*> (registration.token), &input));
        check (MIDIPortConnectSource (input, id, nullptr));
    }

    // The port goes first, which should end new calls, and the table entry next, so that one
    // which comes all the same finds nothing. A call still feeding the stream on another
    // thread is waited for: after this returns the function is not called again. A listener
    // destroyed from inside its own function (read holds the lock, on this thread) is not
    // waited for, which would never end: read stops when the function returns, and the stream
    // lives until then.
    ~Listener() override
    {
        if (input)
        {
            MIDIPortDisconnectSource (input, source);
            MIDIPortDispose (input);
        }
        registration.remove();
        if (reading->feeder.load() == std::this_thread::get_id())
        {
            reading->open.store (false);
            return;
        }
        std::lock_guard guard (reading->feeding);
        reading->open.store (false);
    }
};

struct Sender final : Output
{
    Client client;
    MIDIPortRef output {};
    MIDIEndpointRef destination;

    Sender (const std::string& name, Id id) : client (name), destination (id)
    {
        check (MIDIOutputPortCreate (client.ref, CFSTR ("Output"), &output));
    }

    std::string send (std::span<const uint8_t> bytes) override
    {
        alignas (MIDIPacketList) std::array<Byte, 4096 + sizeof (MIDIPacketList)> storage;
        auto list = reinterpret_cast<MIDIPacketList*> (storage.data());
        while (! bytes.empty())
        {
            auto n = std::min<size_t> (4096, bytes.size());
            auto packet = MIDIPacketListInit (list);
            if (! MIDIPacketListAdd (list, storage.size(), packet, 0, n, bytes.data()))
                return "Cannot create CoreMIDI packet";
            if (auto rc = MIDISend (output, destination, list))
                return "CoreMIDI send error " + std::to_string (rc);
            bytes = bytes.subspan (n);
        }
        return {};
    }
};

struct Core final : System
{
    std::string name;
    Callbacks callbacks;
    Client client;

    static void changed (const MIDINotification* note, void* context)
    {
        if (note->messageID != kMIDIMsgObjectAdded && note->messageID != kMIDIMsgObjectRemoved
            && note->messageID != kMIDIMsgPropertyChanged && note->messageID != kMIDIMsgSetupChanged) return;
        auto& cb = static_cast<Core*> (context)->callbacks;
        if (cb.inputsChanged) cb.inputsChanged();
        if (cb.outputsChanged) cb.outputsChanged();
    }

    Core (const std::string& title, Callbacks cb)
        : name (title), callbacks (std::move (cb)), client (name, changed, this) {}

    Ports scan (bool input) const override
    {
        Ports result;
        auto count = input ? MIDIGetNumberOfSources() : MIDIGetNumberOfDestinations();
        for (ItemCount i = 0; i < count; ++i)
        {
            auto endpoint = input ? MIDIGetSource (i) : MIDIGetDestination (i);
            SInt32 offline = 0;
            if (! endpoint || (! MIDIObjectGetIntegerProperty (endpoint, kMIDIPropertyOffline, &offline) && offline))
                continue;
            SInt32 uid = 0;
            if (MIDIObjectGetIntegerProperty (endpoint, kMIDIPropertyUniqueID, &uid)) continue;
            auto label = property (endpoint, kMIDIPropertyName);
            auto display = property (endpoint, kMIDIPropertyDisplayName);
            result.push_back (corePort (endpoint, uid, { display, label,
                                                property (endpoint, kMIDIPropertyModel) }));
        }
        return result;
    }

    std::unique_ptr<Input> listen (Id id, Receive fn) override { return std::make_unique<Listener> (name, id, std::move (fn), callbacks.said); }
    std::unique_ptr<Output> connect (Id id) override { return std::make_unique<Sender> (name, id); }
};

std::unique_ptr<System> start (const std::string& name, MidiSystem::Callbacks cb)
{
    return std::make_unique<Core> (name, std::move (cb));
}
}
}
