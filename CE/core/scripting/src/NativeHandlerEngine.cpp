// NativeHandlerEngine — host-side loader for COMPILE-AT-EXPORT native handler modules (C++/C#/Java).
//
// At export, each panel's C++/C#/Java handlers are AOT-compiled into one native shared library per
// language (see native-handlers-design.md + NativeHandlerAbi.h). This engine plugs into ScriptRuntime
// exactly like the Lua/JS/Python engines: it loads the bundled module(s) with dlopen/LoadLibrary,
// hands them a CeHostVtable that trampolines into ScriptHostApi, and routes dispatch() by (scriptId,
// event) through the flat C ABI. NO language runtime is embedded — these are plain native modules.
//
// THREADING: message thread only (same as the other engines). Modules are loaded lazily on the first
// script of their language and init'd once. C# NativeAOT modules cannot be unloaded, so we keep them
// loaded for the process lifetime; Java modules tear down their isolate on reset().
//
// Status: UNVERIFIED until built with CONSPIRE_NATIVE_HANDLERS + a real exported module to load. Build
// is gated so the default player build is unaffected.

#include "ScriptRuntime.h"
#include "NativeHandlerAbi.h"
#include "NativeHandlerCrashGuard.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <random>

#if defined(__APPLE__) || defined(__linux__)
 #include <dlfcn.h>   // dladdr — locate this module's own folder (where the handler modules are bundled)
#elif defined(_WIN32)
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

