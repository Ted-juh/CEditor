// The editor's page in the host's own process: a cw::EmbeddedView (EditorView.h).
#include "EditorView.h"

#include <cw/EmbeddedView.h>

namespace probe
{
namespace
{
struct LocalView final : EditorView
{
    std::unique_ptr<cw::EmbeddedView> embedded;

    explicit LocalView (Fetch fetch)
    {
        cw::WebView::Options options;
        if (fetch)
            options.fetchResource = [fetch = std::move (fetch)] (const std::string& path) -> std::optional<cw::Resource>
            {
                auto found = fetch (path);
                if (!found) return {};
                return cw::Resource { std::move (found->data), std::move (found->type) };
            };
        // On Linux EmbeddedView asks GTK for X11 first: the view embeds through GtkPlug.
        embedded = std::make_unique<cw::EmbeddedView> (std::move (options));
    }

    bool loadedOK() const override { return embedded->loadedOK() && embedded->view().nativeHandle(); }
    bool bind (const std::string& name, Function f) override { return embedded->view().bind (name, std::move (f)); }
    void navigate (const std::string& url) override { embedded->view().navigate (url); }
    void setHTML (const std::string& html) override { embedded->view().setHTML (html); }
    bool evaluate (const std::string& script) override { return embedded->view().evaluateJavascript (script); }
    bool attach (std::uintptr_t parent, int width, int height) override { return embedded->attach (parent, width, height); }
    bool isAttached() const override { return embedded->isAttached(); }
    bool setVisible (bool visible) override { return embedded->setVisible (visible); }
    void* gtkWidget() override { return embedded->gtkWidget(); }
    void* nativeHandle() const override { return embedded->nativeHandle(); }
    std::uint64_t x11Window() const override { return embedded->x11Window(); }
    void pump() override { embedded->pump(); }
};
}

#ifdef CONSPIRE_EDITOR_MODULE
// The Linux module's one entry (EditorLinux.cpp loads it). Nothing it throws leaves the module.
extern "C" __attribute__ ((visibility ("default"))) EditorView* conspireEditorLocal (const EditorView::Fetch* fetch)
{
    try { return new LocalView (fetch ? *fetch : EditorView::Fetch {}); }
    catch (...) { return nullptr; }
}
#else
std::unique_ptr<EditorView> EditorView::make (Fetch fetch)
{
    return std::make_unique<LocalView> (std::move (fetch));
}
#endif
}
