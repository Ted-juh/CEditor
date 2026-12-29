#pragma once

// EditorDock — the place in HoSTage's main window where a plug-in's own editor is shown "in
// HoSTage" rather than in a window of its own. It is a native area of the main window, over the
// web view at the bottom right: from where the page's rack body starts (the page says where, as a
// fraction of the window's height) to the window's foot, as wide as the editor (at least 280, at
// most half the window). The page leaves room under the dock by the width it is told, and the web
// view is clipped there so the two never draw over each other.
//
// An editor wider than the pane shows its left part in it, and a scroll bar at the pane's foot
// says there is more. Scrolling that bar slides the editor out to the left over the page (always
// leaving a strip of the page), the pane staying where it is; only the editor flies, so the page
// shows below a short one. Scrolling back slides it in. An
// editor taller than the space scrolls up and down inside its own area, by a bar at its right.
// "Fly out on hover" (the page's toggle, off unless asked for) slides it all the way out while the
// pointer is on it, and back once the pointer has left.
//
// The page's side is CE/web/src/CE_Application/sections/hostNativeDock.js: it sees that a dock
// exists from the initialisation data ("hostDockLayout": [true], initialisationEntry()), sends
// "hostDockMetrics" { topFraction }, "hostDockVisibility" <bool> (its "VST3 pane" button) and
// "hostDockHoverFlyOut" <bool> (its "Fly out on hover" button), and hears "hostDockLayout"
// { widthFraction, visible } after each change.
//
// The worker makes its editor a child of embeddingHandle(), as it does for a floating window
// (EditorWindows); EditorWindows drives one docked editor at a time through showEditor and clear.
// The bars belong to each part's editor, not to the dock: an editor docked again comes back
// scrolled where it was left, a new one at the start, and a part's place is forgotten when its
// plug-in goes (forget).
//
// Windows: child HWNDs of the main window, above the web view's. Linux: a GtkOverlay holds the web
// view, and the pane's dark ground, the holder (an area with an X11 window of its own) and two
// GtkScrollbars lie over it; the editor, another process's X11 window, is moved inside the holder
// by its id. macOS: not done (available() is false), and docked editors there stay in windows of
// their own.
//
// Message thread only.

#include "cw/AppWindow.h"
#include "cw/MessageLoop.h"
#include "cw/WebView.h"
#include "cv/Value.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>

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

    /** The worker's editor for `partId` is ready, `width` by `height` in its pixels: the dock is
        fitted to it and shown (unless the page has hidden it), scrolled where that part's editor
        was left. */
    void showEditor (const std::string& partId, std::int64_t editor, int width, int height);

    /** No editor is docked any more: the dock goes, remembering where its editor was scrolled. */
    void clear();

    /** `partId`'s plug-in has gone (the part removed, or another plug-in loaded in it): its
        editor starts at the beginning next time. */
    void forget (const std::string& partId);

    /** An editor was asked for again: the page's hiding is undone. */
    void reveal();

    // From the page.
    void setTopFraction (double top);
    void setHiddenByPage (bool hidden);
    void setHoverFlyOut (bool on);

    struct Native;
    struct Rect { int x = 0, y = 0, width = 0, height = 0; };

    /** Where everything goes, in the units the platform places children in. */
    struct Placed
    {
        Rect pane;                  // stays put: the dark area, with its scroll bar at the foot
        bool visible = false;
        Rect holder;                // the editor's parent: as tall as the editor (at most the pane less its bar), out to the left by the fly
        int childX = 0;             // where the editor sits across in the holder (0, or less once flown as far as it goes)
        bool across = false;        // the pane's horizontal bar
        bool down = false;          // the holder's vertical bar
        int content = 0, page = 0, position = 0, range = 0;   // the pane's bar
    };

private:
    cw::AppWindow& window;
    std::function<void (const char*, const cv::Value&)> emit;
    std::unique_ptr<Native> native;

    std::int64_t editor = 0;
    std::string part;               // whose editor it is
    int editorWidth = 0, editorHeight = 0;
    bool showing = false, hiddenByPage = false;
    int scrollPosition = 0;         // the pane's bar, as the user left it (for this part's editor)
    int shownPosition = 0;          // where it is now (all the way out while flown out on hover)
    bool hoverFlyOut = false;       // the page's option
    bool hoverOut = false;          // flown all the way out because the pointer is on it
    bool hoverSuppressed = false;   // the bar was used while out: no flying out until the pointer leaves
    int outsideTicks = 0;
    cw::Timer hover;
    double topFraction = 0.0;
    double sentWidth = -1.0;
    int sentVisible = -1;

    // Where each part's editor was left: the pane's bar across, the holder's down.
    struct Scrolled { int across = 0, down = 0; };
    std::map<std::string, Scrolled> scrolled;

    /** Where the dock goes in a window `width` by `height`; tells the page when what it hears changes. */
    Placed place (int width, int height);
    void layout();
    void scrollTo (int position);
    void remember();
    void watchHover();
    void watchPointer();
};

} // namespace conspire::host
