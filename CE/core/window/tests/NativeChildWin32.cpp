// Like a floating HoSTage editor, a visible native child needs its owner to show the frame.
// This runs without a plug-in or a WebView2 runtime.
#include "cw/AppWindow.h"
#include "cw/MessageLoop.h"

#include <windows.h>
#include <cstdio>

int main()
{
    if (! cw::initialise())
        return 1;

    cw::AppWindow frame ({ 100, 100, 320, 240 });
    const auto parent = static_cast<HWND> (frame.nativeHandle());
    const auto child = CreateWindowW (L"STATIC", L"Editor", WS_POPUP, 0, 0, 320, 240,
                                      nullptr, nullptr, GetModuleHandleW (nullptr), nullptr);
    if (! parent || ! child)
    {
        std::puts ("Could not create the native editor windows");
        return 1;
    }

    frame.setContent (child);
    const bool attachedHidden = GetParent (child) == parent && ! frame.isVisible() && ! IsWindowVisible (child);
    frame.setVisible (true);
    const bool shown = frame.isVisible() && IsWindowVisible (child);
    frame.setVisible (false);
    const bool hidden = ! IsWindowVisible (child);
    DestroyWindow (child);

    std::printf ("Native child attached hidden %d, shown with frame %d, hidden with frame %d\n",
                 attachedHidden, shown, hidden);
    return attachedHidden && shown && hidden ? 0 : 1;
}
