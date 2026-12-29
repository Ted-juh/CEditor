// An editor can be closed before its WebView2 controller is ready. Use a
// native child for focus so the test also runs without a browser runtime.
#include "cw/EmbeddedView.h"
#include <windows.h>
#include <objbase.h>
#include <cstdio>
#include <cstdlib>

static void check (bool ok, const char* message)
{
    if (ok) return;
    std::fprintf (stderr, "FAILED: %s\n", message);
    std::exit (1);
}

int main()
{
    check (SUCCEEDED (CoInitializeEx (nullptr, COINIT_APARTMENTTHREADED)), "host STA");
    auto parent = CreateWindowW (L"STATIC", L"Host", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                                 30, 30, 500, 400, nullptr, nullptr, nullptr, nullptr);
    check (parent != nullptr, "host window");
    auto other = CreateWindowW (L"EDIT", L"Other", WS_CHILD | WS_VISIBLE,
                                0, 230, 100, 40, parent, nullptr, nullptr, nullptr);
    check (other != nullptr, "host control");

    enum Action { hide, detach, closeView, focusElsewhere };
    for (auto action : { hide, detach, closeView, focusElsewhere })
    {
        auto view = std::make_unique<cw::EmbeddedView> (cw::WebView::Options {});
        check (view->attach (reinterpret_cast<std::uintptr_t> (parent), 300, 200), "attach");
        check (view->setVisible (true), "show");
        auto edit = CreateWindowW (L"EDIT", L"Page", WS_CHILD | WS_VISIBLE, 0, 0, 100, 40,
                                   static_cast<HWND> (view->nativeHandle()), nullptr, nullptr, nullptr);
        check (edit != nullptr, "editor control");
        SetFocus (edit);
        check (GetFocus() == edit, "editor has focus");
        if (action == focusElsewhere) SetFocus (other);
        if (action == hide)        view->setVisible (false);
        else if (action == detach) view->detach();
        else                       view.reset();
        check (GetFocus() == (action == focusElsewhere ? other : parent), "host focus after close");
    }
    DestroyWindow (parent);
    CoUninitialize();

    // A leaked S_FALSE reference would keep this thread in the STA.
    check (SUCCEEDED (CoInitializeEx (nullptr, COINIT_MULTITHREADED)), "host released its STA");
    {
        cw::WebView view (cw::WebView::Options {});
        check (! view.loadedOK(), "WebView2 needs an STA");
    }
    CoUninitialize();
}
