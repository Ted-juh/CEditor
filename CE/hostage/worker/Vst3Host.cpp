// Vst3Host.cpp — hosting one VST3 class, ours, on Steinberg's interface headers alone
// (pluginterfaces; nothing from the SDK's hosting helpers). Modus Operandi plan, step 14.
//
// What a host has to do, and this does: open the module and call its entry, read the factory,
// make the component and its edit controller and connect them, choose the buses, prepare and run
// the processor, carry parameter edits both ways (host -> processor and controller; controller ->
// processor; processor -> controller), turn MIDI controllers into parameters through the plug-in's
// own map, keep state as the .vstpreset chunk layout, and give the view a frame, and on Linux a
// run loop (Linux::IRunLoop, MessageLoop underneath).

#include "HostedPlugin.h"
#include "MessageLoop.h"
#include "WorkerCommon.h"

#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/base/ipluginbase.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/vst/ivstattributes.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivsthostapplication.h"
#include "pluginterfaces/vst/ivstmessage.h"
#include "pluginterfaces/vst/ivstmidicontrollers.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "pluginterfaces/vst/ivstunits.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <map>
#include <set>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <variant>

#if defined (__APPLE__)
 #include <CoreFoundation/CoreFoundation.h>
#endif
#if defined (__linux__)
 #include <sys/utsname.h>
#endif

using namespace Steinberg;