namespace conspire::scripting
{
namespace
{

// Host context handed to the module via the vtable's host_ctx, so the static C callbacks can reach
// the live ScriptHostApi.
struct HostCtx { ScriptHostApi* host = nullptr; };

// --- CeStr helpers ------------------------------------------------------------------------------
// A CeStr borrows a std::string's buffer — keep the owning std::string in a named local for the whole
// call (do NOT build several CeStr from a growing vector: a reallocation dangles earlier pointers).
CeStr borrow (const std::string& s) { return CeStr { s.data(), (int64_t) s.size() }; }
std::string fromCeStr (const CeStr& s)
{
    return s.ptr == nullptr ? std::string() : std::string (s.ptr, intOf (s.len));
}

// --- cv::Value -> CeValue (host-owned tree; freed with freeCeValueDeep). Uses malloc/free uniformly
// so the same allocator handles host-built payloads, vtable get() results, and handler-returned
// results (the generated glue allocates those via host->alloc == malloc). -----------------------
char* dupUtf8 (const std::string& s, int64_t& outLen)
{
    auto utf = s;
    outLen = (int64_t) utf.size();
    char* p = (char*) std::malloc (utf.size() + 1);
    if (p != nullptr) { std::memcpy (p, utf.data(), utf.size()); p[utf.size()] = 0; }
    return p;
}

CeValue buildCeValue (const cv::Value& v)
{
    CeValue out {}; out.tag = CE_NULL;
    if (v.isNull() || v.isNull())          { out.tag = CE_NULL; }
    else if (v.isBool())                         { out.tag = CE_BOOL;   out.u.b = boolOf (v) ? 1 : 0; }
    else if (v.isInt() || v.isInt())           { out.tag = CE_INT64;  out.u.i = (int64_t) int64Of (v); }
    else if (v.isDouble())                       { out.tag = CE_DOUBLE; out.u.d = doubleOf (v); }
    else if (v.isString())                       { out.tag = CE_STRING; int64_t n = 0; char* p = dupUtf8 (textOf (v), n); out.u.s = CeStr { p, n }; }
    else if (auto* arr = arrayOf (v))
    {
        out.tag = CE_LIST;
        const int n = arr->size();
        out.u.list.len = n;
        out.u.list.items = (CeValue*) std::malloc (sizeof (CeValue) * (size_t) (n > 0 ? n : 1));
        for (int i = 0; i < n; ++i) out.u.list.items[i] = buildCeValue ((*arr)[i]);
    }
    else if (auto* obj = objectOf (v))
    {
        out.tag = CE_MAP;
        const int n = static_cast<int> (obj->size());
        out.u.map.len  = n;
        out.u.map.keys = (CeStr*)   std::malloc (sizeof (CeStr)   * (size_t) (n > 0 ? n : 1));
        out.u.map.vals = (CeValue*) std::malloc (sizeof (CeValue) * (size_t) (n > 0 ? n : 1));
        int i = 0;
        for (const auto& [name, member] : *obj)
        {
            int64_t kn = 0; char* kp = dupUtf8 (name, kn);
            out.u.map.keys[i] = CeStr { kp, kn };
            out.u.map.vals[i] = buildCeValue (member);
            ++i;
        }
    }
    return out;
}

void freeCeValueDeep (CeValue* v)
{
    if (v == nullptr) return;
    switch (v->tag)
    {
        case CE_STRING: std::free ((void*) v->u.s.ptr); break;
        case CE_BYTES:  std::free ((void*) v->u.by.ptr); break;
        case CE_LIST:
            for (int64_t i = 0; i < v->u.list.len; ++i) freeCeValueDeep (&v->u.list.items[i]);
            std::free (v->u.list.items);
            break;
        case CE_MAP:
            for (int64_t i = 0; i < v->u.map.len; ++i)
            { std::free ((void*) v->u.map.keys[i].ptr); freeCeValueDeep (&v->u.map.vals[i]); }
            std::free (v->u.map.keys); std::free (v->u.map.vals);
            break;
        default: break;
    }
    v->tag = CE_NULL;
}

cv::Value ceToVar (const CeValue* v)
{
    if (v == nullptr) return {};
    switch (v->tag)
    {
        case CE_BOOL:   return cv::Value (v->u.b != 0);
        case CE_INT64:  return cv::Value (int64Of (v->u.i));
        case CE_DOUBLE: return cv::Value (v->u.d);
        case CE_STRING: return cv::Value (fromCeStr (v->u.s));
        case CE_BYTES:
        {
            cv::Array a;
            for (int64_t i = 0; i < v->u.by.len; ++i) a.push_back (intOf (v->u.by.ptr[i]));
            return cv::Value (a);
        }
        case CE_LIST:
        {
            cv::Array a;
            for (int64_t i = 0; i < v->u.list.len; ++i) a.push_back (ceToVar (&v->u.list.items[i]));
            return cv::Value (a);
        }
        case CE_MAP:
        {
            cv::Object o;
            for (int64_t i = 0; i < v->u.map.len; ++i)
                o.set (fromCeStr (v->u.map.keys[i]), ceToVar (&v->u.map.vals[i]));
            return cv::Value (std::move (o));
        }
        default: return {};
    }
}

// --- vtable trampolines (host services the module calls) ----------------------------------------
int  CE_CALL host_set (void* ctx, const CeStr* key, const CeValue* v, const CeValue* opts)
{
    auto* h = static_cast<HostCtx*> (ctx)->host;
    h->setValue (key ? fromCeStr (*key) : std::string(), ceToVar (v), opts ? ceToVar (opts) : cv::Value());
    return 0;
}
int  CE_CALL host_get (void* ctx, const CeStr* key, const CeStr* form, CeValue* out)
{
    auto* h = static_cast<HostCtx*> (ctx)->host;
    const auto path = key ? fromCeStr (*key) : std::string();
    const auto asked = form ? fromCeStr (*form) : txt::of ("value");
    const auto value = h->getValue (path, asked);
    // A handler's get() of a control or path that is not there says so, as every engine's does
    // (ScriptHostApi::whyNoValue).
    if (value.isNull())
        if (const auto why = h->whyNoValue (path, asked); ! why.empty()) h->logAt ("error", why, cv::Value());
    if (out != nullptr) *out = buildCeValue (value);
    return 0;
}
void CE_CALL host_send_cc   (void* ctx, int32_t ch, int32_t cc, const CeValue* v)            { static_cast<HostCtx*> (ctx)->host->sendCC (ch, cc, ceToVar (v)); }
void CE_CALL host_send_nrpn (void* ctx, int32_t ch, int32_t msb, int32_t lsb, const CeValue* v){ static_cast<HostCtx*> (ctx)->host->sendNRPN (ch, msb, lsb, ceToVar (v)); }
void CE_CALL host_send_sysex(void* ctx, const CeBytes* bytes)
{
    cv::Array a; if (bytes) for (int64_t i = 0; i < bytes->len; ++i) a.push_back (intOf (bytes->ptr[i]));
    static_cast<HostCtx*> (ctx)->host->sendSysex (cv::Value (a));
}
void CE_CALL host_log  (void* ctx, int32_t /*level*/, const CeStr* msg) { static_cast<HostCtx*> (ctx)->host->log (msg ? fromCeStr (*msg) : std::string(), cv::Value()); }
void CE_CALL host_emit (void* ctx, const CeStr* name, const CeValue* data) { static_cast<HostCtx*> (ctx)->host->emitEvent (name ? fromCeStr (*name) : std::string(), data ? ceToVar (data) : cv::Value()); }
void CE_CALL host_request_dump (void* ctx, const CeStr* kind) { static_cast<HostCtx*> (ctx)->host->requestDump (kind ? fromCeStr (*kind) : std::string()); }
void CE_CALL host_apply_dump (void* ctx, const CeBytes* bytes)
{
    cv::Array a; if (bytes) for (int64_t i = 0; i < bytes->len; ++i) a.push_back (intOf (bytes->ptr[i]));
    static_cast<HostCtx*> (ctx)->host->applyDump (cv::Value (a));
}
void CE_CALL host_send_dump (void* ctx, const CeStr* kind) { static_cast<HostCtx*> (ctx)->host->sendDump (kind ? fromCeStr (*kind) : std::string()); }
int  CE_CALL host_build_dump (void* ctx, const CeStr* kind, CeValue* out)
{
    auto* h = static_cast<HostCtx*> (ctx)->host;
    if (out != nullptr) *out = buildCeValue (h->buildDump (kind ? fromCeStr (*kind) : std::string()));
    return 0;
}
int  CE_CALL host_run_action (void* ctx, const CeStr* ref, const CeValue* args, CeValue* out)
{
    auto* h = static_cast<HostCtx*> (ctx)->host;
    auto result = h->runAction (ref ? fromCeStr (*ref) : std::string(), args ? ceToVar (args) : cv::Value());
    if (out != nullptr) *out = buildCeValue (result);
    return 0;
}
void CE_CALL host_start_timer (void* ctx, const CeStr* id, int32_t ms) { static_cast<HostCtx*> (ctx)->host->startTimer (id ? fromCeStr (*id) : std::string(), intOf (ms)); }
void CE_CALL host_stop_timer  (void* ctx, const CeStr* id) { static_cast<HostCtx*> (ctx)->host->stopTimer (id ? fromCeStr (*id) : std::string()); }
void CE_CALL host_begin_transmit (void* ctx, int32_t transmit) { static_cast<HostCtx*> (ctx)->host->beginTransmitOverride (transmit != 0); }
void CE_CALL host_end_transmit   (void* ctx) { static_cast<HostCtx*> (ctx)->host->endTransmitOverride(); }

void CE_CALL host_send_midi (void* ctx, const CeBytes* bytes)
{
    cv::Array a; if (bytes) for (int64_t i = 0; i < bytes->len; ++i) a.push_back (intOf (bytes->ptr[i]));
    static_cast<HostCtx*> (ctx)->host->sendMidi (cv::Value (a));
}
void CE_CALL host_save_setting (void* ctx, const CeStr* key, const CeValue* value)
{
    static_cast<HostCtx*> (ctx)->host->saveSetting (key ? fromCeStr (*key) : std::string(),
                                                    value ? ceToVar (value) : cv::Value());
}
int CE_CALL host_load_setting (void* ctx, const CeStr* key, CeValue* out)
{
    auto* h = static_cast<HostCtx*> (ctx)->host;
    if (out != nullptr) *out = buildCeValue (h->loadSetting (key ? fromCeStr (*key) : std::string()));
    return 0;
}

int CE_CALL host_device_query (void* ctx, const CeStr* kind, const CeValue* payload, CeValue* out)
{
    auto* h = static_cast<HostCtx*> (ctx)->host;
    auto result = h->deviceQuery (kind ? fromCeStr (*kind) : std::string(),
                                  payload ? ceToVar (payload) : cv::Value());
    if (out != nullptr) *out = buildCeValue (result);
    return 0;
}

int CE_CALL host_device_write (void* ctx, const CeStr* parameterId, const CeValue* value, const CeStr* role)
{
    auto* h = static_cast<HostCtx*> (ctx)->host;
    return h->deviceWrite (parameterId ? fromCeStr (*parameterId) : std::string(),
                           value ? ceToVar (value) : cv::Value(),
                           role ? fromCeStr (*role) : std::string()) ? 1 : 0;
}

int CE_CALL host_device_define (void* ctx, const CeStr* what, const CeStr* id, const CeValue* spec)
{
    auto* h = static_cast<HostCtx*> (ctx)->host;
    return h->deviceDefine (what ? fromCeStr (*what) : std::string(),
                            id ? fromCeStr (*id) : std::string(),
                            spec ? ceToVar (spec) : cv::Value()) ? 1 : 0;
}

int CE_CALL host_transport_state (void* ctx, CeValue* out)
{
    auto* h = static_cast<HostCtx*> (ctx)->host;
    if (out != nullptr) *out = buildCeValue (h->transportState());
    return 0;
}

// The value goes to the host as it came, the way the scripted engines pass it: the host formats a
// logged value and clamps or parses SysEx itself (NativeHandlerAbi.h, log_value / send_sysex_value).
void CE_CALL host_log_value (void* ctx, int32_t /*level*/, const CeStr* msg, const CeValue* value)
{
    static_cast<HostCtx*> (ctx)->host->log (msg ? fromCeStr (*msg) : std::string(),
                                            value ? ceToVar (value) : cv::Value());
}
void CE_CALL host_send_sysex_value (void* ctx, const CeValue* bytes)
{
    static_cast<HostCtx*> (ctx)->host->sendSysex (bytes ? ceToVar (bytes) : cv::Value());
}

void CE_CALL host_free_value (void* /*ctx*/, CeValue* v) { freeCeValueDeep (v); }
void* CE_CALL host_alloc   (void* /*ctx*/, size_t n) { return std::malloc (n); }
void  CE_CALL host_dealloc (void* /*ctx*/, void* p, size_t /*n*/) { std::free (p); }

/** A shared library, opened by path; closed when this goes. */
class DynamicLibrary
{
public:
    DynamicLibrary() = default;
    ~DynamicLibrary() { close(); }
    DynamicLibrary (const DynamicLibrary&) = delete;
    DynamicLibrary& operator= (const DynamicLibrary&) = delete;

