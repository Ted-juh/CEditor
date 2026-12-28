#pragma once

// NativeView — the few things the worker asks of a plug-in UI's own native view that the UI's
// interface does not answer: an X11 window on Linux, an HWND on Windows, an NSView on macOS
// (NativeViewMac.mm). An LV2 UI hands its view over as a bare handle (LV2UI_Widget), with no
// call to ask its size by; these read it from the window system. Message thread only.

#include <cstdint>

namespace conspire::host::worker::nativeView
{

/** The view's size in pixels; false when it cannot be read (or is not there yet). */
bool size (std::uintptr_t view, int& width, int& height);

/** Puts `view` inside `parent` and shows it, when it is not inside it already: a UI given
    ui:parent should have done that itself, and one that made its window but did not is still
    shown where it belongs. A view already inside is left as it is, shown or not. */
void embed (std::uintptr_t view, std::uintptr_t parent);

/** Gives the view a new size. */
void resize (std::uintptr_t view, int width, int height);

} // namespace conspire::host::worker::nativeView