namespace conspire::host::worker
{
namespace
{

bool sameIid (const TUID a, const TUID b) noexcept { return std::memcmp (a, b, sizeof (TUID)) == 0; }

/** A class id as the 32 hex digits a .vstpreset and the SDK's printed FUID use. */
std::string classIdHex (const TUID id)
{
    const auto* b = reinterpret_cast<const std::uint8_t*> (id);
   #if COM_COMPATIBLE
    const std::uint32_t l1 = b[0] | (b[1] << 8) | (b[2] << 16) | (static_cast<std::uint32_t> (b[3]) << 24);
    const std::uint32_t l2 = (static_cast<std::uint32_t> (b[5]) << 24) | (b[4] << 16) | (b[7] << 8) | b[6];
   #else
    const std::uint32_t l1 = (static_cast<std::uint32_t> (b[0]) << 24) | (b[1] << 16) | (b[2] << 8) | b[3];
    const std::uint32_t l2 = (static_cast<std::uint32_t> (b[4]) << 24) | (b[5] << 16) | (b[6] << 8) | b[7];
   #endif
    const std::uint32_t l3 = (static_cast<std::uint32_t> (b[8]) << 24) | (b[9] << 16) | (b[10] << 8) | b[11];
    const std::uint32_t l4 = (static_cast<std::uint32_t> (b[12]) << 24) | (b[13] << 16) | (b[14] << 8) | b[15];
    std::string out;
    for (const auto word : { l1, l2, l3, l4 })
        out += hexOf (word, 8);
    for (auto& c : out) c = static_cast<char> (std::toupper (static_cast<unsigned char> (c)));
    return out;
}

/** The catalogue's uniqueId of a class: its four words, folded by 31 (as VendorPresetDiscovery.h
    matches a .vstpreset's class to it). */
std::uint32_t uniqueIdOf (const std::string& hex)
{
    std::uint32_t uid = 0;
    for (int word = 0; word < 4; ++word)
        uid = uid * 31u + static_cast<std::uint32_t> (std::stoul (hex.substr (static_cast<size_t> (word) * 8, 8), nullptr, 16));
    return uid;
}

std::string lowered (std::string text)
{
    for (auto& c : text) c = static_cast<char> (std::tolower (static_cast<unsigned char> (c)));
    return text;
}

// ----------------------------------------------------------------------------------------------
// The host's small objects. Those the host owns for the plug-in's life count no references;
// those a plug-in asks the host to make (a message, an attribute list) count them.

#define HOSTAGE_QUERY(Interface) \
    if (sameIid (requestedId, Interface##_iid)) { *obj = static_cast<Interface*> (this); addRef(); return kResultOk; }

class MemoryStream final : public IBStream
{
public:
    MemoryStream() = default;
    MemoryStream (const std::uint8_t* data, std::size_t size) : bytes (data, data + size) {}

    tresult PLUGIN_API queryInterface (const TUID requestedId, void** obj) override
    {
        HOSTAGE_QUERY (IBStream)
        HOSTAGE_QUERY (FUnknown)
        *obj = nullptr;
        return kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return 1; }
    uint32 PLUGIN_API release() override { return 1; }

    tresult PLUGIN_API read (void* buffer, int32 numBytes, int32* numBytesRead) override
    {
        const auto available = position < static_cast<int64> (bytes.size()) ? static_cast<int64> (bytes.size()) - position : 0;
        const auto count = static_cast<int32> (std::clamp<int64> (numBytes, 0, available));
        if (count > 0) std::memcpy (buffer, bytes.data() + position, static_cast<size_t> (count));
        position += count;
        if (numBytesRead != nullptr) *numBytesRead = count;
        return kResultOk;
    }
    tresult PLUGIN_API write (void* buffer, int32 numBytes, int32* numBytesWritten) override
    {
        if (numBytes < 0) return kInvalidArgument;
        const auto end = position + numBytes;
        if (end > static_cast<int64> (bytes.size())) bytes.resize (static_cast<size_t> (end));
        if (numBytes > 0) std::memcpy (bytes.data() + position, buffer, static_cast<size_t> (numBytes));
        position = end;
        if (numBytesWritten != nullptr) *numBytesWritten = numBytes;
        return kResultOk;
    }
    tresult PLUGIN_API seek (int64 pos, int32 mode, int64* result) override
    {
        int64 next = pos;
        if (mode == kIBSeekCur) next = position + pos;
        else if (mode == kIBSeekEnd) next = static_cast<int64> (bytes.size()) + pos;
        if (next < 0) return kInvalidArgument;
        position = next;
        if (result != nullptr) *result = position;
        return kResultOk;
    }
    tresult PLUGIN_API tell (int64* pos) override
    {
        if (pos == nullptr) return kInvalidArgument;
        *pos = position;
        return kResultOk;
    }

    Bytes bytes;
    int64 position = 0;
};

class AttributeList final : public Vst::IAttributeList
{
public:
    tresult PLUGIN_API queryInterface (const TUID requestedId, void** obj) override
    {
        HOSTAGE_QUERY (Vst::IAttributeList)
        HOSTAGE_QUERY (FUnknown)
        *obj = nullptr;
        return kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return ++references; }
    uint32 PLUGIN_API release() override
    {
        const auto left = --references;
        if (left == 0) delete this;
        return left;
    }

    tresult PLUGIN_API setInt (AttrID id, int64 value) override { if (! id) return kInvalidArgument; values[id] = value; return kResultOk; }
    tresult PLUGIN_API getInt (AttrID id, int64& value) override { return get (id, value); }
    tresult PLUGIN_API setFloat (AttrID id, double value) override { if (! id) return kInvalidArgument; values[id] = value; return kResultOk; }
    tresult PLUGIN_API getFloat (AttrID id, double& value) override { return get (id, value); }
    tresult PLUGIN_API setString (AttrID id, const Vst::TChar* string) override
    {
        if (! id || string == nullptr) return kInvalidArgument;
        std::u16string text;
        for (auto* c = reinterpret_cast<const char16_t*> (string); *c != 0; ++c) text += *c;
        values[id] = text;
        return kResultOk;
    }
    tresult PLUGIN_API getString (AttrID id, Vst::TChar* string, uint32 sizeInBytes) override
    {
        std::u16string text;
        if (get (id, text) != kResultOk || string == nullptr || sizeInBytes < sizeof (char16_t)) return kResultFalse;
        const auto units = std::min<size_t> (text.size(), sizeInBytes / sizeof (char16_t) - 1);
        std::memcpy (string, text.data(), units * sizeof (char16_t));
        string[units] = 0;
        return kResultOk;
    }
    tresult PLUGIN_API setBinary (AttrID id, const void* data, uint32 sizeInBytes) override
    {
        if (! id) return kInvalidArgument;
        const auto* bytes = static_cast<const std::uint8_t*> (data);
        values[id] = Bytes (bytes, bytes + sizeInBytes);
        return kResultOk;
    }
    tresult PLUGIN_API getBinary (AttrID id, const void*& data, uint32& sizeInBytes) override
    {
        const auto found = values.find (id != nullptr ? id : "");
        if (found == values.end() || ! std::holds_alternative<Bytes> (found->second)) return kResultFalse;
        const auto& bytes = std::get<Bytes> (found->second);
        data = bytes.data();
        sizeInBytes = static_cast<uint32> (bytes.size());
        return kResultOk;
    }

private:
    template <typename T>
    tresult get (AttrID id, T& out) const
    {
        const auto found = values.find (id != nullptr ? id : "");
        if (found == values.end() || ! std::holds_alternative<T> (found->second)) return kResultFalse;
        out = std::get<T> (found->second);
        return kResultOk;
    }

    std::atomic<uint32> references { 1 };
    std::map<std::string, std::variant<int64, double, std::u16string, Bytes>> values;
};

class HostMessage final : public Vst::IMessage
{
public:
    tresult PLUGIN_API queryInterface (const TUID requestedId, void** obj) override
    {
        HOSTAGE_QUERY (Vst::IMessage)
        HOSTAGE_QUERY (FUnknown)
        *obj = nullptr;
        return kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return ++references; }
    uint32 PLUGIN_API release() override
    {
        const auto left = --references;
        if (left == 0) delete this;
        return left;
    }
    FIDString PLUGIN_API getMessageID() override { return messageId.c_str(); }
    void PLUGIN_API setMessageID (FIDString id) override { messageId = id != nullptr ? id : ""; }
    Vst::IAttributeList* PLUGIN_API getAttributes() override { return attributes; }

    ~HostMessage() { attributes->release(); }

private:
    std::atomic<uint32> references { 1 };
    std::string messageId;
    AttributeList* attributes = new AttributeList();
};

/** The run loop a Linux plug-in asks its host for: its descriptors and timers, on the worker's
    message thread. Every registration holds a reference to its handler until it is removed. */
class RunLoop
{
public:
    ~RunLoop() { clear(); }

    tresult addHandler (FUnknown* handler, int fd, std::function<void (int)> call)
    {
        if (handler == nullptr) return kInvalidArgument;
        handler->addRef();
        const auto id = MessageLoop::instance().addReader (fd, std::move (call));
        registrations.push_back ({ handler, id, false });
        return kResultOk;
    }

    tresult addTimer (FUnknown* handler, std::uint64_t ms, std::function<void()> call)
    {
        if (handler == nullptr) return kInvalidArgument;
        handler->addRef();
        const auto id = MessageLoop::instance().addTimer (static_cast<int> (std::clamp<std::uint64_t> (ms, 1, 60'000)), std::move (call));
        registrations.push_back ({ handler, id, true });
        return kResultOk;
    }

    tresult remove (FUnknown* handler, bool timers)
    {
        bool found = false;
        for (auto it = registrations.begin(); it != registrations.end();)
            if (it->handler == handler && it->timer == timers)
            {
                if (timers) MessageLoop::instance().removeTimer (it->id);
                else MessageLoop::instance().removeReader (it->id);
                it->handler->release();
                it = registrations.erase (it);
                found = true;
            }
            else ++it;
        return found ? kResultOk : kInvalidArgument;
    }

    void clear()
    {
        for (auto& r : registrations)
        {
            if (r.timer) MessageLoop::instance().removeTimer (r.id);
            else MessageLoop::instance().removeReader (r.id);
            r.handler->release();
        }
        registrations.clear();
    }

private:
    struct Registration { FUnknown* handler; int id; bool timer; };
    std::vector<Registration> registrations;
};

#if defined (__linux__)
 #define HOSTAGE_RUN_LOOP_METHODS \
    tresult PLUGIN_API registerEventHandler (Linux::IEventHandler* handler, Linux::FileDescriptor fd) override \
    { return runLoop().addHandler (handler, fd, [handler] (int ready) { handler->onFDIsSet (ready); }); } \
    tresult PLUGIN_API unregisterEventHandler (Linux::IEventHandler* handler) override \
    { return runLoop().remove (handler, false); } \
    tresult PLUGIN_API registerTimer (Linux::ITimerHandler* handler, Linux::TimerInterval ms) override \
    { return runLoop().addTimer (handler, ms, [handler] { handler->onTimer(); }); } \
    tresult PLUGIN_API unregisterTimer (Linux::ITimerHandler* handler) override \
    { return runLoop().remove (handler, true); }
#endif

RunLoop& runLoop()
{
    static RunLoop loop;
    return loop;
}

class HostApplication final : public Vst::IHostApplication
                           #if defined (__linux__)
                            , public Linux::IRunLoop
                           #endif
{
public:
    tresult PLUGIN_API queryInterface (const TUID requestedId, void** obj) override
    {
        HOSTAGE_QUERY (Vst::IHostApplication)
       #if defined (__linux__)
        HOSTAGE_QUERY (Linux::IRunLoop)
       #endif
        if (sameIid (requestedId, FUnknown_iid)) { *obj = static_cast<Vst::IHostApplication*> (this); return kResultOk; }
        *obj = nullptr;
        return kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return 1; }
    uint32 PLUGIN_API release() override { return 1; }

    tresult PLUGIN_API getName (Vst::String128 name) override
    {
        utf16FromUtf8 ("HoSTage", reinterpret_cast<char16_t*> (name), 128);
        return kResultOk;
    }
    tresult PLUGIN_API createInstance (TUID cid, TUID requestedId, void** obj) override
    {
        if (sameIid (cid, Vst::IMessage_iid) && sameIid (requestedId, Vst::IMessage_iid))
        {
            *obj = static_cast<Vst::IMessage*> (new HostMessage());
            return kResultOk;
        }
        if (sameIid (cid, Vst::IAttributeList_iid) && sameIid (requestedId, Vst::IAttributeList_iid))
        {
            *obj = static_cast<Vst::IAttributeList*> (new AttributeList());
            return kResultOk;
        }
        *obj = nullptr;
        return kResultFalse;
    }
   #if defined (__linux__)
    HOSTAGE_RUN_LOOP_METHODS
   #endif
};

HostApplication& hostContext()
{
    static HostApplication host;
    return host;
}

// ----------------------------------------------------------------------------------------------
// The module.

using GetFactoryProc = IPluginFactory* (PLUGIN_API*)();

class Vst3Module
{
public:
    static std::shared_ptr<Vst3Module> open (const fs::path& path, std::string& error)
    {
        auto module = std::shared_ptr<Vst3Module> (new Vst3Module());
        const auto binary = binaryOf (path);
        if (binary.empty())
        {
            error = "no VST3 binary for this platform in " + utf8OfPath (path);
            return {};
        }
        if (! module->library.open (binary, error))
            return {};
       #if defined (_WIN32)
        using InitProc = bool (*)();
        if (auto init = reinterpret_cast<InitProc> (module->library.symbol ("InitDll")))
            if (! init()) { error = "the VST3 module refused to start (InitDll)"; return {}; }
       #elif defined (__linux__)
        using EntryProc = bool (*)(void*);
        if (auto entry = reinterpret_cast<EntryProc> (module->library.symbol ("ModuleEntry")))
        {
            if (! entry (nullptr)) { error = "the VST3 module refused to start (ModuleEntry)"; return {}; }
            module->entered = true;
        }
       #elif defined (__APPLE__)
        // macOS: the module is a bundle, and its entry is handed that bundle (the SDK's
        // bundleEntry (CFBundleRef), where its resources are found). The binary itself is
        // loaded as on the other systems; the bundle object is only the folder it sits in.
        {
            std::error_code ignored;
            auto folder = fs::is_directory (path, ignored) ? path : binary.parent_path().parent_path().parent_path();
            const auto text = folder.string();
            if (auto url = CFURLCreateFromFileSystemRepresentation (kCFAllocatorDefault, reinterpret_cast<const UInt8*> (text.data()),
                                                                    (CFIndex) text.size(), true))
            {
                module->bundle = CFBundleCreate (kCFAllocatorDefault, url);
                CFRelease (url);
            }
        }
        using EntryProc = bool (*)(CFBundleRef);
        if (auto entry = reinterpret_cast<EntryProc> (module->library.symbol ("bundleEntry")))
        {
            if (module->bundle == nullptr || ! entry (module->bundle))
            { error = "the VST3 module refused to start (bundleEntry)"; return {}; }
            module->entered = true;
        }
       #else
        error = "VST3 hosting is not written for this platform yet";
        return {};
       #endif
        auto getFactory = reinterpret_cast<GetFactoryProc> (module->library.symbol ("GetPluginFactory"));
        module->factory = getFactory != nullptr ? getFactory() : nullptr;
        if (module->factory == nullptr)
        {
            error = "the VST3 module has no plug-in factory";
            return {};
        }
        IPluginFactory3* factory3 = nullptr;
        if (module->factory->queryInterface (IPluginFactory3_iid, reinterpret_cast<void**> (&factory3)) == kResultOk && factory3 != nullptr)
        {
            factory3->setHostContext (static_cast<Vst::IHostApplication*> (&hostContext()));
            factory3->release();
        }
        return module;
    }

    ~Vst3Module()
    {
        if (factory != nullptr) factory->release();
        factory = nullptr;
       #if defined (_WIN32)
        using ExitProc = bool (*)();
        if (auto exit = reinterpret_cast<ExitProc> (library.symbol ("ExitDll"))) exit();
       #elif defined (__linux__)
        using ExitProc = bool (*)();
        if (entered)
            if (auto exit = reinterpret_cast<ExitProc> (library.symbol ("ModuleExit"))) exit();
       #elif defined (__APPLE__)
        using ExitProc = bool (*)();
        if (entered)
            if (auto exit = reinterpret_cast<ExitProc> (library.symbol ("bundleExit"))) exit();
        if (bundle != nullptr) CFRelease (bundle);
        bundle = nullptr;
       #endif
    }

    struct ClassEntry
    {
        TUID cid {};
        std::string name, vendor, version, subCategories;
    };

    std::vector<ClassEntry> audioClasses()
    {
        std::vector<ClassEntry> out;
        PFactoryInfo factoryInfo {};
        factory->getFactoryInfo (&factoryInfo);
        IPluginFactory2* factory2 = nullptr;
        if (factory->queryInterface (IPluginFactory2_iid, reinterpret_cast<void**> (&factory2)) != kResultOk)
            factory2 = nullptr;
        const auto count = factory->countClasses();
        for (int32 i = 0; i < count; ++i)
        {
            PClassInfo info {};
            if (factory->getClassInfo (i, &info) != kResultOk || std::strcmp (info.category, kVstAudioEffectClass) != 0)
                continue;
            ClassEntry entry;
            std::memcpy (entry.cid, info.cid, sizeof (TUID));
            entry.name = text (info.name, sizeof (info.name));
            entry.vendor = text (factoryInfo.vendor, sizeof (factoryInfo.vendor));
            PClassInfo2 info2 {};
            if (factory2 != nullptr && factory2->getClassInfo2 (i, &info2) == kResultOk)
            {
                if (info2.name[0] != 0) entry.name = text (info2.name, sizeof (info2.name));
                if (info2.vendor[0] != 0) entry.vendor = text (info2.vendor, sizeof (info2.vendor));
                entry.version = text (info2.version, sizeof (info2.version));
                entry.subCategories = text (info2.subCategories, sizeof (info2.subCategories));
            }
            out.push_back (std::move (entry));
        }
        if (factory2 != nullptr) factory2->release();
        return out;
    }

    IPluginFactory* factory = nullptr;

private:
    Vst3Module() = default;

    static std::string text (const char* chars, size_t size) { return std::string (chars, strnlen (chars, size)); }

    static fs::path binaryOf (const fs::path& path)
    {
        std::error_code error;
        if (! fs::is_directory (path, error))
            return fs::is_regular_file (path, error) ? path : fs::path();
        const auto stem = path.stem();
       #if defined (_WIN32)
        auto candidate = path / "Contents" / (sizeof (void*) == 8 ? "x86_64-win" : "x86-win") / stem;
        candidate += ".vst3";
       #elif defined (__linux__)
        utsname machine {};
        ::uname (&machine);
        auto candidate = path / "Contents" / (std::string (machine.machine) + "-linux") / stem;
        candidate += ".so";
       #else
        auto candidate = path / "Contents" / "MacOS" / stem;
       #endif
        return fs::is_regular_file (candidate, error) ? candidate : fs::path();
    }

    SharedLibrary library;
    bool entered = false;
   #if defined (__APPLE__)
    CFBundleRef bundle = nullptr;
   #endif
};

// ----------------------------------------------------------------------------------------------
// What process() hands the plug-in: parameter queues and event lists, all made before the first
// block, none allocating after.

class ParamQueue final : public Vst::IParamValueQueue
{
public:
    tresult PLUGIN_API queryInterface (const TUID requestedId, void** obj) override
    {
        HOSTAGE_QUERY (Vst::IParamValueQueue)
        HOSTAGE_QUERY (FUnknown)
        *obj = nullptr;
        return kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return 1; }
    uint32 PLUGIN_API release() override { return 1; }

    Vst::ParamID PLUGIN_API getParameterId() override { return id; }
    int32 PLUGIN_API getPointCount() override { return count; }
    tresult PLUGIN_API getPoint (int32 index, int32& sampleOffset, Vst::ParamValue& value) override
    {
        if (index < 0 || index >= count) return kInvalidArgument;
        sampleOffset = points[static_cast<size_t> (index)].first;
        value = points[static_cast<size_t> (index)].second;
        return kResultOk;
    }
    tresult PLUGIN_API addPoint (int32 sampleOffset, Vst::ParamValue value, int32& index) override
    {
        // In time order; a second point at the same offset replaces the first.
        int32 at = count;
        while (at > 0 && points[static_cast<size_t> (at - 1)].first > sampleOffset) --at;
        if (at > 0 && points[static_cast<size_t> (at - 1)].first == sampleOffset)
        {
            points[static_cast<size_t> (at - 1)].second = value;
            index = at - 1;
            return kResultOk;
        }
        if (count == static_cast<int32> (points.size()))
        {
            if (at == count) { points.back() = { sampleOffset, value }; index = count - 1; return kResultOk; }
            --count;   // drop the last to make room in order
        }
        for (int32 i = count; i > at; --i) points[static_cast<size_t> (i)] = points[static_cast<size_t> (i - 1)];
        points[static_cast<size_t> (at)] = { sampleOffset, value };
        ++count;
        index = at;
        return kResultOk;
    }

    Vst::ParamID id = 0;
    int32 count = 0;
    std::array<std::pair<int32, Vst::ParamValue>, 64> points {};
};

class ParamChanges final : public Vst::IParameterChanges
{
public:
    tresult PLUGIN_API queryInterface (const TUID requestedId, void** obj) override
    {
        HOSTAGE_QUERY (Vst::IParameterChanges)
        HOSTAGE_QUERY (FUnknown)
        *obj = nullptr;
        return kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return 1; }
    uint32 PLUGIN_API release() override { return 1; }

    void reserve (size_t queues) { pool.resize (queues); used = 0; }
    void clear() noexcept { used = 0; }

    int32 PLUGIN_API getParameterCount() override { return used; }
    Vst::IParamValueQueue* PLUGIN_API getParameterData (int32 index) override
    {
        return index >= 0 && index < used ? &pool[static_cast<size_t> (index)] : nullptr;
    }
    Vst::IParamValueQueue* PLUGIN_API addParameterData (const Vst::ParamID& id, int32& index) override
    {
        for (int32 i = 0; i < used; ++i)
            if (pool[static_cast<size_t> (i)].id == id) { index = i; return &pool[static_cast<size_t> (i)]; }
        if (used >= static_cast<int32> (pool.size())) return nullptr;
        auto& queue = pool[static_cast<size_t> (used)];
        queue.id = id;
        queue.count = 0;
        index = used++;
        return &queue;
    }

    void add (Vst::ParamID id, int32 offset, double value) noexcept
    {
        int32 index = 0;
        if (auto* queue = addParameterData (id, index))
            queue->addPoint (offset, value, index);
    }

    std::vector<ParamQueue> pool;
    int32 used = 0;
};

class EventList final : public Vst::IEventList
{
public:
    tresult PLUGIN_API queryInterface (const TUID requestedId, void** obj) override
    {
        HOSTAGE_QUERY (Vst::IEventList)
        HOSTAGE_QUERY (FUnknown)
        *obj = nullptr;
        return kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return 1; }
    uint32 PLUGIN_API release() override { return 1; }

    int32 PLUGIN_API getEventCount() override { return count; }
    tresult PLUGIN_API getEvent (int32 index, Vst::Event& e) override
    {
        if (index < 0 || index >= count) return kInvalidArgument;
        e = events[static_cast<size_t> (index)];
        return kResultOk;
    }
    tresult PLUGIN_API addEvent (Vst::Event& e) override
    {
        if (count >= static_cast<int32> (events.size())) return kResultFalse;
        events[static_cast<size_t> (count++)] = e;
        return kResultOk;
    }

    std::vector<Vst::Event> events = std::vector<Vst::Event> (4096);
    int32 count = 0;
};

// ----------------------------------------------------------------------------------------------
// The state: the .vstpreset chunk layout, which is what the format itself keeps a preset in.
//   "VST3", version (int32 1), class id (32 ASCII hex), offset of the chunk list (int64);
//   the chunks; "List", count (int32), and per chunk: id (4 bytes), offset (int64), size (int64).

void putLE (Bytes& out, std::uint64_t value, int bytes)
{
    for (int i = 0; i < bytes; ++i) out.push_back (static_cast<std::uint8_t> (value >> (8 * i)));
}

std::uint64_t getLE (const std::uint8_t* in, int bytes)
{
    std::uint64_t value = 0;
    for (int i = 0; i < bytes; ++i) value |= static_cast<std::uint64_t> (in[i]) << (8 * i);
    return value;
}

Bytes writePresetChunks (const std::string& classHex, const Bytes& component, const Bytes* controller)
{
    Bytes out;
    out.insert (out.end(), { 'V', 'S', 'T', '3' });
    putLE (out, 1, 4);
    out.insert (out.end(), classHex.begin(), classHex.begin() + 32);
    const auto listOffset = 48 + component.size() + (controller != nullptr ? controller->size() : 0);
    putLE (out, listOffset, 8);
    out.insert (out.end(), component.begin(), component.end());
    if (controller != nullptr) out.insert (out.end(), controller->begin(), controller->end());
    out.insert (out.end(), { 'L', 'i', 's', 't' });
    putLE (out, controller != nullptr ? 2 : 1, 4);
    out.insert (out.end(), { 'C', 'o', 'm', 'p' });
    putLE (out, 48, 8);
    putLE (out, component.size(), 8);
    if (controller != nullptr)
    {
        out.insert (out.end(), { 'C', 'o', 'n', 't' });
        putLE (out, 48 + component.size(), 8);
        putLE (out, controller->size(), 8);
    }
    return out;
}

struct PresetChunks
{
    bool valid = false;
    std::string classHex;
    std::optional<Bytes> component, controller;
};

PresetChunks readPresetChunks (const std::uint8_t* data, size_t size)
{
    PresetChunks result;
    if (size < 48 || std::memcmp (data, "VST3", 4) != 0) return result;
    result.classHex = std::string (reinterpret_cast<const char*> (data + 8), 32);
    const auto listOffset = getLE (data + 40, 8);
    // Compared this way round: an offset near the top of 64 bits would wrap past the test.
    if (listOffset > size - 8 || std::memcmp (data + listOffset, "List", 4) != 0) return result;
    const auto entries = getLE (data + listOffset + 4, 4);
    if (entries > 64 || listOffset + 8 + entries * 20 > size) return result;
    for (std::uint64_t i = 0; i < entries; ++i)
    {
        const auto* entry = data + listOffset + 8 + i * 20;
        const auto offset = getLE (entry + 4, 8), length = getLE (entry + 12, 8);
        if (offset > size || length > size - offset) return result;
        Bytes chunk (data + offset, data + offset + length);
        if (std::memcmp (entry, "Comp", 4) == 0) result.component = std::move (chunk);
        else if (std::memcmp (entry, "Cont", 4) == 0) result.controller = std::move (chunk);
    }
    result.valid = result.component.has_value();
    return result;
}

// ----------------------------------------------------------------------------------------------
// One plug-in.

class Vst3Plugin;

class ComponentHandler final : public Vst::IComponentHandler
{
public:
    explicit ComponentHandler (Vst3Plugin& ownerToUse) : owner (ownerToUse) {}
    tresult PLUGIN_API queryInterface (const TUID requestedId, void** obj) override
    {
        HOSTAGE_QUERY (Vst::IComponentHandler)
        HOSTAGE_QUERY (FUnknown)
        *obj = nullptr;
        return kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return 1; }
    uint32 PLUGIN_API release() override { return 1; }

    tresult PLUGIN_API beginEdit (Vst::ParamID) override;
    tresult PLUGIN_API performEdit (Vst::ParamID id, Vst::ParamValue value) override;
    tresult PLUGIN_API endEdit (Vst::ParamID) override;
    tresult PLUGIN_API restartComponent (int32 flags) override;

private:
    Vst3Plugin& owner;
};

class PlugFrame final : public IPlugFrame
                     #if defined (__linux__)
                      , public Linux::IRunLoop
                     #endif
{
public:
    explicit PlugFrame (std::function<void (int, int)> resizedToUse) : resized (std::move (resizedToUse)) {}

    tresult PLUGIN_API queryInterface (const TUID requestedId, void** obj) override
    {
        HOSTAGE_QUERY (IPlugFrame)
       #if defined (__linux__)
        HOSTAGE_QUERY (Linux::IRunLoop)
       #endif
        if (sameIid (requestedId, FUnknown_iid)) { *obj = static_cast<IPlugFrame*> (this); return kResultOk; }
        *obj = nullptr;
        return kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return 1; }
    uint32 PLUGIN_API release() override { return 1; }

    tresult PLUGIN_API resizeView (IPlugView* view, ViewRect* newSize) override
    {
        if (view == nullptr || newSize == nullptr) return kInvalidArgument;
        const auto width = std::clamp (newSize->getWidth(), 1, 16384);
        const auto height = std::clamp (newSize->getHeight(), 1, 16384);
        if (resized) resized (width, height);
        view->onSize (newSize);
        return kResultTrue;
    }
   #if defined (__linux__)
    HOSTAGE_RUN_LOOP_METHODS
   #endif

private:
    std::function<void (int, int)> resized;
};

class Vst3Editor final : public HostedEditor
{
public:
    Vst3Editor (IPlugView* viewToOwn, std::function<void (int, int)> resized)
        : view (viewToOwn), frame (std::move (resized)) {}

    ~Vst3Editor() override
    {
        if (attached) view->removed();
        view->setFrame (nullptr);
        view->release();
    }

    bool attach (std::uintptr_t parent) override
    {
       #if defined (_WIN32)
        const auto type = kPlatformTypeHWND;
       #elif defined (__APPLE__)
        const auto type = kPlatformTypeNSView;
       #else
        const auto type = kPlatformTypeX11EmbedWindowID;
       #endif
        if (view->isPlatformTypeSupported (type) != kResultTrue)
            return false;
        view->setFrame (&frame);
        attached = view->attached (reinterpret_cast<void*> (parent), type) == kResultOk;
        return attached;
    }

    void size (int& width, int& height) override
    {
        ViewRect rect;
        if (view->getSize (&rect) != kResultOk || rect.getWidth() <= 0 || rect.getHeight() <= 0)
            rect = ViewRect (0, 0, 640, 400);
        width = std::clamp (rect.getWidth(), 1, 16384);
        height = std::clamp (rect.getHeight(), 1, 16384);
    }

    bool resizable() override { return attached && view->canResize() == kResultTrue; }

    bool followFrameSize (int& width, int& height) override
    {
        if (! resizable()) return false;
        // The view may change the size it is offered (a step, an aspect ratio, a smallest size);
        // it is given the one it chose, and the frame takes that too.
        ViewRect rect (0, 0, std::clamp (width, 1, 16384), std::clamp (height, 1, 16384));
        if (view->checkSizeConstraint (&rect) != kResultTrue)
            rect = ViewRect (0, 0, std::clamp (width, 1, 16384), std::clamp (height, 1, 16384));
        if (rect.getWidth() <= 0 || rect.getHeight() <= 0) return false;
        if (view->onSize (&rect) != kResultTrue) return false;
        width = std::clamp (rect.getWidth(), 1, 16384);
        height = std::clamp (rect.getHeight(), 1, 16384);
        return true;
    }

private:
    IPlugView* view;
    PlugFrame frame;
    bool attached = false;
};

/** The buses the plug-in starts with switched on: its main buses and those it marks as on by
    default. The scan counts channels the same way, so the proxy's shared memory always fits. */
struct BusPlan
{
    std::vector<int32> channels;    // per bus
    std::vector<bool> active;
    int totalActive = 0;
};

BusPlan planBuses (Vst::IComponent& component, Vst::BusDirection direction, bool activate)
{
    BusPlan plan;
    const auto count = component.getBusCount (Vst::kAudio, direction);
    for (int32 i = 0; i < count; ++i)
    {
        Vst::BusInfo info {};
        component.getBusInfo (Vst::kAudio, direction, i, info);
        const auto on = (info.flags & Vst::BusInfo::kDefaultActive) != 0 || (i == 0 && info.busType == Vst::kMain);
        plan.channels.push_back (std::max<int32> (0, info.channelCount));
        plan.active.push_back (on);
        if (on) plan.totalActive += std::max<int32> (0, info.channelCount);
        if (activate) component.activateBus (Vst::kAudio, direction, i, on);
    }
    return plan;
}

class Vst3Plugin final : public HostedPlugin
{
public:
    Vst3Plugin (std::shared_ptr<Vst3Module> moduleToUse, const Vst3Module::ClassEntry& entry)
        : module (std::move (moduleToUse)), info (entry), handler (*this)
    {
        classHex = classIdHex (info.cid);
    }

    ~Vst3Plugin() override
    {
        release();
        if (componentPoint != nullptr && controllerPoint != nullptr)
        {
            componentPoint->disconnect (controllerPoint);
            controllerPoint->disconnect (componentPoint);
        }
        if (componentPoint != nullptr) componentPoint->release();
        if (controllerPoint != nullptr) controllerPoint->release();
        if (midiMapping != nullptr) midiMapping->release();
        if (unitInfo != nullptr) unitInfo->release();
        if (controller != nullptr)
        {
            controller->setComponentHandler (nullptr);
            if (separateController) controller->terminate();
            controller->release();
        }
        if (processor != nullptr) processor->release();
        if (component != nullptr)
        {
            component->terminate();
            component->release();
        }
        runLoop().clear();
    }

    bool load (std::string& error)
    {
        if (module->factory->createInstance (info.cid, Vst::IComponent_iid, reinterpret_cast<void**> (&component)) != kResultOk
            || component == nullptr)
        {
            error = "the VST3 factory could not create " + info.name;
            return false;
        }
        if (component->initialize (static_cast<Vst::IHostApplication*> (&hostContext())) != kResultOk)
        {
            component->release();
            component = nullptr;
            error = info.name + " would not initialise";
            return false;
        }
        if (component->queryInterface (Vst::IAudioProcessor_iid, reinterpret_cast<void**> (&processor)) != kResultOk || processor == nullptr)
        {
            error = info.name + " has no audio processor";
            return false;
        }

        if (component->queryInterface (Vst::IEditController_iid, reinterpret_cast<void**> (&controller)) != kResultOk)
            controller = nullptr;
        if (controller == nullptr)
        {
            TUID controllerId {};
            if (component->getControllerClassId (controllerId) == kResultOk
                && module->factory->createInstance (controllerId, Vst::IEditController_iid, reinterpret_cast<void**> (&controller)) == kResultOk
                && controller != nullptr)
            {
                separateController = true;
                if (controller->initialize (static_cast<Vst::IHostApplication*> (&hostContext())) != kResultOk)
                {
                    controller->release();
                    controller = nullptr;
                    separateController = false;
                }
            }
        }

        if (controller != nullptr)
        {
            controller->setComponentHandler (&handler);
            if (separateController
                && component->queryInterface (Vst::IConnectionPoint_iid, reinterpret_cast<void**> (&componentPoint)) == kResultOk
                && controller->queryInterface (Vst::IConnectionPoint_iid, reinterpret_cast<void**> (&controllerPoint)) == kResultOk
                && componentPoint != nullptr && controllerPoint != nullptr)
            {
                componentPoint->connect (controllerPoint);
                controllerPoint->connect (componentPoint);
            }
            MemoryStream state;
            if (component->getState (&state) == kResultOk)
            {
                state.seek (0, IBStream::kIBSeekSet, nullptr);
                controller->setComponentState (&state);
            }
            if (controller->queryInterface (Vst::IUnitInfo_iid, reinterpret_cast<void**> (&unitInfo)) != kResultOk) unitInfo = nullptr;
            if (controller->queryInterface (Vst::IMidiMapping_iid, reinterpret_cast<void**> (&midiMapping)) != kResultOk) midiMapping = nullptr;
        }

        inputBuses = planBuses (*component, Vst::kInput, true);
        outputBuses = planBuses (*component, Vst::kOutput, true);
        eventInputs = component->getBusCount (Vst::kEvent, Vst::kInput);
        eventOutputs = component->getBusCount (Vst::kEvent, Vst::kOutput);
        if (eventInputs > 0) component->activateBus (Vst::kEvent, Vst::kInput, 0, true);
        if (eventOutputs > 0) component->activateBus (Vst::kEvent, Vst::kOutput, 0, true);

        double64 = processor->canProcessSampleSize (Vst::kSample64) == kResultTrue;
        readParameters();
        readPrograms();
        return true;
    }

    std::string name() const override { return info.name; }
    std::string vendor() const override { return info.vendor; }
    std::string format() const override { return "VST3"; }
    int totalInputs() const override { return inputBuses.totalActive; }
    int totalOutputs() const override { return outputBuses.totalActive; }
    bool acceptsMidi() const override { return eventInputs > 0; }
    bool producesMidi() const override { return eventOutputs > 0; }
    bool hasEditor() const override { return controller != nullptr; }
    int latencySamples() const override { return processor != nullptr ? static_cast<int> (processor->getLatencySamples()) : 0; }
    double tailSeconds() const override
    {
        if (processor == nullptr || currentRate <= 0.0) return 0.0;
        const auto tail = processor->getTailSamples();
        return tail == Vst::kInfiniteTail ? 1.0e9 : tail / currentRate;
    }
    bool supportsDouble() const override { return double64; }

    // Programs: the root unit's program list, chosen through its program-change parameter.
    int numPrograms() override { return programParameter >= 0 && ! programNames.empty() ? static_cast<int> (programNames.size()) : 1; }
    int currentProgram() override
    {
        const auto count = numPrograms();
        if (programParameter < 0 || count <= 1) return 0;
        return std::clamp (static_cast<int> (std::lround (getValue (static_cast<size_t> (programParameter)) * (count - 1))), 0, count - 1);
    }
    std::string programName (int index) override
    {
        return index >= 0 && index < static_cast<int> (programNames.size()) ? programNames[static_cast<size_t> (index)] : std::string();
    }
    void setCurrentProgram (int index) override
    {
        const auto count = numPrograms();
        if (programParameter < 0 || count <= 1 || index < 0 || index >= count) return;
        setValueFromHost (static_cast<size_t> (programParameter), static_cast<float> (index) / static_cast<float> (count - 1));
    }
    std::optional<std::string> noteName (int pitch, int) override
    {
        if (unitInfo == nullptr || programListId == Vst::kNoProgramListId) return std::nullopt;
        const auto program = currentProgram();
        if (unitInfo->hasProgramPitchNames (programListId, program) != kResultTrue) return std::nullopt;
        Vst::String128 name {};
        if (unitInfo->getProgramPitchName (programListId, program, static_cast<int16> (pitch), name) != kResultOk) return std::nullopt;
        return utf8FromUtf16 (reinterpret_cast<const char16_t*> (name), 128);
    }

    void setValueFromHost (size_t index, float value) override
    {
        if (index >= parameterIds.size()) return;
        value = std::clamp (value, 0.0f, 1.0f);
        storeValue (index, value);
        if (controller != nullptr) controller->setParamNormalized (parameterIds[index], value);
        const std::scoped_lock lock (pendingLock);
        pendingToProcessor.push_back ({ parameterIds[index], value });
    }

    std::string valueText (size_t index, float value, int maximumLength) override
    {
        if (controller == nullptr || index >= parameterIds.size()) return {};
        Vst::String128 text {};
        if (controller->getParamStringByValue (parameterIds[index], value, text) != kResultOk) return {};
        auto out = utf8FromUtf16 (reinterpret_cast<const char16_t*> (text), 128);
        if (static_cast<int> (out.size()) > maximumLength) out.resize (static_cast<size_t> (std::max (0, maximumLength)));
        return out;
    }

    float valueFromText (size_t index, const std::string& text) override
    {
        if (controller == nullptr || index >= parameterIds.size()) return 0.0f;
        Vst::String128 wide {};
        utf16FromUtf8 (text, reinterpret_cast<char16_t*> (wide), 128);
        Vst::ParamValue value = 0.0;
        if (controller->getParamValueByString (parameterIds[index], wide, value) != kResultOk) return getValue (index);
        return static_cast<float> (std::clamp (value, 0.0, 1.0));
    }

    bool getState (Bytes& out) override
    {
        MemoryStream componentState;
        if (component->getState (&componentState) != kResultOk) return false;
        MemoryStream controllerState;
        const auto hasController = controller != nullptr && controller->getState (&controllerState) == kResultOk;
        out = writePresetChunks (classHex, componentState.bytes, hasController ? &controllerState.bytes : nullptr);
        return true;
    }

    bool setState (const std::uint8_t* data, size_t size) override
    {
        const auto chunks = readPresetChunks (data, size);
        if (! chunks.valid)
            return applyComponentState (Bytes (data, data + size));   // a bare component state
        return applyChunks (chunks);
    }

    bool applyPresetFile (const fs::path& file) override
    {
        std::error_code error;
        const auto size = fs::file_size (file, error);
        if (error || size == 0 || size > 64ull * 1024 * 1024) return false;
        std::ifstream input (file, std::ios::binary);
        Bytes bytes (static_cast<size_t> (size));
        if (! input.read (reinterpret_cast<char*> (bytes.data()), static_cast<std::streamsize> (size))) return false;
        if (lowered (utf8OfPath (file.extension())) != ".vstpreset")
            return applyComponentState (bytes);
        const auto chunks = readPresetChunks (bytes.data(), bytes.size());
        // A preset names the class it is for: one for another class is refused, not forced in.
        if (! chunks.valid || lowered (chunks.classHex) != lowered (classHex)) return false;
        return applyChunks (chunks);
    }

    bool applyComponentState (const Bytes& state) override
    {
        MemoryStream stream (state.data(), state.size());
        if (component->setState (&stream) != kResultOk) return false;
        if (controller != nullptr)
        {
            stream.seek (0, IBStream::kIBSeekSet, nullptr);
            controller->setComponentState (&stream);
        }
        refreshValuesFromController();
        return true;
    }

    bool prepare (double rate, int maxBlock, bool doublePrecision) override
    {
        release();
        currentRate = rate;
        processDouble = doublePrecision && double64;
        maxFrames = std::max (1, maxBlock);
        Vst::ProcessSetup setup {};
        setup.processMode = nonRealtime ? Vst::kOffline : Vst::kRealtime;
        setup.symbolicSampleSize = processDouble ? Vst::kSample64 : Vst::kSample32;
        setup.maxSamplesPerBlock = maxFrames;
        setup.sampleRate = rate;
        if (processor->setupProcessing (setup) != kResultOk)
            return false;

        allocateBuffers();
        inputChanges.reserve (parameterIds.size() + 64);
        outputChanges.reserve (parameterIds.size() + 64);
        if (component->setActive (true) != kResultOk)
            return false;
        active = true;
        processor->setProcessing (true);
        processing = true;
        latencyAtStart = latencySamples();   // what a later kLatencyChanged is held against
        return true;
    }

    void release() override
    {
        if (processing) processor->setProcessing (false);
        if (active) component->setActive (false);
        processing = active = false;
    }

    void reset() override
    {
        if (! active) return;
        processor->setProcessing (false);
        component->setActive (false);
        component->setActive (true);
        processor->setProcessing (true);
    }

    void setNonRealtime (bool offline) override
    {
        if (offline == nonRealtime) return;
        nonRealtime = offline;
        if (active) prepare (currentRate, maxFrames, processDouble);
    }

    void process (ProcessCall& call) override
    {
        const auto frames = std::clamp (call.frames, 0, maxFrames);
        if (! active || frames == 0)
        {
            clearCall (call);
            return;
        }

        // Audio in, bus by bus.
        int row = 0;
        for (size_t bus = 0; bus < inputBufs.size(); ++bus)
            for (int32 c = 0; c < inputBufs[bus].numChannels; ++c)
            {
                const auto useRow = inputBuses.active[bus] && row < call.channels;
                if (processDouble)
                {
                    auto* to = inputBufs[bus].channelBuffers64[c];
                    if (useRow) std::copy_n (call.f64[row], frames, to); else std::fill_n (to, frames, 0.0);
                }
                else
                {
                    auto* to = inputBufs[bus].channelBuffers32[c];
                    if (useRow) std::copy_n (call.f32[row], frames, to); else std::fill_n (to, frames, 0.0f);
                }
                if (inputBuses.active[bus]) ++row;
            }
        for (auto& bus : outputBufs)
            for (int32 c = 0; c < bus.numChannels; ++c)
            {
                if (processDouble) std::fill_n (bus.channelBuffers64[c], frames, 0.0);
                else std::fill_n (bus.channelBuffers32[c], frames, 0.0f);
            }

        // Parameters: edits made in the editor or by the host from the message thread, then this
        // block's host edits at their samples.
        inputChanges.clear();
        if (pendingLock.try_lock())
        {
            for (const auto& [id, value] : pendingToProcessor)
                inputChanges.add (id, 0, value);
            pendingToProcessor.clear();
            pendingLock.unlock();
        }
        for (const auto& change : call.parameters)
            if (change.index < parameterIds.size())
            {
                inputChanges.add (parameterIds[change.index], static_cast<int32> (std::min<std::uint32_t> (change.sampleOffset, static_cast<std::uint32_t> (frames - 1))), change.value);
                storeValue (change.index, change.value);
                controllerDirty[change.index].store (true, std::memory_order_relaxed);
            }

        // MIDI: notes and the rest as events; controllers through the plug-in's own map.
        inputEvents.count = 0;
        if (call.midiIn != nullptr)
            for (const auto event : *call.midiIn)
                addMidiEvent (event, frames);

        Vst::ProcessContext context {};
        context.sampleRate = currentRate;
        context.state = 0;
        const auto& t = call.transport;
        if (t.playing) context.state |= Vst::ProcessContext::kPlaying;
        if (t.recording) context.state |= Vst::ProcessContext::kRecording;
        if (t.looping) context.state |= Vst::ProcessContext::kCycleActive;
        if (t.hasSamplePosition) context.projectTimeSamples = t.samplePosition;
        if (t.hasPpq) { context.projectTimeMusic = t.ppqPosition; context.state |= Vst::ProcessContext::kProjectTimeMusicValid; }
        if (t.hasBpm) { context.tempo = t.bpm; context.state |= Vst::ProcessContext::kTempoValid; }
        context.timeSigNumerator = t.timeSigNumerator;
        context.timeSigDenominator = t.timeSigDenominator;
        if (t.hasTimeSignature) context.state |= Vst::ProcessContext::kTimeSigValid;
        context.continousTimeSamples = continuousSamples;
        context.state |= Vst::ProcessContext::kContTimeValid;

        outputChanges.clear();
        outputEvents.count = 0;
        Vst::ProcessData data;
        data.processMode = nonRealtime ? Vst::kOffline : Vst::kRealtime;
        data.symbolicSampleSize = processDouble ? Vst::kSample64 : Vst::kSample32;
        data.numSamples = frames;
        data.numInputs = static_cast<int32> (inputBufs.size());
        data.numOutputs = static_cast<int32> (outputBufs.size());
        data.inputs = inputBufs.empty() ? nullptr : inputBufs.data();
        data.outputs = outputBufs.empty() ? nullptr : outputBufs.data();
        data.inputParameterChanges = &inputChanges;
        data.outputParameterChanges = &outputChanges;
        data.inputEvents = &inputEvents;
        data.outputEvents = &outputEvents;
        data.processContext = &context;
        processor->process (data);
        continuousSamples += frames;

        // Audio out, bus by bus; rows past the outputs are left silent.
        row = 0;
        for (size_t bus = 0; bus < outputBufs.size(); ++bus)
        {
            if (! outputBuses.active[bus]) continue;
            for (int32 c = 0; c < outputBufs[bus].numChannels && row < call.channels; ++c, ++row)
            {
                if (processDouble) std::copy_n (outputBufs[bus].channelBuffers64[c], frames, call.f64[row]);
                else std::copy_n (outputBufs[bus].channelBuffers32[c], frames, call.f32[row]);
            }
        }
        for (; row < call.channels; ++row)
        {
            if (processDouble) std::fill_n (call.f64[row], call.frames, 0.0);
            else std::fill_n (call.f32[row], call.frames, 0.0f);
        }
        // A block longer than the one prepared for is played as far as that. The rest of each row
        // still held the input: silence it.
        if (frames < call.frames)
            for (row = 0; row < call.channels; ++row)
            {
                if (processDouble) std::fill_n (call.f64[row] + frames, call.frames - frames, 0.0);
                else std::fill_n (call.f32[row] + frames, call.frames - frames, 0.0f);
            }

        // What the processor changed itself: the worker's values, and the controller next turn.
        for (int32 i = 0; i < outputChanges.used; ++i)
        {
            auto& queue = outputChanges.pool[static_cast<size_t> (i)];
            if (queue.count == 0) continue;
            const auto found = indexOfId.find (queue.id);
            if (found == indexOfId.end()) continue;
            storeValue (found->second, static_cast<float> (queue.points[static_cast<size_t> (queue.count - 1)].second));
            controllerDirty[found->second].store (true, std::memory_order_relaxed);
        }

        if (call.midiOut != nullptr)
        {
            call.midiOut->clear();
            for (int32 i = 0; i < outputEvents.count; ++i)
                writeMidiEvent (outputEvents.events[static_cast<size_t> (i)], *call.midiOut);
        }
    }

    void idle() override
    {
        if (controller == nullptr) return;
        for (size_t i = 0; i < controllerDirty.size(); ++i)
            if (controllerDirty[i].exchange (false, std::memory_order_relaxed))
                controller->setParamNormalized (parameterIds[i], getValue (i));
        const auto flags = restartFlags.exchange (0);
        if (flags & (Vst::kParamValuesChanged | Vst::kParamTitlesChanged))
            refreshValuesFromController();
        if (flags & Vst::kLatencyChanged)
        {
            latencyReread = true;
            // Stopped and started for it, unless that was just done and showed nothing: the
            // figure is the one the last start left, and the last restart for a latency left
            // the figure it found, less than latencyAnswerMs ago. That notice is the plug-in
            // answering the restart, not asking for another.
            //
            // Why a plug-in that says kLatencyChanged every time it is activated comes to rest
            // (it was restarted every turn of the loop, for ever, as the CLAP one was): each
            // notice it sends follows an activation, at once. The first restart may change the
            // figure, and the notice after it is then given one more; that second restart finds
            // and leaves the same figure, so the notice after it meets both conditions and is
            // dropped. Nothing activates the plug-in after that, so it sends no more. A plug-in
            // whose figure is another at every activation is not held by this, and should not
            // be: its latency does change. The host takes a figure only once it stands still.
            const bool sameFigure = latencySamples() == latencyAtStart;
            const bool justAnswered = lastLatencyRestartShowedNothing
                                   && std::chrono::steady_clock::now() - lastLatencyRestart
                                          < std::chrono::milliseconds (latencyAnswerMs);
            if (! (sameFigure && justAnswered))
                latencyRestart = true;
        }
    }

    // kLatencyChanged: the plug-in is stopped and started (many take their new latency only
    // then) and the latency is read again, which the worker passes to the host. It was
    // acknowledged and dropped, so a look-ahead switched on after the load was never lined up.
    bool restartWanted() override { return std::exchange (latencyRestart, false) && active; }
    bool restart() override
    {
        const auto before = latencyAtStart;
        const bool started = prepare (currentRate, maxFrames, processDouble);
        // A plug-in that says so again from inside setActive is answering this restart, not
        // asking for another one.
        restartFlags.fetch_and (~static_cast<int32> (Vst::kLatencyChanged));
        lastLatencyRestartShowedNothing = started && latencyAtStart == before;
        lastLatencyRestart = std::chrono::steady_clock::now();
        return started;
    }
    bool latencyMayHaveChanged() override { return std::exchange (latencyReread, false); }

    std::unique_ptr<HostedEditor> createEditor (std::function<void (int, int)> resized) override
    {
        if (controller == nullptr) return {};
        auto* view = controller->createView (Vst::ViewType::kEditor);
        if (view == nullptr) return {};
        return std::make_unique<Vst3Editor> (view, std::move (resized));
    }

    // From the component handler: an edit made in the plug-in's own editor.
    bool gestureFromController (Vst::ParamID id, bool begin)
    {
        const auto found = indexOfId.find (id);
        if (found == indexOfId.end()) return false;
        storeGesture (found->second, begin);
        return true;
    }

    void editFromController (Vst::ParamID id, double value)
    {
        const auto found = indexOfId.find (id);
        if (found != indexOfId.end())
            storeValue (found->second, static_cast<float> (std::clamp (value, 0.0, 1.0)));
        const std::scoped_lock lock (pendingLock);
        pendingToProcessor.push_back ({ id, value });
    }

    void restartRequested (int32 flags) { restartFlags.fetch_or (flags); }

private:
    void readParameters()
    {
        std::vector<HostedParameterInfo> list;
        parameterIds.clear();
        indexOfId.clear();
        if (controller != nullptr)
        {
            // Unit names, for each parameter's group path.
            std::map<Vst::UnitID, std::pair<Vst::UnitID, std::string>> units;
            if (unitInfo != nullptr)
                for (int32 i = 0, n = unitInfo->getUnitCount(); i < n; ++i)
                {
                    Vst::UnitInfo unit {};
                    if (unitInfo->getUnitInfo (i, unit) == kResultOk)
                        units[unit.id] = { unit.parentUnitId, utf8FromUtf16 (reinterpret_cast<const char16_t*> (unit.name), 128) };
                }
            const auto groupOf = [&units] (Vst::UnitID id)
            {
                std::string path;
                for (int depth = 0; depth < 32 && id != Vst::kRootUnitId && id != Vst::kNoParentUnitId; ++depth)
                {
                    const auto found = units.find (id);
                    if (found == units.end()) break;
                    path = path.empty() ? found->second.second : found->second.second + " / " + path;
                    id = found->second.first;
                }
                return path;
            };

            std::set<Vst::ParamID> mapped;
            if (midiMapping != nullptr)
                for (int16 channel = 0; channel < 16; ++channel)
                    for (int32 cc = 0; cc < Vst::kCountCtrlNumber; ++cc)
                    {
                        Vst::ParamID id = 0;
                        if (midiMapping->getMidiControllerAssignment (0, channel, static_cast<Vst::CtrlNumber> (cc), id) == kResultTrue)
                        {
                            controllerMap[static_cast<size_t> (channel)][static_cast<size_t> (cc)] = static_cast<std::int64_t> (id);
                            mapped.insert (id);
                        }
                    }

            for (int32 i = 0, n = controller->getParameterCount(); i < n; ++i)
            {
                Vst::ParameterInfo p {};
                if (controller->getParameterInfo (i, p) != kResultOk) continue;
                HostedParameterInfo item;
                item.id = std::to_string (p.id);
                item.name = utf8FromUtf16 (reinterpret_cast<const char16_t*> (p.title), 128);
                item.label = utf8FromUtf16 (reinterpret_cast<const char16_t*> (p.units), 128);
                item.group = groupOf (p.unitId);
                item.defaultValue = static_cast<float> (std::clamp (p.defaultNormalizedValue, 0.0, 1.0));
                item.discrete = p.stepCount > 0;
                item.steps = p.stepCount > 0 ? p.stepCount + 1 : 0x7fffffff;
                // A read-only one (a meter, a display) is the plug-in's to set, never the host's.
                item.automatable = (p.flags & Vst::ParameterInfo::kCanAutomate) != 0
                                && (p.flags & Vst::ParameterInfo::kIsReadOnly) == 0;
                item.midiController = mapped.count (p.id) != 0;
                item.hidden = (p.flags & Vst::ParameterInfo::kIsHidden) != 0;
                if ((p.flags & Vst::ParameterInfo::kIsProgramChange) != 0)
                {
                    programChangeParameters.push_back ({ static_cast<int> (list.size()), p.unitId });
                    if (programParameter < 0)
                    {
                        programParameter = static_cast<int> (list.size());
                        programUnit = p.unitId;
                    }
                }
                indexOfId[p.id] = list.size();
                parameterIds.push_back (p.id);
                list.push_back (std::move (item));
            }
        }
        setParameterInfo (std::move (list));
        controllerDirty = std::vector<std::atomic<bool>> (parameterIds.size());
        refreshValuesFromController();
    }

    void readPrograms()
    {
        programNames.clear();
        if (unitInfo == nullptr || programParameter < 0) return;
        for (int32 i = 0, n = unitInfo->getUnitCount(); i < n; ++i)
        {
            Vst::UnitInfo unit {};
            if (unitInfo->getUnitInfo (i, unit) == kResultOk && unit.id == programUnit)
                programListId = unit.programListId;
        }
        for (int32 i = 0, n = unitInfo->getProgramListCount(); i < n; ++i)
        {
            Vst::ProgramListInfo list {};
            if (unitInfo->getProgramListInfo (i, list) != kResultOk || list.id != programListId) continue;
            for (int32 program = 0; program < std::min<int32> (list.programCount, 100'000); ++program)
            {
                Vst::String128 name {};
                unitInfo->getProgramName (list.id, program, name);
                programNames.push_back (utf8FromUtf16 (reinterpret_cast<const char16_t*> (name), 128));
            }
        }
        readChannelPrograms();
    }

    /*  Which program parameter a program change on each MIDI channel drives, worked out once at
        the load: the one of the unit the plug-in gives that channel of its first event input
        (a multi-timbral plug-in has a unit and a program list a part). Where the plug-in names
        no unit for the channel, or that unit has no program parameter, the plug-in's only
        program parameter is used; with several and none of them the channel's, the program
        change is ignored. (Every channel drove the first program parameter, so a program change
        for part 3 changed part 1's sound.) */
    void readChannelPrograms()
    {
        const auto countOfUnit = [this] (Vst::UnitID wanted)
        {
            Vst::ProgramListID listId = Vst::kNoProgramListId;
            for (int32 i = 0, n = unitInfo->getUnitCount(); i < n; ++i)
            {
                Vst::UnitInfo unit {};
                if (unitInfo->getUnitInfo (i, unit) == kResultOk && unit.id == wanted)
                    listId = unit.programListId;
            }
            if (listId == Vst::kNoProgramListId) return 0;
            for (int32 i = 0, n = unitInfo->getProgramListCount(); i < n; ++i)
            {
                Vst::ProgramListInfo list {};
                if (unitInfo->getProgramListInfo (i, list) == kResultOk && list.id == listId)
                    return static_cast<int> (std::min<int32> (list.programCount, 100'000));
            }
            return 0;
        };
        for (int16 channel = 0; channel < 16; ++channel)
        {
            auto& target = channelPrograms[static_cast<size_t> (channel)];
            target = {};
            Vst::UnitID unit = Vst::kNoParentUnitId;
            if (unitInfo != nullptr && eventInputs > 0
                && unitInfo->getUnitByBus (Vst::kEvent, Vst::kInput, 0, channel, unit) == kResultOk)
                for (const auto& [parameter, parameterUnit] : programChangeParameters)
                    if (parameterUnit == unit)
                    {
                        // The first one's count is the list already read; it is what
                        // setCurrentProgram divides by.
                        target = { parameter, parameter == programParameter ? static_cast<int> (programNames.size())
                                                                            : countOfUnit (unit) };
                        break;
                    }
            if (target.parameter < 0 && programChangeParameters.size() == 1)
                target = { programParameter, static_cast<int> (programNames.size()) };
        }
    }

    void refreshValuesFromController()
    {
        if (controller == nullptr) return;
        for (size_t i = 0; i < parameterIds.size(); ++i)
            storeValue (i, static_cast<float> (std::clamp (controller->getParamNormalized (parameterIds[i]), 0.0, 1.0)));
    }

    bool applyChunks (const PresetChunks& chunks)
    {
        MemoryStream componentState (chunks.component->data(), chunks.component->size());
        if (component->setState (&componentState) != kResultOk) return false;
        if (controller != nullptr)
        {
            componentState.seek (0, IBStream::kIBSeekSet, nullptr);
            controller->setComponentState (&componentState);
            if (chunks.controller)
            {
                MemoryStream controllerState (chunks.controller->data(), chunks.controller->size());
                controller->setState (&controllerState);
            }
        }
        refreshValuesFromController();
        return true;
    }

    void allocateBuffers()
    {
        const auto make = [this] (std::vector<Vst::AudioBusBuffers>& buses, const BusPlan& plan,
                                  std::vector<std::vector<float>>& f, std::vector<std::vector<double>>& d,
                                  std::vector<void*>& pointers)
        {
            buses.assign (plan.channels.size(), Vst::AudioBusBuffers());
            size_t total = 0;
            for (const auto c : plan.channels) total += static_cast<size_t> (c);
            f.assign (processDouble ? 0 : total, std::vector<float> (static_cast<size_t> (maxFrames)));
            d.assign (processDouble ? total : 0, std::vector<double> (static_cast<size_t> (maxFrames)));
            pointers.assign (total, nullptr);
            for (size_t i = 0; i < total; ++i)
                pointers[i] = processDouble ? static_cast<void*> (d[i].data()) : static_cast<void*> (f[i].data());
            size_t at = 0;
            for (size_t bus = 0; bus < buses.size(); ++bus)
            {
                buses[bus].numChannels = plan.channels[bus];
                buses[bus].silenceFlags = 0;
                buses[bus].channelBuffers32 = reinterpret_cast<Vst::Sample32**> (pointers.data() + at);
                at += static_cast<size_t> (plan.channels[bus]);
            }
        };
        make (inputBufs, inputBuses, inputF, inputD, inputPointers);
        make (outputBufs, outputBuses, outputF, outputD, outputPointers);
    }

    void clearCall (ProcessCall& call)
    {
        for (int row = 0; row < call.channels; ++row)
        {
            if (call.f64 != nullptr) std::fill_n (call.f64[row], call.frames, 0.0);
            if (call.f32 != nullptr) std::fill_n (call.f32[row], call.frames, 0.0f);
        }
        if (call.midiOut != nullptr) call.midiOut->clear();
    }

    void addMidiEvent (const cr::MidiEvent& m, int frames)
    {
        const auto offset = std::clamp (m.time, 0, frames - 1);
        const auto kind = m.kind();
        const auto channel = m.size > 0 ? (m.data[0] & 0x0f) : 0;
        Vst::Event e {};
        e.busIndex = 0;
        e.sampleOffset = offset;
        if (m.isNoteOn())
        {
            e.type = Vst::Event::kNoteOnEvent;
            e.noteOn = { static_cast<int16> (channel), static_cast<int16> (m.note()), 0.0f, m.velocity() / 127.0f, 0, -1 };
        }
        else if (m.isNoteOff())
        {
            e.type = Vst::Event::kNoteOffEvent;
            e.noteOff = { static_cast<int16> (channel), static_cast<int16> (m.note()), m.velocity() / 127.0f, -1, 0.0f };
        }
        else if (m.isPolyPressure())
        {
            e.type = Vst::Event::kPolyPressureEvent;
            e.polyPressure = { static_cast<int16> (channel), static_cast<int16> (m.note()), m.byte2() / 127.0f, -1 };
        }
        else if (m.size > 0 && m.data[0] == 0xf0)
        {
            e.type = Vst::Event::kDataEvent;
            e.data = { static_cast<uint32> (m.size), Vst::DataEvent::kMidiSysEx, m.data };
        }
        else if (kind == 0xb0 || kind == 0xe0 || kind == 0xd0)
        {
            const auto cc = kind == 0xb0 ? m.byte1() : kind == 0xe0 ? static_cast<int> (Vst::kPitchBend) : static_cast<int> (Vst::kAfterTouch);
            const auto id = controllerMap[static_cast<size_t> (channel)][static_cast<size_t> (cc)];
            if (id < 0) return;
            const double value = kind == 0xe0 ? ((m.byte2() << 7) | m.byte1()) / 16383.0
                               : kind == 0xd0 ? m.byte1() / 127.0
                                              : m.byte2() / 127.0;
            inputChanges.add (static_cast<Vst::ParamID> (id), offset, value);
            const auto found = indexOfId.find (static_cast<Vst::ParamID> (id));
            if (found != indexOfId.end())
            {
                storeValue (found->second, static_cast<float> (value));
                controllerDirty[found->second].store (true, std::memory_order_relaxed);
            }
            return;
        }
        else if (kind == 0xc0)
        {
            // A program change picks from the program list, through the list's own parameter,
            // as setCurrentProgram does. (It was dropped.) The list is read once, at the load,
            // and so is which list is the channel's (readChannelPrograms).
            const auto& target = channelPrograms[static_cast<size_t> (channel)];
            const auto count = target.count;
            const auto program = static_cast<int> (m.byte1());
            if (target.parameter < 0 || count <= 1 || program >= count) return;
            const auto index = static_cast<size_t> (target.parameter);
            const double value = static_cast<double> (program) / static_cast<double> (count - 1);
            inputChanges.add (parameterIds[index], offset, value);
            storeValue (index, static_cast<float> (value));
            controllerDirty[index].store (true, std::memory_order_relaxed);
            return;
        }
        else
            return;
        inputEvents.addEvent (e);
    }

    static void writeMidiEvent (const Vst::Event& e, cr::MidiEvents& out)
    {
        const auto time = std::max (0, static_cast<int> (e.sampleOffset));
        const auto byte = [] (double v) { return static_cast<std::uint8_t> (std::clamp (static_cast<int> (std::lround (v * 127.0)), 0, 127)); };
        switch (e.type)
        {
            case Vst::Event::kNoteOnEvent:
                out.add (time, static_cast<std::uint8_t> (0x90 | (e.noteOn.channel & 15)), static_cast<std::uint8_t> (e.noteOn.pitch & 127),
                         std::max<std::uint8_t> (1, byte (e.noteOn.velocity)));
                break;
            case Vst::Event::kNoteOffEvent:
                out.add (time, static_cast<std::uint8_t> (0x80 | (e.noteOff.channel & 15)), static_cast<std::uint8_t> (e.noteOff.pitch & 127), byte (e.noteOff.velocity));
                break;
            case Vst::Event::kPolyPressureEvent:
                out.add (time, static_cast<std::uint8_t> (0xa0 | (e.polyPressure.channel & 15)), static_cast<std::uint8_t> (e.polyPressure.pitch & 127), byte (e.polyPressure.pressure));
                break;
            case Vst::Event::kDataEvent:
                if (e.data.type == Vst::DataEvent::kMidiSysEx && e.data.bytes != nullptr && e.data.size <= 65536)
                    out.add (time, e.data.bytes, static_cast<int> (e.data.size));
                break;
            case Vst::Event::kLegacyMIDICCOutEvent:
            {
                const auto& cc = e.midiCCOut;
                const auto status = static_cast<std::uint8_t> (cc.channel & 15);
                if (cc.controlNumber < 128)
                    out.add (time, static_cast<std::uint8_t> (0xb0 | status), static_cast<std::uint8_t> (cc.controlNumber), static_cast<std::uint8_t> (cc.value & 127));
                else if (cc.controlNumber == Vst::kPitchBend)
                    out.add (time, static_cast<std::uint8_t> (0xe0 | status), static_cast<std::uint8_t> (cc.value & 127), static_cast<std::uint8_t> (cc.value2 & 127));
                else if (cc.controlNumber == Vst::kAfterTouch)
                    out.add (time, static_cast<std::uint8_t> (0xd0 | status), static_cast<std::uint8_t> (cc.value & 127), 0);
                else if (cc.controlNumber == Vst::kCtrlProgramChange)
                    out.add (time, static_cast<std::uint8_t> (0xc0 | status), static_cast<std::uint8_t> (cc.value & 127), 0);
                else if (cc.controlNumber == Vst::kCtrlPolyPressure)
                    out.add (time, static_cast<std::uint8_t> (0xa0 | status), static_cast<std::uint8_t> (cc.value & 127), static_cast<std::uint8_t> (cc.value2 & 127));
                break;
            }
            default:
                break;
        }
    }

    std::shared_ptr<Vst3Module> module;
    Vst3Module::ClassEntry info;
    std::string classHex;
    ComponentHandler handler;
    Vst::IComponent* component = nullptr;
    Vst::IAudioProcessor* processor = nullptr;
    Vst::IEditController* controller = nullptr;
    Vst::IConnectionPoint* componentPoint = nullptr;
    Vst::IConnectionPoint* controllerPoint = nullptr;
    Vst::IUnitInfo* unitInfo = nullptr;
    Vst::IMidiMapping* midiMapping = nullptr;
    bool separateController = false;
    bool double64 = false;
    bool active = false, processing = false, nonRealtime = false;
    int maxFrames = 512;
    std::int64_t continuousSamples = 0;
    BusPlan inputBuses, outputBuses;
    int32 eventInputs = 0, eventOutputs = 0;

    std::vector<Vst::ParamID> parameterIds;
    std::unordered_map<Vst::ParamID, size_t> indexOfId;
    std::vector<std::atomic<bool>> controllerDirty;
    std::array<std::array<std::int64_t, Vst::kCountCtrlNumber>, 16> controllerMap = []
    {
        std::array<std::array<std::int64_t, Vst::kCountCtrlNumber>, 16> map {};
        for (auto& channel : map) channel.fill (-1);
        return map;
    }();
    std::mutex pendingLock;
    std::vector<std::pair<Vst::ParamID, double>> pendingToProcessor;
    std::atomic<int32> restartFlags { 0 };
    bool latencyRestart = false, latencyReread = false;   // message thread only
    // Message thread only: the latency read as the plug-in was last started, whether the last
    // restart for a latency left that figure as it was, and when that restart ended. A notice
    // counts as its answer for two seconds; a real change later than that is restarted for.
    static constexpr int latencyAnswerMs = 2000;
    int latencyAtStart = 0;
    bool lastLatencyRestartShowedNothing = false;
    std::chrono::steady_clock::time_point lastLatencyRestart {};

    int programParameter = -1;
    Vst::UnitID programUnit = Vst::kRootUnitId;
    Vst::ProgramListID programListId = Vst::kNoProgramListId;
    std::vector<std::string> programNames;
    // Every program parameter with its unit, and for each MIDI channel the one a program change
    // drives with the number of programs in its list (parameter -1: none, the change is ignored).
    struct ChannelProgram { int parameter = -1; int count = 0; };
    std::vector<std::pair<int, Vst::UnitID>> programChangeParameters;
    std::array<ChannelProgram, 16> channelPrograms {};

    std::vector<Vst::AudioBusBuffers> inputBufs, outputBufs;
    std::vector<std::vector<float>> inputF, outputF;
    std::vector<std::vector<double>> inputD, outputD;
    std::vector<void*> inputPointers, outputPointers;
    ParamChanges inputChanges, outputChanges;
    EventList inputEvents, outputEvents;
};

tresult PLUGIN_API ComponentHandler::beginEdit (Vst::ParamID id)
{
    return owner.gestureFromController (id, true) ? kResultOk : kResultFalse;
}

tresult PLUGIN_API ComponentHandler::endEdit (Vst::ParamID id)
{
    return owner.gestureFromController (id, false) ? kResultOk : kResultFalse;
}

tresult PLUGIN_API ComponentHandler::performEdit (Vst::ParamID id, Vst::ParamValue value)
{
    owner.editFromController (id, value);
    return kResultOk;
}

tresult PLUGIN_API ComponentHandler::restartComponent (int32 flags)
{
    owner.restartRequested (flags);
    return kResultOk;
}

} // namespace

std::unique_ptr<HostedPlugin> loadVst3 (const fs::path& path, const std::string& classId,
                                        std::uint32_t uniqueId, const std::string& name, std::string& error)
{
    const auto module = Vst3Module::open (path, error);
    if (module == nullptr) return {};
    const auto classes = module->audioClasses();
    const Vst3Module::ClassEntry* chosen = nullptr;
    for (const auto& entry : classes)
        if (! classId.empty() && lowered (classIdHex (entry.cid)) == lowered (classId)) { chosen = &entry; break; }
    if (chosen == nullptr && uniqueId != 0)
        for (const auto& entry : classes)
            if (uniqueIdOf (classIdHex (entry.cid)) == uniqueId) { chosen = &entry; break; }
    if (chosen == nullptr)
        for (const auto& entry : classes)
            if (entry.name == name) { chosen = &entry; break; }
    if (chosen == nullptr && classes.size() == 1 && classId.empty() && uniqueId == 0)
        chosen = &classes.front();
    if (chosen == nullptr)
    {
        error = "the VST3 module has no class " + (name.empty() ? classId : name);
        return {};
    }
    auto plugin = std::make_unique<Vst3Plugin> (module, *chosen);
    if (! plugin->load (error)) return {};
    return plugin;
}

std::vector<ScannedClass> scanVst3Module (const fs::path& path, std::string& error)
{
    std::vector<ScannedClass> found;
    const auto module = Vst3Module::open (path, error);
    if (module == nullptr) return found;
    for (const auto& entry : module->audioClasses())
    {
        ScannedClass item;
        item.format = "VST3";
        item.name = entry.name;
        item.vendor = entry.vendor;
        item.version = entry.version;
        item.category = entry.subCategories;
        item.file = utf8OfPath (path);
        item.classId = classIdHex (entry.cid);
        item.uniqueId = uniqueIdOf (item.classId);
        item.isInstrument = entry.subCategories.find ("Instrument") != std::string::npos;

        // The channel counts are the component's, counted as the live worker will switch its
        // buses on (planBuses), so the proxy's shared memory always fits what it then gets.
        Vst::IComponent* component = nullptr;
        if (module->factory->createInstance (entry.cid, Vst::IComponent_iid, reinterpret_cast<void**> (&component)) == kResultOk
            && component != nullptr)
        {
            if (component->initialize (static_cast<Vst::IHostApplication*> (&hostContext())) == kResultOk)
            {
                item.numInputs = planBuses (*component, Vst::kInput, false).totalActive;
                item.numOutputs = planBuses (*component, Vst::kOutput, false).totalActive;
                component->terminate();
            }
            component->release();
        }
        found.push_back (std::move (item));
    }
    runLoop().clear();
    return found;
}

} // namespace conspire::host::worker
