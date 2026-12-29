// Load the two Windows formats in a DPI-aware host. The probe is 340 logical pixels square.
#define NOMINMAX
#include <windows.h>
#include <clap/clap.h>
#include <cw/WebView.h>
#include <pluginterfaces/base/ipluginbase.h>
#include <pluginterfaces/gui/iplugview.h>
#include <pluginterfaces/gui/iplugviewcontentscalesupport.h>
#include <pluginterfaces/vst/ivstcomponent.h>
#include <pluginterfaces/vst/ivsteditcontroller.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#define CHECK(x) do { if (!(x)) { std::fprintf (stderr, "Failed at line %d: %s\n", __LINE__, #x); std::exit (1); } } while (false)

using namespace Steinberg;

static void checkChild (HWND parent, int size)
{
    RECT rect {};
    CHECK (GetClientRect (GetWindow (parent, GW_CHILD), &rect));
    CHECK (rect.right == size && rect.bottom == size);
}

static void testClap (HWND parent, unsigned expected, const char* path)
{
    auto module = LoadLibraryA (path);
    CHECK (module);
    auto entry = reinterpret_cast<const clap_plugin_entry_t*> (GetProcAddress (module, "clap_entry"));
    CHECK (entry && entry->init (path));
    auto factory = static_cast<const clap_plugin_factory_t*> (entry->get_factory (CLAP_PLUGIN_FACTORY_ID));
    static const clap_host_timer_support_t timers {
        [] (const clap_host_t*, uint32_t, clap_id* id) { *id = 1; return true; },
        [] (const clap_host_t*, clap_id) { return true; }
    };
    static unsigned requested = 0;
    static const clap_host_gui_t resize {
        nullptr, [] (const clap_host_t*, uint32_t w, uint32_t h) { CHECK (w == h); requested = w; return true; },
        nullptr, nullptr, nullptr
    };
    clap_host_t host { CLAP_VERSION, nullptr, "DPI test", "", "", "1",
        [] (const clap_host_t*, const char* id) -> const void* {
            if (!std::strcmp (id, CLAP_EXT_TIMER_SUPPORT)) return &timers;
            if (!std::strcmp (id, CLAP_EXT_GUI)) return &resize;
            return nullptr;
        }, nullptr, nullptr, nullptr };
    auto p = factory->create_plugin (factory, &host, factory->get_plugin_descriptor (factory, 0)->id);
    CHECK (p && p->init (p));
    auto gui = static_cast<const clap_plugin_gui_t*> (p->get_extension (p, CLAP_EXT_GUI));
    CHECK (gui && gui->create (p, CLAP_WINDOW_API_WIN32, false));
    clap_window_t window {};
    window.api = CLAP_WINDOW_API_WIN32;
    window.win32 = parent;
    CHECK (gui->set_parent (p, &window) && gui->show (p));
    uint32_t w = 0, h = 0;
    CHECK (gui->get_size (p, &w, &h) && w == expected && h == expected);
    if (expected != 340) CHECK (requested == expected);
    checkChild (parent, int (expected));
    CHECK (!gui->can_resize (p) && !gui->set_scale (p, 0));
    CHECK (gui->set_scale (p, 1.25) && requested == 425);
    CHECK (gui->adjust_size (p, &w, &h) && w == 425 && h == 425);
    CHECK (gui->set_size (p, w, h) && !gui->set_size (p, 340, 340));
    auto timer = static_cast<const clap_plugin_timer_support_t*> (p->get_extension (p, CLAP_EXT_TIMER_SUPPORT));
    timer->on_timer (p, 1);
    checkChild (parent, 425);
    gui->destroy (p);
    p->destroy (p);
    entry->deinit();
}

static void testVst (HWND parent, const char* path)
{
    auto module = LoadLibraryA (path);
    CHECK (module);
    auto init = reinterpret_cast<bool (*)()> (GetProcAddress (module, "InitDll"));
    auto exitDll = reinterpret_cast<bool (*)()> (GetProcAddress (module, "ExitDll"));
    auto get = reinterpret_cast<IPluginFactory* (PLUGIN_API*)()> (GetProcAddress (module, "GetPluginFactory"));
    CHECK (init && get && exitDll && init());
    auto factory = get();
    PClassInfo info {};
    CHECK (factory && factory->getClassInfo (0, &info) == kResultOk);
    void* obj = nullptr;
    CHECK (factory->createInstance (info.cid, Vst::IComponent_iid, &obj) == kResultOk);
    auto component = static_cast<Vst::IComponent*> (obj);
    CHECK (component->initialize (nullptr) == kResultOk);
    CHECK (component->queryInterface (Vst::IEditController_iid, &obj) == kResultOk);
    auto controller = static_cast<Vst::IEditController*> (obj);
    auto view = controller->createView (Vst::ViewType::kEditor);
    CHECK (view && view->queryInterface (IPlugViewContentScaleSupport_iid, &obj) == kResultOk);
    auto scaling = static_cast<IPlugViewContentScaleSupport*> (obj);
    CHECK (scaling->setContentScaleFactor (1.5f) == kResultOk);
    ViewRect rect;
    CHECK (view->getSize (&rect) == kResultOk && rect.getWidth() == 510 && rect.getHeight() == 510);
    CHECK (view->attached (parent, kPlatformTypeHWND) == kResultOk);
    CHECK (view->onSize (&rect) == kResultOk);
    checkChild (parent, 510);
    CHECK (scaling->setContentScaleFactor (1.f) == kResultOk);
    CHECK (view->onSize (&rect) == kResultFalse);
    checkChild (parent, 340);
    view->removed();
    scaling->release();
    view->release();
    controller->release();
    component->terminate();
    component->release();
    factory->release();
    CHECK (exitDll());
}

int main (int argc, char** argv)
{
    CHECK (argc == 3);
    if (!cw::WebView::runtimeAvailable()) return 77;
    SetProcessDPIAware();
    auto parent = CreateWindowW (L"STATIC", L"Host", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                                 10, 10, 900, 800, nullptr, nullptr, nullptr, nullptr);
    CHECK (parent);
    const auto dpi = GetDpiForWindow (parent);
    const auto expected = unsigned (std::round (340 * dpi / 96.0));
    std::printf ("Parent DPI %u, expected width %u\n", dpi, expected);
    testClap (parent, expected, argv[1]);
    testVst (parent, argv[2]);
    DestroyWindow (parent);
}