    bool open (const std::filesystem::path& file)
    {
        close();
       #if defined(_WIN32)
        handle = LoadLibraryW (file.wstring().c_str());
       #else
        handle = dlopen (file.c_str(), RTLD_LOCAL | RTLD_NOW);
       #endif
        return handle != nullptr;
    }

    void close()
    {
        if (handle == nullptr) return;
       #if defined(_WIN32)
        FreeLibrary (static_cast<HMODULE> (handle));
       #else
        dlclose (handle);
       #endif
        handle = nullptr;
    }

    void* getFunction (const char* name) const
    {
        if (handle == nullptr) return nullptr;
       #if defined(_WIN32)
        return reinterpret_cast<void*> (GetProcAddress (static_cast<HMODULE> (handle), name));
       #else
        return dlsym (handle, name);
       #endif
    }

private:
    void* handle = nullptr;
};

std::string pathText (const std::filesystem::path& p)
{
    const auto u8 = p.u8string();
    return std::string (u8.begin(), u8.end());
}

// Directory holding THIS module (= the plugin binary), where the export bundles the handler modules.
std::filesystem::path hostModuleDir()
{
    std::filesystem::path dir;
   #if defined(__APPLE__) || defined(__linux__)
    Dl_info di {};
    if (dladdr (reinterpret_cast<void*> (&host_set), &di) && di.dli_fname != nullptr)
        dir = std::filesystem::path (di.dli_fname).parent_path();
   #elif defined(_WIN32)
    HMODULE hmod = nullptr;
    if (GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR> (&host_set), &hmod) && hmod != nullptr)
    {
        wchar_t path[MAX_PATH] = {};
        if (GetModuleFileNameW (hmod, path, MAX_PATH) > 0)
            dir = std::filesystem::path (path).parent_path();
    }
   #endif
    std::error_code ec;
    if (dir.empty()) dir = std::filesystem::current_path (ec);
    else if (dir.is_relative()) dir = std::filesystem::absolute (dir, ec);
    return dir;
}

/** The folder in the OS temp directory that holds the instances' module copies. */
std::filesystem::path moduleCopyDir()
{
    std::error_code ec;
    return std::filesystem::temp_directory_path (ec) / "CONspireHandlerModules";
}

/** 32 random hex digits: a name no other copy has. */
std::string uniqueName()
{
    static std::mt19937_64 random { std::random_device{}() ^ static_cast<std::uint64_t> (
                                        std::chrono::steady_clock::now().time_since_epoch().count()) };
    char text[33];
    std::snprintf (text, sizeof (text), "%016llx%016llx",
                   static_cast<unsigned long long> (random()), static_cast<unsigned long long> (random()));
    return text;
}

// A copy of the C++ handler module of this instance's own, in a folder of the OS temp directory.
//
// A script's variables are globals of the module, and a process maps one library file once however
// many times it is opened, so two plug-in instances of the same panel in one DAW shared every one
// of them: a counter one instance kept, the other read. A copy at its own path is a library of its
// own. Where the OS lets a loaded library's file go (Linux, macOS) the copy is deleted as soon as it
// is open; on Windows it goes when the instance closes it, and a copy left by a crash is swept up the
// next time any instance makes one (a library still loaded refuses to be deleted, so that is safe).
std::filesystem::path privateModuleCopy (const std::filesystem::path& shared)
{
    namespace fs = std::filesystem;
    std::error_code ec;
    const auto dir = moduleCopyDir();
    fs::create_directories (dir, ec);
    if (! fs::is_directory (dir, ec)) return {};
   #if defined(_WIN32)
    // Ten minutes old at least, so a copy another process has made and not yet opened is left alone.
    const auto old = fs::file_time_type::clock::now() - std::chrono::minutes (10);
    for (const auto& stale : fs::directory_iterator (dir, ec))
    {
        std::error_code each;
        if (stale.is_regular_file (each) && stale.last_write_time (each) < old) fs::remove (stale.path(), each);
    }
   #endif
    auto name = shared.stem();
    name += "_" + uniqueName();
    name += shared.extension();
    auto copy = dir / name;
    if (! fs::copy_file (shared, copy, fs::copy_options::overwrite_existing, ec)) return {};
    fs::last_write_time (copy, fs::file_time_type::clock::now(), ec);
    return copy;
}

void deleteFile (const std::filesystem::path& file)
{
    std::error_code ec;
    if (! file.empty()) std::filesystem::remove (file, ec);
}

std::string moduleFileName (const std::string& language)
{
   #if defined(_WIN32)
    const char* ext = ".dll";
   #elif defined(__APPLE__)
    const char* ext = ".dylib";
   #else
    const char* ext = ".so";
   #endif
    return "ce_handlers_" + language + ext;
}

// Keep a C#/Java module's DLL mapped for the PROCESS lifetime. Taking the plugin offline destroys this
// engine + its DynamicLibrary, unloading the module; but the in-process CoreCLR/JVM it hosts cannot be
// recreated. Pinning an extra (intentionally leaked) handle keeps the DLL — and the shim's cached runtime
// state — resident, so online again reuses the live runtime instead of failing to re-bootstrap it.
static void pinModuleResident (const std::filesystem::path& file)
{
    static StringList pinned;                    // message-thread only; no lock needed
    const auto fullPath = pathText (file);
    if (txt::contains (pinned, fullPath)) return;
    auto* keep = new DynamicLibrary();           // leaked on purpose: never closed for the process lifetime
    if (keep->open (file))
    {
        pinned.push_back (fullPath);
        writeLog ("[native handlers] pinned module resident: " + fullPath);
    }
    else
    {
        delete keep;
        // A failed pin reproduces the exact "second open is dead" symptom this
        // mechanism exists to prevent — say so instead of staying silent.
        writeLog ("[native handlers] WARNING: failed to pin module resident"
                  " (offline/online may lose the hosted runtime): " + fullPath);
    }
}

} // namespace

