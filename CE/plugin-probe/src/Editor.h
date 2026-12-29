#pragma once
#include "Knob.h"
#include "Edits.h"
#include <clap/clap.h>
#include <memory>

namespace baked { struct Instance; }

namespace probe
{
struct Editor
{
    static constexpr unsigned size = 340;
    static const char* api();
    static bool supports (const char*, bool floating);
    virtual ~Editor() = default;
    virtual void* nativeWidget (bool gtk) = 0;
    virtual bool attach (const clap_window_t&) = 0;
#ifdef _WIN32
    virtual bool setScale (double) = 0;
    virtual void pixelSize (uint32_t&, uint32_t&) const = 0;
#endif
    virtual void resetDrag() = 0;
    virtual bool show (bool visible) = 0;
    virtual void tick (clap_id) = 0;
#ifdef BAKED_PANEL
    static std::unique_ptr<Editor> create (baked::Instance&);
#else
    static std::unique_ptr<Editor> create (const clap_host_t*, const Knob&, Edits& edits);
#endif
};
}
