// The page of the plug-in's editor, wherever it runs. Editor.cpp drives it the same way in both:
//
// - In the host's process (EditorLocal.cpp): a cw::EmbeddedView. On Windows and macOS that is the
//   only kind. On Linux its code, with GTK 3 and WebKitGTK, is a module of its own beside the
//   plug-in (conspire-editor-gtk.so), loaded only when an editor opens in a host where GTK 3 can
//   run: the plug-in binary itself never links GTK, so loading or scanning it starts nothing.
// - In a helper process (EditorLinux.cpp, Linux only): the program conspire-editor beside the
//   plug-in shows the page and embeds its window into the host's, and the two talk over a socket
//   (EditorPipe.h). For a host that already runs GTK 2 (Ardour), which GTK 3 cannot share a process
//   with, and for any host when CONSPIRE_EDITOR_OUT_OF_PROCESS=1 is set.
//
// The page's calls (bind) arrive on the host's UI thread, from pump() in the helper's case; what
// they return does not reach the page there, so the plug-in's functions return nothing.

#pragma once

#include <cv/Value.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace probe
{
struct Asset
{
    std::string data, type;
};

struct EditorView
{
    using Function = std::function<cv::Value (const cv::Value&)>;
    // The plug-in's own pages, by path. The helper asks for them from a thread of the plug-in's.
    using Fetch = std::function<std::optional<Asset> (const std::string& path)>;

    virtual ~EditorView() = default;
    virtual bool loadedOK() const = 0;
    virtual bool bind (const std::string& name, Function) = 0;
    virtual void navigate (const std::string& url) = 0;   // "": the plug-in's own home page
    virtual void setHTML (const std::string& html) = 0;
    virtual bool evaluate (const std::string& script) = 0;
    // `parent` and the sizes as cw::EmbeddedView takes them.
    virtual bool attach (std::uintptr_t parent, int width, int height) = 0;
    virtual bool isAttached() const = 0;
    virtual bool setVisible (bool) = 0;
    virtual void* gtkWidget() = 0;             // Linux in the host's process only
    virtual void* nativeHandle() const = 0;    // in the host's process only
    virtual std::uint64_t x11Window() const = 0;
    virtual void pump() = 0;                   // on the host's UI thread, from its timer

    // The kind this host can have: Linux chooses (EditorLinux.cpp), elsewhere in-process.
    static std::unique_ptr<EditorView> make (Fetch fetch);
};
}
