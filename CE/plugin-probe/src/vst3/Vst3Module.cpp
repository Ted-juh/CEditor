// The module: the factory a VST3 host asks for, the entry points of each platform, and the class
// ID derived from the CLAP plug-in id.
#include "Vst3.h"
#include <pluginterfaces/vst/vsttypes.h>
#include <array>
#include <cstdio>
#ifdef _WIN32
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #define VST3_EXPORT extern "C" __declspec (dllexport)
#else
 #include <dlfcn.h>
 #define VST3_EXPORT extern "C" __attribute__ ((visibility ("default")))
#endif
#ifdef __APPLE__
 #include <CoreFoundation/CoreFoundation.h>
#endif

namespace vst3
{
void copy (char16* target, size_t capacity, std::string_view text)
{
    size_t n = 0;
    for (size_t i = 0; i < text.size() && n + 1 < capacity;)
    {
        auto c = static_cast<unsigned char> (text[i]);
        uint32_t code = 0xfffd;
        size_t length = 1;
        if (c < 0x80) code = c;
        else if ((c >> 5) == 6) { code = c & 0x1f; length = 2; }
        else if ((c >> 4) == 14) { code = c & 0x0f; length = 3; }
        else if ((c >> 3) == 30) { code = c & 0x07; length = 4; }
        if (i + length > text.size()) { code = 0xfffd; length = 1; }
        else
            for (size_t k = 1; k < length; ++k)
            {
                auto next = static_cast<unsigned char> (text[i + k]);
                if ((next >> 6) != 2) { code = 0xfffd; length = k; break; }
                code = (code << 6) | (next & 0x3f);
            }
        i += length;
        if (code >= 0x10000)
        {
            if (n + 2 >= capacity) break;
            code -= 0x10000;
            target[n++] = char16 (0xd800 + (code >> 10));
            target[n++] = char16 (0xdc00 + (code & 0x3ff));
        }
        else target[n++] = char16 (code);
    }
    if (capacity) target[n] = 0;
}

std::string utf8 (const char16* text)
{
    std::string result;
    for (; text && *text; ++text)
    {
        uint32_t code = uint16_t (*text);
        if (code >= 0xd800 && code < 0xdc00 && text[1] >= 0xdc00 && text[1] < 0xe000)
            code = 0x10000 + ((code - 0xd800) << 10) + (uint16_t (*++text) - 0xdc00);
        if (code < 0x80) result += char (code);
        else if (code < 0x800) { result += char (0xc0 | code >> 6); result += char (0x80 | (code & 0x3f)); }
        else if (code < 0x10000)
        {
            result += char (0xe0 | code >> 12);
            result += char (0x80 | ((code >> 6) & 0x3f));
            result += char (0x80 | (code & 0x3f));
        }
        else
        {
            result += char (0xf0 | code >> 18);
            result += char (0x80 | ((code >> 12) & 0x3f));
            result += char (0x80 | ((code >> 6) & 0x3f));
            result += char (0x80 | (code & 0x3f));
        }
    }
    return result;
}

namespace
{
// SHA-1 (FIPS 180-4), only for the class ID.
std::array<uint8_t, 20> sha1 (const std::vector<uint8_t>& message)
{
    uint32_t h[5] = { 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0 };
    auto data = message;
    const uint64_t bits = uint64_t (message.size()) * 8;
    data.push_back (0x80);
    while (data.size() % 64 != 56) data.push_back (0);
    for (int i = 7; i >= 0; --i) data.push_back (uint8_t (bits >> (i * 8)));
    auto rotate = [] (uint32_t x, int n) { return (x << n) | (x >> (32 - n)); };
    for (size_t chunk = 0; chunk < data.size(); chunk += 64)
    {
        uint32_t w[80];
        for (int i = 0; i < 16; ++i)
            w[i] = uint32_t (data[chunk + 4 * i]) << 24 | uint32_t (data[chunk + 4 * i + 1]) << 16
                 | uint32_t (data[chunk + 4 * i + 2]) << 8 | data[chunk + 4 * i + 3];
        for (int i = 16; i < 80; ++i) w[i] = rotate (w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; ++i)
        {
            uint32_t f, k;
            if (i < 20) { f = (b & c) | (~b & d); k = 0x5a827999; }
            else if (i < 40) { f = b ^ c ^ d; k = 0x6ed9eba1; }
            else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8f1bbcdc; }
            else { f = b ^ c ^ d; k = 0xca62c1d6; }
            auto t = rotate (a, 5) + f + e + k + w[i];
            e = d; d = c; c = rotate (b, 30); b = a; a = t;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }
    std::array<uint8_t, 20> digest;
    for (int i = 0; i < 20; ++i) digest[i] = uint8_t (h[i / 4] >> (24 - 8 * (i % 4)));
    return digest;
}
}

void classId (const char* clapId, TUID out)
{
    // Our namespace for CONspire's VST3 class IDs; never change it, or every saved project loses
    // its plug-ins.
    static constexpr uint8_t space[16] = { 0x5c, 0x0e, 0x91, 0x3a, 0x27, 0xd4, 0x4b, 0x61,
                                           0x9f, 0x83, 0x1e, 0x6a, 0xc2, 0x50, 0x7b, 0x18 };
    std::vector<uint8_t> name (space, space + 16);
    name.insert (name.end(), clapId, clapId + std::strlen (clapId));
    auto digest = sha1 (name);
    digest[6] = uint8_t ((digest[6] & 0x0f) | 0x50); // version 5
    digest[8] = uint8_t ((digest[8] & 0x3f) | 0x80); // RFC 4122 variant
    auto word = [&] (int i) { return uint32 (digest[i]) << 24 | uint32 (digest[i + 1]) << 16 | uint32 (digest[i + 2]) << 8 | digest[i + 3]; };
    const uint32 l1 = word (0), l2 = word (4), l3 = word (8), l4 = word (12);
    const TUID id = INLINE_UID (l1, l2, l3, l4);
    std::memcpy (out, id, sizeof (TUID));
}

namespace
{
const clap_plugin_factory_t* clapFactory()
{
    return static_cast<const clap_plugin_factory_t*> (clap_entry.get_factory (CLAP_PLUGIN_FACTORY_ID));
}

std::string modulePath()
{
    static int anchor;
#ifdef _WIN32
    HMODULE module {};
    wchar_t path[32768];
    if (!GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                             reinterpret_cast<LPCWSTR> (&anchor), &module)) return {};
    auto n = GetModuleFileNameW (module, path, 32768);
    if (!n || n >= 32768) return {};
    auto bytes = WideCharToMultiByte (CP_UTF8, 0, path, int (n), nullptr, 0, nullptr, nullptr);
    std::string result (size_t (bytes), '\0');
    WideCharToMultiByte (CP_UTF8, 0, path, int (n), result.data(), bytes, nullptr, nullptr);
    return result;
#else
    Dl_info info {};
    return dladdr (&anchor, &info) && info.dli_fname ? info.dli_fname : "";
#endif
}

// CLAP's entry is initialised once, by the first entry point the host calls, and closed by the
// platform's exit. The host calls these on its main thread.
bool entered = false;
bool enter()
{
    if (!entered) entered = clap_entry.init (modulePath().c_str());
    return entered;
}

void leave()
{
    if (entered) clap_entry.deinit();
    entered = false;
}

std::string subCategories (const clap_plugin_descriptor_t& d)
{
    // CLAP's features in VST3's words; the main kind first.
    static const std::pair<const char*, const char*> names[] = {
        { CLAP_PLUGIN_FEATURE_INSTRUMENT, "Instrument" }, { CLAP_PLUGIN_FEATURE_AUDIO_EFFECT, "Fx" },
        { CLAP_PLUGIN_FEATURE_NOTE_EFFECT, "Fx|Event" }, { CLAP_PLUGIN_FEATURE_ANALYZER, "Analyzer" },
        { CLAP_PLUGIN_FEATURE_SYNTHESIZER, "Synth" }, { CLAP_PLUGIN_FEATURE_SAMPLER, "Sampler" },
        { CLAP_PLUGIN_FEATURE_DRUM, "Drum" }, { CLAP_PLUGIN_FEATURE_FILTER, "Filter" },
        { CLAP_PLUGIN_FEATURE_DELAY, "Delay" }, { CLAP_PLUGIN_FEATURE_REVERB, "Reverb" },
        { CLAP_PLUGIN_FEATURE_DISTORTION, "Distortion" }, { CLAP_PLUGIN_FEATURE_EQUALIZER, "EQ" },
        { CLAP_PLUGIN_FEATURE_COMPRESSOR, "Dynamics" }, { CLAP_PLUGIN_FEATURE_PITCH_SHIFTER, "Pitch Shift" },
        { CLAP_PLUGIN_FEATURE_UTILITY, "Tools" }, { CLAP_PLUGIN_FEATURE_MONO, "Mono" },
        { CLAP_PLUGIN_FEATURE_STEREO, "Stereo" }, { CLAP_PLUGIN_FEATURE_SURROUND, "Surround" },
    };
    std::string result;
    for (auto& [feature, name] : names)
        for (auto* f = d.features; f && *f; ++f)
            if (!std::strcmp (*f, feature) && result.find (name) == std::string::npos)
            {
                if (!result.empty()) result += '|';
                result += name;
            }
    return result.empty() ? "Fx" : result;
}

template<size_t N> void ascii (char8 (&target)[N], const char* text)
{
    std::snprintf (target, N, "%s", text ? text : "");
}

class Factory final : public IPluginFactory3
{
public:
    tresult PLUGIN_API queryInterface (const TUID wanted, void** obj) override
    {
        if (same (wanted, FUnknown_iid) || same (wanted, IPluginFactory_iid) || same (wanted, IPluginFactory2_iid)
            || same (wanted, IPluginFactory3_iid))
        {
            *obj = static_cast<IPluginFactory3*> (this);
            addRef();
            return kResultOk;
        }
        *obj = nullptr;
        return kNoInterface;
    }
    // One factory for the module's lifetime; hosts' references only count.
    uint32 PLUGIN_API addRef() override { return ++refs; }
    uint32 PLUGIN_API release() override { return --refs; }