// ------------------------------------------------------------------------------------------------
class NativeHandlerEngine final : public ScriptEngine
{
public:
    // Shut down and close what this instance loaded. Without it, a removed instance's module vtable
    // was freed with it while the module could still be called.
    ~NativeHandlerEngine() override { reset(); }

    std::string language() const override { return "native"; } // serves cpp/csharp/java

    bool installApi (ScriptHostApi& h) override { host = &h; return true; }

    bool loadScript (const ScriptDefinition& def, const ScriptErrorSink& onError) override
    {
        scriptLang[def.id] = def.language;
        auto* mod = ensureModule (def.language, onError);
        // Module present + correct ABI = this script can run (its handler presence is checked lazily
        // via hasHandler/ce_handler_has). Absent module (language not compiled into this export) = skip.
        return mod != nullptr && mod->ok;
    }

    bool hasHandler (const std::string& scriptId, const std::string& fn) const override
    {
        auto langIt = scriptLang.find (scriptId);
        if (langIt == scriptLang.end()) return false;
        auto modIt = modules.find (langIt->second);
        if (modIt == modules.end() || modIt->second == nullptr || ! modIt->second->ok) return false;
        const auto& m = *modIt->second;
        const std::string sidS = scriptId, fnS = fn;
        return m.has (m.state, borrow (sidS), borrow (fnS)) != 0;
    }

