// What the three web views share: the bindings and their messages, the scripts, and the calls
// kept until the platform's browser is ready. Each platform derives from WebView::Impl and does
// the platform's part (WebViewGtk.cpp, WebViewWin32.cpp, WebViewMac.mm).

#pragma once

#include "cw/WebView.h"

#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace cw
{

struct WebView::Impl
{
    explicit Impl (WebView& ownerIn, Options optionsIn) : owner (ownerIn), options (std::move (optionsIn)) {}
    virtual ~Impl() { *alive = false; }

    WebView& owner;
    Options options;
    std::map<std::string, AsyncFunction> bindings;
    std::thread::id ownerThread = std::this_thread::get_id();
    std::vector<std::function<void()>> waiting;   // calls made before the browser was ready
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
    bool created = false;   // the platform's browser exists, or is on its way
    bool ready = false;

    // The platform's part.
    virtual void navigateTo (const std::string& url) = 0;
    virtual void showHTML (const std::string& html) = 0;
    virtual void addScript (const std::string& script) = 0;   // at document start, from now on
    virtual void run (const std::string& script, ResultCallback done) = 0;
    virtual void zoom (double factor) = 0;
    virtual void* handle() const = 0;
    virtual std::string home() const = 0;

    // Shared.
    void whenReady (std::function<void()> call);
    void becameReady();

    // A message the page sent: {"id":n,"name":"...","args":[...]}.
    void receive (const std::string& message);

    // The answer to call `id` of the document whose token is `document`, as JSON text.
    void settle (const std::string& document, std::int64_t id, bool ok, const std::string& json);

    // Whether this is the view's own thread; says so on stderr, once, when it is not.
    bool onOwnerThread() const;

    // The first script of every page: window.__cw__, which the bound functions call through.
    // `post` is the platform's way for the page to send a string to the program, as an
    // expression of `text` ("window.chrome.webview.postMessage(text)").
    static std::string bootstrapScript (const std::string& post);

    // The path of a URL under `home`, or "" when it is not under it.
    static std::string pathUnder (const std::string& home, const std::string& url);
};

std::string mimeTypeOrDefault (const std::string& mimeType);

// A link that asks for a window of its own (target="_blank", window.open) never gets one here:
// no second view holds the bridge. Whether its address goes to the system's browser instead:
// an http or https address that is not one of the program's own pages, which exist only in
// this view. Anything else that asks for a window does nothing.
bool opensInSystemBrowser (const std::string& home, const std::string& url);

// An address the view may always go to, so Options::allowNavigation is not asked about it: one of
// the program's own pages, an about: page, and what a page saves a file with (<a download>): a
// data: address, or a blob: one made by the program's own page. The browser hands those to its
// downloads; stopped here, nothing the page exports would ever be saved.
bool alwaysAllowed (const std::string& home, const std::string& url);

} // namespace cw