    tresult PLUGIN_API getFactoryInfo (PFactoryInfo* info) override
    {
        auto* d = descriptor (0);
        if (!info || !d) return kInvalidArgument;
        *info = {};
        ascii (info->vendor, d->vendor);
        ascii (info->url, d->url);
        info->flags = PFactoryInfo::kUnicode;
        return kResultOk;
    }

    int32 PLUGIN_API countClasses() override
    {
        auto* f = clapFactory();
        return f ? int32 (f->get_plugin_count (f)) : 0;
    }

    tresult PLUGIN_API getClassInfo (int32 index, PClassInfo* info) override
    {
        auto* d = descriptor (index);
        if (!info || !d) return kInvalidArgument;
        *info = {};
        classId (d->id, info->cid);
        info->cardinality = PClassInfo::kManyInstances;
        ascii (info->category, kVstAudioEffectClass);
        ascii (info->name, d->name);
        return kResultOk;
    }

    tresult PLUGIN_API getClassInfo2 (int32 index, PClassInfo2* info) override
    {
        auto* d = descriptor (index);
        if (!info || !d) return kInvalidArgument;
        *info = {};
        classId (d->id, info->cid);
        info->cardinality = PClassInfo::kManyInstances;
        ascii (info->category, kVstAudioEffectClass);
        ascii (info->name, d->name);
        ascii (info->subCategories, subCategories (*d).c_str());
        ascii (info->vendor, d->vendor);
        ascii (info->version, d->version);
        ascii (info->sdkVersion, kVstVersionString);
        return kResultOk;
    }