    cv::Value dispatch (const std::string& scriptId, const std::string& fn,
                        const cv::Value& payload, const ScriptErrorSink& onError) override
    {
        auto langIt = scriptLang.find (scriptId);
        if (langIt == scriptLang.end()) return {};
        auto modIt = modules.find (langIt->second);
        if (modIt == modules.end() || modIt->second == nullptr || ! modIt->second->ok) return {};
        auto& m = *modIt->second;

        const std::string sidS = scriptId, fnS = fn;
        CeValue arg = buildCeValue (payload);
        CeValue result {}; result.tag = CE_NULL;
        int rc = -1;
        uint32_t faultCode = 0;
        // The C++ boundary catches a language exception. The C shim has no objects that require
        // unwinding, so MSVC can also put SEH around the untrusted call and report hardware faults.
        try {
            rc = ce_dispatch_guarded (m.dispatch, m.state, borrow (sidS), borrow (fnS),
                                      &arg, &result, &faultCode);
        } catch (...) {
            onError (scriptId, "native handler threw across the ABI boundary");
            freeCeValueDeep (&arg);
            return {};
        }
        freeCeValueDeep (&arg);
        if (faultCode != 0)
        {
            // State may be corrupt after an access violation. Refuse every later call into this
            // module and skip shutdown; continuing to invoke it is the dangerous option.
            m.ok = false;
            onError (scriptId, "native handler hardware fault 0x"
                               + txt::toHexString (intOf (faultCode))
                               + "; handler disabled — restart the host");
            return {};
        }
        if (rc != 0) { onError (scriptId, "native handler returned error " + txt::of (rc)); freeCeValueDeep (&result); return {}; }
        cv::Value v = ceToVar (&result);
        freeCeValueDeep (&result); // handler allocated nested buffers via host->alloc (== malloc)
        return v;
    }

