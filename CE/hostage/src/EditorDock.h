#pragma once

// EditorDock — the place in HoSTage's main window where plug-ins' own editors are shown "in
// HoSTage" rather than in windows of their own. Ported in behaviour from the old program's docked
// pane (PluginEditorHost): every docked editor gets a card in a vertical stack, one under the
// other. A card has a header (the plug-in's name, ">>" to slide its editor back in, "-" or "+" to
// collapse or expand it, and "x" to close it) and below it the editor at its own size. The stack
// has one vertical bar for all of it; a card whose editor is wider than the pane has a horizontal
// bar of its own at its foot. A header stays at the top of the pane while the rest of its card is
// scrolled up under it. A new editor's card goes at the foot of the stack, scrolled into view; an
// editor asked for again is scrolled to.
//
// The pane is as wide as the widest editor and the stack's bar (at least 320), but never narrower
// than 280 or wider than half the window. It runs from where the page's rack body starts (the page
// says where, as a fraction of the window's height) to the window's foot. The page leaves room
// under it by the width it is told, and the web view is clipped there so the two never draw over
// each other.
//
// A card's horizontal bar does not scroll the editor inside the pane: scrolling it slides that
// editor out to the left over the page (always leaving a strip of the page), the pane and its
// other cards staying where they are; scrolling back, or ">>", slides it in. "Fly out on hover"
// (the page's toggle, off unless asked for) slides an editor all the way out while the pointer is
// on its card, and back once the pointer has left.
//
// The page's side is CE/web/src/CE_Application/sections/hostNativeDock.js: it sees that a dock
// exists from the initialisation data ("hostDockLayout": [true], initialisationEntry()), sends
// "hostDockMetrics" { topFraction }, "hostDockVisibility" <bool> (its "VST3 pane" button) and
// "hostDockHoverFlyOut" <bool> (its "Fly out on hover" button), and hears "hostDockLayout"
// { widthFraction, visible } after each change.
//
// The worker makes each editor a child of its card's holder (embeddingHandle), as it does for a
// floating window (EditorWindows), which drives the cards through embeddingHandle, showEditor and
// close. Where a card's editor was slid to, and whether it was collapsed, is kept per part: a card
// made again for the same part starts as it was left, until the part's plug-in goes (forget).
//
// Windows: child HWNDs of the main window, above the web view's: the pane (the cards' headers and
// bars, and the stack's bar, are its children) and one holder per card, beside the pane so it can
// slide out over the page. Linux: a GtkOverlay holds the web view, and the pane's dark ground, the
// stack's GtkScrollbar and each card's header, holder (an area with an X11 window of its own) and
// GtkScrollbar lie over it; an editor, another process's X11 window, is moved inside its holder by
// its id. macOS: not done (available() is false), and docked editors there stay in windows of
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
#include <vector>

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

    /** A card for `partId`'s editor at the foot of the stack, headed `title` (the one there
        already, if there is one): what the worker makes the editor a child of, an HWND or an X11
        window id; 0 when none. The card shows once showEditor says its editor is ready. */
    std::int64_t embeddingHandle (const std::string& partId, const std::string& title);

    /** `partId`'s editor is ready, `width` by `height` in its pixels (again whenever its size
        changes): its card is shown, and the pane fitted to the widest. */
    void showEditor (const std::string& partId, std::int64_t editor, int width, int height);

    /** `partId`'s editor has been taken out of its card: the card goes, remembering where its
        editor was slid to. The worker must have taken its editor out first. */
    void close (const std::string& partId);

    /** `partId`'s plug-in has gone (the part removed, or another plug-in loaded in it): a card
        made for it later starts at the beginning. */
    void forget (const std::string& partId);

    /** An editor was asked for again: the page's hiding is undone, and its card scrolled to. */
    void reveal (const std::string& partId);

    /** A card's "x": the service is asked to close that editor (it closes it through close). */
    std::function<void (const std::string& partId)> onCloseRequested;

    // From the page.
    void setTopFraction (double top);
    void setHiddenByPage (bool hidden);
    void setHoverFlyOut (bool on);

    struct Native;
    struct Card;
    struct Placed;
    struct Rect { int x = 0, y = 0, width = 0, height = 0; };
    enum class Button { none, retract, collapse, close };

private:
    cw::AppWindow& window;
    std::function<void (const char*, const cv::Value&)> emit;
    std::unique_ptr<Native> native;

    std::vector<std::unique_ptr<Card>> cards;   // top to bottom
    bool hiddenByPage = false;
    int stackPosition = 0;          // the stack's bar
    std::string scrollTarget;       // a card to scroll to once it is laid out
    bool scrollToFoot = false;      // ... so that the stack's foot shows (a new card) rather than its top
    bool hoverFlyOut = false;       // the page's option
    cw::Timer hover;
    double topFraction = 0.0;
    double sentWidth = -1.0;
    int sentVisible = -1;

    // What a part's card was left as: its editor slid this far across, collapsed or not.
    struct Kept { int across = 0; bool collapsed = false; };
    std::map<std::string, Kept> kept;

    Card* find (const std::string& partId) const;
    bool anyShown() const;

    /** Where everything goes in a window `width` by `height`; tells the page when what it hears changes. */
    Placed place (int width, int height);
    void layout();
    void scrollStack (int position);
    void scrollAcross (Card& card, int position);
    void clicked (Card& card, Button button);
    void watchHover();
    void watchPointer();
};

} // namespace conspire::host