    tresult PLUGIN_API getClassInfoUnicode (int32 index, PClassInfoW* info) override
    {
        auto* d = descriptor (index);
        if (!info || !d) return kInvalidArgument;
        *info = {};
        classId (d->id, info->cid);
        info->cardinality = PClassInfo::kManyInstances;
        ascii (info->category, kVstAudioEffectClass);
        copy (info->name, d->name ? d->name : "");
        ascii (info->subCategories, subCategories (*d).c_str());
        copy (info->vendor, d->vendor ? d->vendor : "");
        copy (info->version, d->version ? d->version : "");
        copy (info->sdkVersion, kVstVersionString);
        return kResultOk;
    }

    tresult PLUGIN_API setHostContext (FUnknown*) override { return kResultOk; }

    tresult PLUGIN_API createInstance (FIDString cid, FIDString wanted, void** obj) override
    {
        if (!cid || !wanted || !obj) return kInvalidArgument;
        *obj = nullptr;
        for (int32 i = 0; i < countClasses(); ++i)
        {
            auto* d = descriptor (i);
            TUID id;
            classId (d->id, id);
            if (!same (id, cid)) continue;
            Plugin* instance = nullptr;
            try { instance = new Plugin (*d); }
            catch (...) { return kOutOfMemory; }
            auto result = instance->queryInterface (wanted, obj);
            instance->release();
            return result;
        }
        return kInvalidArgument;
    }

private:
    const clap_plugin_descriptor_t* descriptor (int32 index)
    {
        auto* f = clapFactory();
        return f && index >= 0 && uint32_t (index) < f->get_plugin_count (f) ? f->get_plugin_descriptor (f, uint32_t (index)) : nullptr;
    }
    std::atomic<uint32> refs { 1 };
};

Factory factory;
}
}

VST3_EXPORT Steinberg::IPluginFactory* PLUGIN_API GetPluginFactory()
{
    // A host that skips the platform entry point still gets an initialised CLAP entry.
    if (!vst3::enter()) return nullptr;
    vst3::factory.addRef();
    return &vst3::factory;
}

#ifdef _WIN32
VST3_EXPORT bool InitDll() { return vst3::enter(); }
VST3_EXPORT bool ExitDll() { vst3::leave(); return true; }
#elif defined(__APPLE__)
VST3_EXPORT bool bundleEntry (CFBundleRef) { return vst3::enter(); }
VST3_EXPORT bool bundleExit() { vst3::leave(); return true; }
#else
VST3_EXPORT bool ModuleEntry (void*) { return vst3::enter(); }
VST3_EXPORT bool ModuleExit() { vst3::leave(); return true; }
#endif