    void reset() override
    {
        // Every module lets go of this instance's state, so a reload (the panel window closing and
        // opening, say) starts each language's handlers afresh, as Lua's and JS's are: the C++ module's
        // copy is closed and deleted, and the C# and Java modules drop this instance's load context or
        // class loader. Their runtime (CoreCLR via hostfxr, the JVM via JNI) cannot be torn down and
        // started again in one process, and is not: each shim pins itself resident, as does
        // pinModuleResident, so closing this handle unloads nothing and the next load reuses the
        // live runtime.
        //
        // Until October 2026 the C# and Java modules were kept open and initialised across a reset
        // instead (from before they were pinned, when closing them lost the runtime and the next
        // window went silent), and the engine was never shut down when it was destroyed — so a closed
        // instance's Java or C# state stayed for the process lifetime.
        for (auto& entry : modules)
        {
            auto& m = entry.second;
            if (m == nullptr) continue;
            if (m->ok && m->shutdown != nullptr && m->state != nullptr) m->shutdown (m->state);
            m->lib.close();
            deleteFile (m->privateCopy);
        }
        modules.clear();
        scriptLang.clear();
    }

private:
    using FnAbiVersion = uint32_t (CE_CALL*)();
    using FnInit       = int      (CE_CALL*)(const CeHostVtable*, void**);
    using FnDispatch   = int      (CE_CALL*)(void*, CeStr, CeStr, const CeValue*, CeValue*);
    using FnHas        = int      (CE_CALL*)(void*, CeStr, CeStr);
    using FnShutdown   = void     (CE_CALL*)(void*);

