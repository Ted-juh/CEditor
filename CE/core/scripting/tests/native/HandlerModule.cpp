// A C++ handler module written by hand against NativeHandlerAbi.h, standing in for one an export
// generates (tools/scripts/nativeHandlers/cpp/genCpp.mjs), so the loader can be tested by CMake alone.
// Its three scripts are the ones tools/scripts/nativeHandlers/cpp/verify-host.mjs generates:
//
//   knob1    setValue("out", value * 2 + 1), then log("ran")
//   knob2    log("v", 1.5), sendSysex({ 0xF0, 0x7F, 0xF7 }), sendSysex("F0 7E F7")
//   counter  a variable of the module, counted up and set as "count" on every call

#include "NativeHandlerAbi.h"

#include <cstring>
#include <new>
#include <string>

namespace
{

int count = 0;   // a global of the module, as a script's variable is in a generated one

struct State { const CeHostVtable* host; };

CeStr str (const char* s) { return CeStr { s, static_cast<int64_t> (std::strlen (s)) }; }
bool is (CeStr s, const char* text) { return std::string (s.ptr, static_cast<std::size_t> (s.len)) == text; }

CeValue number (double d) { CeValue v {}; v.tag = CE_DOUBLE; v.u.d = d; return v; }

double numberOf (const CeValue* v)
{
    if (v == nullptr) return 0.0;
    if (v->tag == CE_DOUBLE) return v->u.d;
    if (v->tag == CE_INT64) return static_cast<double> (v->u.i);
    return 0.0;
}

} // namespace

extern "C"
{

CE_EXPORT uint32_t CE_CALL ce_handler_abi_version (void) { return CE_ABI_VERSION; }

CE_EXPORT int CE_CALL ce_handler_init (const CeHostVtable* host, void** out_state)
{
    if (host == nullptr || out_state == nullptr || host->abi_version != CE_ABI_VERSION) return -1;
    *out_state = new (std::nothrow) State { host };
    return *out_state != nullptr ? 0 : -1;
}

CE_EXPORT int CE_CALL ce_handler_has (void*, CeStr script_id, CeStr event_id)
{
    return is (event_id, "onValueChanged")
        && (is (script_id, "knob1") || is (script_id, "knob2") || is (script_id, "counter")) ? 1 : 0;
}

CE_EXPORT int CE_CALL ce_handler_dispatch (void* state, CeStr script_id, CeStr event_id,
                                           const CeValue* payload, CeValue* out_result)
{
    auto* host = static_cast<State*> (state)->host;
    if (out_result != nullptr) out_result->tag = CE_NULL;
    if (! is (event_id, "onValueChanged")) return 0;

    if (is (script_id, "knob1"))
    {
        const auto key = str ("out");
        const auto value = number (numberOf (payload) * 2 + 1);
        host->set (host->host_ctx, &key, &value, nullptr);
        const auto message = str ("ran");
        host->log (host->host_ctx, 0, &message);
    }
    else if (is (script_id, "knob2"))
    {
        const auto message = str ("v");
        const auto value = number (1.5);
        host->log_value (host->host_ctx, 0, &message, &value);

        CeValue items[3] {};
        const int64_t bytes[] = { 0xF0, 0x7F, 0xF7 };
        for (int i = 0; i < 3; ++i) { items[i].tag = CE_INT64; items[i].u.i = bytes[i]; }
        CeValue list {};
        list.tag = CE_LIST;
        list.u.list = CeList { items, 3 };
        host->send_sysex_value (host->host_ctx, &list);

        CeValue hex {};
        hex.tag = CE_STRING;
        hex.u.s = str ("F0 7E F7");
        host->send_sysex_value (host->host_ctx, &hex);
    }
    else if (is (script_id, "counter"))
    {
        ++count;
        const auto key = str ("count");
        const auto value = number (count);
        host->set (host->host_ctx, &key, &value, nullptr);
    }
    return 0;
}

CE_EXPORT void CE_CALL ce_handler_shutdown (void* state) { delete static_cast<State*> (state); }

} // extern "C"
