// cw/WebView.h — a web view, for the programs of the Modus Operandi plan (step 17): WebKitGTK 4.1
// on Linux, WebView2 on Windows, WKWebView on macOS.
//
// Pages. A program serves its own pages through Options::fetchResource: every address under
// homeURL() is asked of it by path ("/index.html"). navigate("") shows homeURL(), which asks for
// "/". navigate(url) shows any other address (the Vite dev server); setHTML shows a string.
//
// Calls from the page. bind("name", f) gives the page window.name(...), which sends its
// arguments to `f` as a JSON array (cv::Value) and returns a Promise of what `f` returns. If `f`
// throws, the Promise is rejected with the exception's text. A binding stays across navigations.
// Each call carries an id of its own, and its answer goes back to the page later, as a message
// of its own: bindAsync gives the function a Reply to answer with whenever it is ready (after a
// dialog, from work posted to the UI thread). Only JSON crosses the bridge; the program's pages
// and pictures (Resource) are bytes with a MIME type and never pass through it.
//
// Readiness and lifetime. WebKitGTK and WKWebView are ready when the constructor returns; WebView2
// makes its browser on the loop, a moment later. Every call made before then is kept and done in
// order once it is ready, so a program can bind, add scripts and navigate straight away.
// Options::onReady says when that moment comes, if a program wants to know. Each view has a
// lifetime token, cleared when it is destroyed: anything that arrives after (the browser being
// made, a script's result, a page's call, a Reply) is dropped, so a view may be destroyed at any
// time, also before it was ready.
//
// Two owners. A program puts its view in a cw::AppWindow and owns the loop (cw/MessageLoop.h). A
// plug-in puts it in its host's window through cw::EmbeddedView, which borrows the host's window
// and loop: it never calls cw::initialise, run or stop.
//
// Threads. A view belongs to the thread that made it (the main thread in a program, the host's UI
// thread in a plug-in), and every call to it must come from there; a call from another thread does
// nothing and says so on stderr. Post work to the owning thread first (cw::post in a program).

#pragma once

#include <cv/Value.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace cw
{

struct Resource
{
    std::string data;       // the bytes
    std::string mimeType;   // "text/html", "text/javascript"...
};

class WebView
{
public:
    struct Options
    {
        // The browser's developer tools and its own context menu. Off: no inspector, no menu.
        bool developerTools = false;

        // macOS: Cmd+C, Cmd+V, Cmd+X, Cmd+A, Cmd+Z and Shift+Cmd+Z work in the page without an Edit
        // menu. Elsewhere the browser handles them itself.
        bool clipboardShortcuts = true;

        // macOS: the first click on a window that is not in front also reaches the page.
        bool acceptsFirstClick = false;

        // The program's own pages: the path asked for ("/", "/assets/app.js"), with any query.
        // Return nothing for "not found". A program that serves a folder finds the file with
        // cw::fileUnderRoot (cw/PagePath.h), which keeps the request inside that folder.
        std::function<std::optional<Resource> (const std::string& path)> fetchResource;

        // Asked before the page goes to an address outside homeURL(); false stops it.
        // Not set: every address is allowed.
        std::function<bool (const std::string& url)> allowNavigation;

        // Windows: where WebView2 keeps its profile. Empty: %LOCALAPPDATA%\CONspire\WebView2\<program>.
        std::string dataFolder;

        // What the view shows where the page has not drawn (yet): while a page loads, and in a
        // part of the view that has just come into sight, until the page paints there. 0xRRGGBB;
        // not set, the browser's own (white). Windows and Linux; macOS does not use it yet.
        std::optional<std::uint32_t> defaultBackground;

        // Called once the view can do things (see Readiness above).
        std::function<void (WebView&)> onReady;

        // Called, at most once and on the view's thread, when the browser could not be started
        // after loadedOK() had already said yes. Windows only: WebView2 makes itself on the
        // message loop, and can fail there (no runtime, a profile folder it cannot use). The
        // view never becomes ready then, so a program says so (reportStartFailure) rather than
        // leave an empty window. It is called from inside the browser's own callback: post
        // anything that shows a dialog or closes the view.
        std::function<void()> onFailed;
    };

    explicit WebView (Options options);
    ~WebView();

    WebView (const WebView&) = delete;
    WebView& operator= (const WebView&) = delete;

    // False when the platform's browser could not be made (no WebView2 Runtime, no display).
    bool loadedOK() const;
    bool isReady() const;

    // The address the program's own pages are served at, ending in "/".
    std::string homeURL() const;

    // "" (or "/") shows homeURL(); a path starting with "/" shows that page of the program's own.
    void navigate (const std::string& url);
    void setHTML (const std::string& html);

    // Runs before any script of every page shown from now on, and in the page showing now.
    void addInitScript (const std::string& script);

    using Function = std::function<cv::Value (const cv::Value& arguments)>;
    // False when the name is not a JavaScript identifier.
    bool bind (const std::string& name, Function function);

    // The answer to one call from the page. Call it once, on the view's thread, now or later; a
    // second answer, or one after the view has gone, is dropped.
    class Reply
    {
    public:
        void operator() (const cv::Value& result) const;
        void fail (const std::string& error) const;

        struct State;
        explicit Reply (std::shared_ptr<State> s) : state (std::move (s)) {}

    private:
        std::shared_ptr<State> state;
    };
    using AsyncFunction = std::function<void (const cv::Value& arguments, Reply reply)>;
    bool bindAsync (const std::string& name, AsyncFunction function);

    void unbind (const std::string& name);

    // Runs a script in the page. `done`, if given, gets the script's value (null if it was not
    // something JSON can hold), or an error's text. False when the view is not there to run it.
    using ResultCallback = std::function<void (const cv::Value& result, const std::string& error)>;
    bool evaluateJavascript (const std::string& script, ResultCallback done = {});

    // 1.0 is the page's own size.
    void setZoom (double factor);

    // The view to put into a window: an HWND on Windows, a GtkWidget* on Linux, an NSView* on macOS.
    void* nativeHandle() const;

    // Windows: whether the WebView2 Runtime is installed. Elsewhere: true.
    static bool runtimeAvailable();

    // Tells the person that `program` cannot show its window because its web view did not
    // start, where they will see it: a message box on Windows (a windowed program has no
    // console to write to), a line on standard error elsewhere.
    static void reportStartFailure (const std::string& program);

    struct Impl;

private:
    std::unique_ptr<Impl> impl;
};

} // namespace cw