    struct Module
    {
        DynamicLibrary lib;
        FnDispatch dispatch = nullptr;
        FnHas      has      = nullptr;
        FnShutdown shutdown = nullptr;
        void*      state    = nullptr;
        CeHostVtable vtable {};
        HostCtx    ctx {};
        std::filesystem::path privateCopy;   // this instance's copy of the module, where it has one (C++)
        bool       ok = false;
    };

    Module* ensureModule (const std::string& language, const ScriptErrorSink& onError)
    {
        if (auto it = modules.find (language); it != modules.end())
            return (it->second && it->second->ok) ? it->second.get() : nullptr;

        // Heap-allocated (DynamicLibrary is non-movable, and the heap address keeps the vtable's
        // host_ctx pointer stable for the module's whole lifetime).
        auto mp = std::make_unique<Module>();
        Module& m = *mp;
        const auto file = hostModuleDir() / moduleFileName (language);
        std::error_code ec;
        if (! std::filesystem::is_regular_file (file, ec))
        {
            onError ("native:" + language, "handler module not found: " + pathText (file));
            modules[language] = std::move (mp);
            return nullptr;
        }
        // C++ modules are opened from a copy of this instance's own (privateModuleCopy says why). The
        // C# and Java modules host a runtime that exists once per process, and keep each instance's
        // state apart themselves.
        std::filesystem::path toOpen = file;
        if (language == "cpp")
        {
            m.privateCopy = privateModuleCopy (file);
            if (m.privateCopy.empty())
            {
                onError ("native:" + language, "could not make this instance's own copy of the handler module in "
                                                + pathText (moduleCopyDir().parent_path()));
                modules[language] = std::move (mp);
                return nullptr;
            }
            toOpen = m.privateCopy;
        }
        if (! m.lib.open (toOpen))
        {
            onError ("native:" + language, "handler module could not be loaded: " + pathText (toOpen));
            deleteFile (m.privateCopy);
            modules[language] = std::move (mp);
            return nullptr;
        }
       #if ! defined(_WIN32)
        if (! m.privateCopy.empty()) { deleteFile (m.privateCopy); m.privateCopy.clear(); }
       #endif

        auto ver = (FnAbiVersion) m.lib.getFunction ("ce_handler_abi_version");
        auto ini = (FnInit)       m.lib.getFunction ("ce_handler_init");
        m.dispatch = (FnDispatch) m.lib.getFunction ("ce_handler_dispatch");
        m.has      = (FnHas)      m.lib.getFunction ("ce_handler_has");
        m.shutdown = (FnShutdown) m.lib.getFunction ("ce_handler_shutdown");
        if (ver == nullptr || ini == nullptr || m.dispatch == nullptr || m.has == nullptr)
        {
            onError ("native:" + language, "handler module missing required entry points");
            modules[language] = std::move (mp);
            return nullptr;
        }
        if (ver() != CE_ABI_VERSION)
        {
            onError ("native:" + language, "handler module ABI mismatch (got " + txt::of (ver()) + ", expected " + txt::of (CE_ABI_VERSION) + ")");
            modules[language] = std::move (mp);
            return nullptr;
        }

        m.ctx.host = host;
        m.vtable = CeHostVtable {};
        m.vtable.abi_version = CE_ABI_VERSION;
        m.vtable.struct_size = (uint32_t) sizeof (CeHostVtable);
        m.vtable.host_ctx    = &m.ctx; // stable: m lives on the heap for the module's lifetime
        m.vtable.set = host_set; m.vtable.get = host_get;
        m.vtable.send_cc = host_send_cc; m.vtable.send_nrpn = host_send_nrpn; m.vtable.send_sysex = host_send_sysex;
        m.vtable.log = host_log; m.vtable.emit = host_emit;
        m.vtable.free_value = host_free_value; m.vtable.alloc = host_alloc; m.vtable.dealloc = host_dealloc;
        m.vtable.request_dump = host_request_dump; m.vtable.apply_dump = host_apply_dump;
        m.vtable.send_dump = host_send_dump; m.vtable.build_dump = host_build_dump;
        m.vtable.run_action = host_run_action;
        m.vtable.start_timer = host_start_timer; m.vtable.stop_timer = host_stop_timer;
        m.vtable.begin_transmit = host_begin_transmit; m.vtable.end_transmit = host_end_transmit;
        m.vtable.send_midi = host_send_midi;
        m.vtable.save_setting = host_save_setting; m.vtable.load_setting = host_load_setting;
        m.vtable.device_query = host_device_query;
        m.vtable.device_write = host_device_write;
        m.vtable.device_define = host_device_define;
        m.vtable.transport_state = host_transport_state;
        m.vtable.log_value = host_log_value;
        m.vtable.send_sysex_value = host_send_sysex_value;

        if (ini (&m.vtable, &m.state) != 0 || m.state == nullptr)
        {
            onError ("native:" + language, "handler module init failed");
            modules[language] = std::move (mp);
            return nullptr;
        }
        m.ok = true;
        // C#/Java host an un-recreatable in-process runtime — keep their DLL resident across offline/online.
        if (language == "csharp" || language == "java")
            pinModuleResident (file);
        Module* raw = mp.get();
        modules[language] = std::move (mp);
        return raw;
    }

    ScriptHostApi* host = nullptr;
    std::map<std::string, std::unique_ptr<Module>> modules; // language -> loaded module (heap: stable addr)
    std::map<std::string, std::string> scriptLang;         // scriptId -> language
};

std::unique_ptr<ScriptEngine> createNativeHandlerEngine() { return std::make_unique<NativeHandlerEngine>(); }

} // namespace conspire::scripting
