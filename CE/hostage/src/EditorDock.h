#pragma once

// EditorDock — the place in HoSTage's main window where a plug-in's own editor is shown "in
// HoSTage" rather than in a window of its own. It is a native area of the main window, over the
// web view at the bottom right: from where the page's rack body starts (the page says where, as a
// fraction of the window's height) to the window's foot, as wide as the editor (at least 280, at
// most half the window; a wider editor sits in it scrolled, and flies out to the left over the page
// while the pointer is on it). The page leaves room under the
// dock by the width it is told, and the web view is clipped there so the two never draw over
// each other.
//
// The page's side is CE/web/src/CE_Application/sections/hostNativeDock.js: it sees that a dock
// exists from the initialisation data ("hostDockLayout": [true], initialisationEntry()), sends
// "hostDockMetrics" { topFraction } and "hostDockVisibility" <bool> (its "VST3 pane" button), and
// hears "hostDockLayout" { widthFraction, visible } after each change.
//
// The worker makes its editor a child of embeddingHandle(), as it does for a floating window
// (EditorWindows); EditorWindows drives one docked editor at a time through showEditor and clear.
//
// Windows: a child HWND of the main window, above the web view's. Linux: a GtkOverlay holds the
// web view, and the dock is a widget over it with an X11 window of its own. macOS: not done
// (available() is false), and docked editors there stay in windows of their own.
//
// Message thread only.

#include "cw/AppWindow.h"
#include "cw/MessageLoop.h"
#include "cw/WebView.h"
#include "cv/Value.h"

#include <cstdint>
#include <functional>
#include <memory>

namespace conspire::host
{

class EditorDock
{
public:
    /** Puts `view` into `window` with the dock over it. `emit` sends the page an event. */
    EditorDock (cw::AppWindow& window, cw::WebView& view,
                std::function<void (const char* event, const cv::Value& payload)> emit);
    ~EditorDock();

    EditorDock (const EditorDock&) = delete;
    EditorDock& operator= (const EditorDock&) = delete;

    bool available() const;

    /** The initialisation data that tells the page there is a dock. */
    static cv::Value initialisationEntry() { return cv::Value (cv::Array { cv::Value (true) }); }

    /** What the worker makes its editor a child of: an HWND, or an X11 window id. 0 when none. */
    std::int64_t embeddingHandle();

    /** The worker's editor is ready, `width` by `height` in its pixels: the dock is fitted to it
        and shown (unless the page has hidden it). */
    void showEditor (std::int64_t editor, int width, int height);

    /** No editor is docked any more: the dock goes. */
    void clear();

    /** An editor was asked for again: the page's hiding is undone. */
    void reveal();

    // From the page.
    void setTopFraction (double top);
    void setHiddenByPage (bool hidden);

    struct Native;

private:
    cw::AppWindow& window;
    std::function<void (const char*, const cv::Value&)> emit;
    std::unique_ptr<Native> native;

    std::int64_t editor = 0;
    int editorWidth = 0, editorHeight = 0;
    bool showing = false, hiddenByPage = false;
    bool flownOut = false;      // a wide editor is out over the page while the pointer is on it
    int outsideTicks = 0;
    cw::Timer hover;
    double topFraction = 0.0;
    double sentWidth = -1.0;
    int sentVisible = -1;

    /** The pane, and the editor's own area: the pane itself, or wider and out of it to the left. */
    struct Placed { int x = 0, y = 0, width = 0, height = 0; bool visible = false;
                    int editorX = 0, editorY = 0, editorWidth = 0, editorHeight = 0; };

    /** Where the dock goes in a window `width` by `height`, in the units the platform places
        children in; tells the page when what it hears changes. */
    Placed place (int width, int height);
    void layout();
    void watchPointer();
};

} // namespace conspire::host
