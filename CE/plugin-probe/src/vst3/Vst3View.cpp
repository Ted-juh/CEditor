// The editor: VST3's IPlugView around the CLAP plug-in's embedded window.
#include "Vst3.h"
#include <algorithm>
#include <cstdio>

namespace vst3
{
namespace
{
using Guard = std::lock_guard<std::recursive_mutex>;

FIDString platformType()
{
#ifdef _WIN32
    return kPlatformTypeHWND;
#elif defined(__APPLE__)
    return kPlatformTypeNSView;
#else
    return kPlatformTypeX11EmbedWindowID;
#endif
}
}

View::View (Plugin& plugin, const char* windowApi) : owner (plugin), api (windowApi)
{
    owner.addRef();
    auto* gui = owner.gui;
    if (!gui->is_api_supported (owner.clap(), api, false)) return;
    // The plug-in may register timers as it creates its window. On Linux they run on our stand-in
    // thread until the frame's run loop arrives; the plug-in drives its window only on its own thread.
    if (!gui->create (owner.clap(), api, false)) return;
    ready = true;
    owner.view = this;
}

View::~View()
{
    {
        Guard guard (owner.mainLock());
        shutdown();
    }
    owner.release();
}

void View::shutdown()
{
    if (!ready) return;
    ready = false;
    if (shown) owner.gui->hide (owner.clap());
    shown = false;
    owner.gui->destroy (owner.clap());
    owner.view = nullptr;
    owner.loop().useFrameLoop (nullptr);
    frame = nullptr;
}

tresult PLUGIN_API View::queryInterface (const TUID wanted, void** obj)
{
    if (!obj) return kInvalidArgument;
    void* result = nullptr;
    if (same (wanted, FUnknown_iid) || same (wanted, IPlugView_iid)) result = static_cast<IPlugView*> (this);
    else if (same (wanted, IPlugViewContentScaleSupport_iid)) result = static_cast<IPlugViewContentScaleSupport*> (this);
    *obj = result;
    if (!result) return kNoInterface;
    addRef();
    return kResultOk;
}

tresult PLUGIN_API View::isPlatformTypeSupported (FIDString type)
{
    return type && !std::strcmp (type, platformType()) ? kResultTrue : kResultFalse;
}

tresult PLUGIN_API View::attached (void* parent, FIDString type)
{
    Guard guard (owner.mainLock());
    if (!ready || !parent || isPlatformTypeSupported (type) != kResultTrue) return kResultFalse;
    auto* gui = owner.gui;
    auto* plugin = owner.clap();
#ifdef __linux__
    // Timers and descriptors run on the host's loop: the context's if it offered one, else the frame's.
    void* runLoop = nullptr;
    if (frame && frame->queryInterface (Linux::IRunLoop_iid, &runLoop) == kResultOk && runLoop)
    {
        owner.loop().useFrameLoop (static_cast<Linux::IRunLoop*> (runLoop));
        static_cast<Linux::IRunLoop*> (runLoop)->release();
    }
    // Without one, nothing would run the window's events on the host's thread: refuse plainly
    // rather than show a window that never updates. Every Linux host should offer it (IPlugFrame).
    if (!owner.loop().served())
    {
        std::fprintf (stderr, "[vst3] The host offers no IRunLoop (not on the editor's frame, not in its context), "
                              "so the editor cannot run on its thread and is not opened.\n");
        return kResultFalse;
    }
#endif
#ifndef _WIN32
    if (scale > 0 && std::strcmp (api, CLAP_WINDOW_API_COCOA)) gui->set_scale (plugin, scale);
#endif
    clap_window_t window {};
    window.api = api;
#ifdef _WIN32
    window.win32 = parent;
#elif defined(__APPLE__)
    window.cocoa = parent;
#else
    window.x11 = static_cast<clap_xwnd> (reinterpret_cast<uintptr_t> (parent));
#endif
    if (!gui->set_parent (plugin, &window)) return kResultFalse;
    shown = gui->show (plugin);
    owner.catchUp();
    return kResultOk;
}

tresult PLUGIN_API View::removed()
{
    Guard guard (owner.mainLock());
    if (!ready) return kResultFalse;
    if (shown) owner.gui->hide (owner.clap());
    shown = false;
    // The frame's loop may go with its window; until the next one, the stand-in thread runs timers.
    owner.loop().useFrameLoop (nullptr);
    return kResultOk;
}

tresult PLUGIN_API View::getSize (ViewRect* rect)
{
    Guard guard (owner.mainLock());
    uint32_t width = 0, height = 0;
    if (!rect || !ready || !owner.gui->get_size (owner.clap(), &width, &height)) return kResultFalse;
    *rect = ViewRect (0, 0, int32 (width), int32 (height));
    return kResultOk;
}

tresult PLUGIN_API View::onSize (ViewRect* rect)
{
    Guard guard (owner.mainLock());
    if (!rect) return kInvalidArgument;
    if (!ready) return kResultFalse;
    auto* gui = owner.gui;
    auto* plugin = owner.clap();
    auto width = uint32_t (std::max (0, rect->getWidth())), height = uint32_t (std::max (0, rect->getHeight()));
    if (gui->can_resize (plugin))
    {
        gui->adjust_size (plugin, &width, &height);
        return gui->set_size (plugin, width, height) ? kResultOk : kResultFalse;
    }
    uint32_t w = 0, h = 0;
    return gui->get_size (plugin, &w, &h) && w == width && h == height ? kResultOk : kResultFalse;
}

tresult PLUGIN_API View::setFrame (IPlugFrame* next)
{
    // Like the host's other services the frame outlives the view; it is not counted here.
    Guard guard (owner.mainLock());
    frame = next;
    if (!next) owner.loop().useFrameLoop (nullptr);
    return kResultOk;
}

tresult PLUGIN_API View::canResize()
{
    Guard guard (owner.mainLock());
    return ready && owner.gui->can_resize (owner.clap()) ? kResultTrue : kResultFalse;
}

tresult PLUGIN_API View::checkSizeConstraint (ViewRect* rect)
{
    Guard guard (owner.mainLock());
    if (!rect) return kInvalidArgument;
    if (!ready) return kResultFalse;
    auto* gui = owner.gui;
    auto* plugin = owner.clap();
    uint32_t width = uint32_t (std::max (0, rect->getWidth())), height = uint32_t (std::max (0, rect->getHeight()));
    if (!gui->can_resize (plugin) || !gui->adjust_size (plugin, &width, &height))
        if (!gui->get_size (plugin, &width, &height)) return kResultFalse;
    rect->right = rect->left + int32 (width);
    rect->bottom = rect->top + int32 (height);
    return kResultTrue;
}

tresult PLUGIN_API View::setContentScaleFactor (ScaleFactor factor)
{
    Guard guard (owner.mainLock());
#ifdef _WIN32
    if (!ready || !owner.gui->set_scale (owner.clap(), factor)) return kResultFalse;
#else
    scale = factor;
    // A Cocoa window is measured in points, and its scale is the system's business.
    if (ready && std::strcmp (api, CLAP_WINDOW_API_COCOA)) owner.gui->set_scale (owner.clap(), factor);
#endif
    return kResultOk;
}

bool View::requestResize (uint32_t width, uint32_t height)
{
    if (!frame || !ready) return false;
    ViewRect rect (0, 0, int32 (width), int32 (height));
    return frame->resizeView (this, &rect) == kResultOk;
}
}
