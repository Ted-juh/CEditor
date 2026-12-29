#pragma once

// EditorWindows — the windows HoSTage shows a plug-in's own editor in. The plug-in runs in the
// live worker (HoSTagePluginWorker), which builds its editor as a CHILD of a window of ours; this
// makes that window, one per part, hands its native handle to the worker through the proxy's
// editor protocol, and polls the worker to size the window to the editor and to notice when the
// editor has gone.
//
// The service decides which editors are open (Options::editorWindows and Options::editorPane);
// these are the windows behind those hooks. A window the user closes is reported, not closed
// here: `onUserClose` asks the service, which closes it through the same hooks.
//
// Linux: the window is X11 (the worker's editor is an X11 window), so the program asks GTK for
// its X11 backend (preferPluginWindowSystem) before it makes any window. Windows: an HWND.
// macOS is not done: the worker's editor there is drawn another way (sendEditorInput and
// requestEditorSnapshotPng), and nothing shows it yet.
//
// Docked: given an EditorDock (useDock), the editors shown go into the dock in the main window
// instead of windows of their own, each in a card of its own in the dock's stack. A card's "x" is
// reported like a closed window. Each part's card keeps where its editor was slid to;
// paneHooks().forget drops it.
//
// Message thread only.

#include "HostService.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>

namespace conspire::host
{

class EditorDock;

class EditorWindows
{
public:
    EditorWindows (std::function<void (const std::string& partId)> onUserClose,
                   std::function<void (const std::string&)> log);
    ~EditorWindows();

    std::function<void (const std::string&)> onOpenError;

    void show (const std::string& partId, cr::Processor& processor, const std::string& title);
    void close (const std::string& partId);
    void closeAll();

    InstrumentHostService::EditorWindowHooks windowHooks();
    InstrumentHostService::EditorPaneHooks paneHooks();

    /** Linux: plug-in editors are X11 windows, so this program's windows must be too, also on a
        Wayland desktop (through XWayland). Call before the first window is made. Elsewhere it
        does nothing. */
    static void preferPluginWindowSystem();

    /** Shows the editors in `dock` from now on (nullptr: in windows again). Call while none is open. */
    void useDock (EditorDock* dockToUse);

private:
    struct Window;
    struct Place { int x = 0, y = 0, width = 0, height = 0; };

    std::function<void (const std::string&)> onUserClose;
    std::function<void (const std::string&)> log;
    std::map<std::string, std::unique_ptr<Window>> windows;
    std::map<std::string, Place> remembered;
    EditorDock* dock = nullptr;
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);

    /** Asks the worker for the editor inside `parent` and polls it until it is ready or gone. */
    bool openEditor (std::unique_ptr<Window> window, std::int64_t parent);
    void userClosed (const std::string& partId);
    void destroy (std::unique_ptr<Window> window);
};

} // namespace conspire::host
