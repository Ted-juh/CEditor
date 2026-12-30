// One run through what the programs use, in three turns of the loop:
//  1. the loop (post from a thread, after, a timer), an AppWindow holding a web view, a page served
//     by the program, an init script, bound functions called from the page with their answers back
//     (one answered later), a rejected call, a script run with its result, and the keyboard focus
//     on the page once the window is in front;
//  2. a view closed before it was ready (or before its script's result came): nothing arrives after;
//     and an answer to a page the view has left is not taken by the page it went to;
//  3. two EmbeddedViews in windows they do not own, at once, one of them moved to another parent
//     without being hidden first; and on Linux one in a plain X11 window of another X connection,
//     as most hosts give, which must get the size it was given and follow the window's.
// Before any of that, and without a display: a page's request never names a file outside the
// folder its program serves (cw/PagePath.h).
// Exits 77 when there is no display (or, on Windows, no WebView2 Runtime) to do it on.

#include "cw/MessageLoop.h"
#include "cw/WebView.h"
#include "cw/AppWindow.h"
#include "cw/EmbeddedView.h"
#include "cw/PagePath.h"

#include <cv/Json.h>

#ifdef _WIN32
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <commctrl.h>
#endif

#ifdef __linux__
 #include <gtk/gtkx.h>
 #include <X11/Xlib.h>
#endif

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <optional>
#include <vector>
#include <string>
#include <thread>

namespace
{
int failures = 0;

#ifdef _WIN32
// Observe activation and the first focus handoff even before the page starts polling.
struct FocusTrace
{
    HWND frame, host;
    bool foregroundSeen = false, hostFocused = false;

    FocusTrace (void* window, void* view) : frame (static_cast<HWND> (window)), host (static_cast<HWND> (view))
    {
        for (auto hwnd : { frame, host })
            if (! SetWindowSubclass (hwnd, observe, 1, reinterpret_cast<DWORD_PTR> (this)))
                std::printf ("ceWindow: focus observation unavailable for %p\n", static_cast<void*> (hwnd));
    }

    ~FocusTrace()
    {
        for (auto hwnd : { frame, host })
            RemoveWindowSubclass (hwnd, observe, 1);
    }

    void sample() { foregroundSeen |= GetForegroundWindow() == frame; }

    static LRESULT CALLBACK observe (HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data)
    {
        auto& trace = *reinterpret_cast<FocusTrace*> (data);
        if (msg == WM_ACTIVATE || msg == WM_SETFOCUS)
        {
            trace.sample();
            if (hwnd == trace.host && msg == WM_SETFOCUS)
                trace.hostFocused = true;
        }
        return DefSubclassProc (hwnd, msg, w, l);
    }

    void report() const
    {
        const auto focus = GetFocus();
        const char* owner = ! focus ? "none" : focus == frame ? "frame" : focus == host ? "host"
                          : IsChild (host, focus) ? "browser child" : "other";
        std::printf ("ceWindow: foreground seen=%s, foreground now=%s, GetFocus()=%p (%s), host WM_SETFOCUS=%s\n",
                     foregroundSeen ? "yes" : "no", GetForegroundWindow() == frame ? "yes" : "no",
                     static_cast<void*> (focus), owner, hostFocused ? "yes" : "no");
    }
};
#endif

void check (bool condition, const char* what)
{
    std::printf ("%s %s\n", condition ? "ok  " : "FAIL", what);
    if (! condition)
        ++failures;
}

const char* const page = R"HTML(<!doctype html><meta charset=utf-8><body>cw test
<script src="script.js"></script>)HTML";

const char* const script = R"JS(
(async function () {
  var report = { init: window.initValue };
  try { report.sum = await window.add(2, 3); } catch (e) { report.sum = 'error ' + e; }
  try { await window.fails(); report.rejected = false; } catch (e) { report.rejected = String(e.message); }
  report.text = await window.echo('naïve ✓', { nested: [1, true, null] });
  report.later = await Promise.all([window.later(1), window.later(2)]);
  window.report(report);
})();
)JS";
} // namespace

std::function<void()> waitForFocus;

// Let the loop run for a while, then stop it.
void runFor (int milliseconds)
{
    cw::Timer stop (milliseconds, [] { cw::stop(); return false; });
    cw::run();
}

// A page calls, the view moves to another page that makes the same call, and the first call is
// answered only then: the answer must not be taken by the second page, whose call has the same id.
void answerAfterNavigation()
{
    cw::AppWindow window ({ 140, 140, 400, 300 });
    cw::WebView::Options options;
    options.fetchResource = [] (const std::string& path) -> std::optional<cw::Resource>
    {
        if (path != "/" && path != "/second") return std::nullopt;
        return cw::Resource { "<!doctype html><body>page<script>"
                              "window.waitForHost().then(function (t) { window.observed(t); });</script>", "text/html" };
    };
    cw::WebView view (options);
    std::vector<cw::WebView::Reply> replies;
    std::vector<std::string> observed;
    int badCalls = 0;
    bool goodCalled = false;
    view.bind ("bad", [&] (const cv::Value&) { ++badCalls; return cv::Value(); });
    view.bind ("good", [&] (const cv::Value&) { goodCalled = true; return cv::Value(); });
    view.bindAsync ("waitForHost", [&] (const cv::Value&, cw::WebView::Reply reply)
    {
        replies.push_back (reply);
        if (replies.size() == 1)
            view.navigate ("/second");
        else if (replies.size() == 2)
        {
            replies[0] (cv::Value ("first"));    // its page has gone
            replies[1] (cv::Value ("second"));
            // Calls whose ids are not whole numbers from 1 to 2^53 - 1 are dropped; the last is fine.
           #ifdef _WIN32
            const std::string post = "window.chrome.webview.postMessage";
           #else
            const std::string post = "window.webkit.messageHandlers.cw.postMessage";
           #endif
            std::string script;
            for (const char* id : { "1e300", "-1", "0", "1.5", "9007199254740992", "\"7\"" })
                script += post + "('{\"doc\":\"x\",\"id\":" + id + ",\"name\":\"bad\",\"args\":[]}');";
            script += post + "('{\"doc\":\"x\",\"id\":9007199254740991,\"name\":\"good\",\"args\":[]}');";
            view.evaluateJavascript (script);
        }
    });
    view.bind ("observed", [&] (const cv::Value& args)
    {
        observed.push_back (args.asArray().at (0).asString());
        cw::after (500, [] { cw::stop(); });   // time for a wrong answer to show as well
        return cv::Value();
    });
    window.setContent (view);
    window.setVisible (true);
    view.navigate ("");

    cw::Timer timeout (60000, [] { cw::stop(); return false; });
    cw::run();
    timeout.clear();
    std::string seen;
    for (auto& o : observed) seen += (seen.empty() ? "" : ", ") + o;
    std::printf ("     (the second page received: %s)\n", seen.c_str());
    check (observed == std::vector<std::string> { "second" }, "an answer to a page that has gone does not reach the next one");
    check (badCalls == 0 && goodCalled, "a call whose id is not a safe whole number is dropped");
}

void closedEarly (const cw::WebView::Options& options)
{
    bool resultCame = false, readyCame = false, called = false;
    {
        auto early = options;
        early.onReady = [&] (cw::WebView&) { readyCame = true; };
        cw::WebView view (early);
        view.bind ("never", [&] (const cv::Value&) { called = true; return cv::Value(); });
        view.navigate ("");
        view.evaluateJavascript ("window.never(); 1 + 1", [&] (const cv::Value&, const std::string&) { resultCame = true; });
        // WebView2 is not ready yet here; WebKitGTK is, but its script's result is still to come.
    }
    runFor (1500);
    check (! resultCame && ! called, "a view closed early gets nothing after it has gone");
    std::printf ("     (onReady %s before the close)\n", readyCame ? "came" : "did not come");
}

// The parent a host gives a plug-in's editor: its window's handle; on Linux an XEmbed socket, as
// GTK hosts give.
std::uintptr_t parentIn (cw::AppWindow& host)
{
   #ifdef __linux__
    auto* socket = gtk_socket_new();
    // A host that keeps its socket when an editor leaves it (GTK's default is to destroy it).
    g_signal_connect (socket, "plug-removed", G_CALLBACK (+[] (GtkSocket*, gpointer) -> gboolean { return TRUE; }), nullptr);
    gtk_container_add (GTK_CONTAINER (host.nativeHandle()), socket);
    gtk_widget_show_all (GTK_WIDGET (host.nativeHandle()));
    return static_cast<std::uintptr_t> (gtk_socket_get_id (GTK_SOCKET (socket)));
   #else
    return static_cast<std::uintptr_t> (host.embeddingHandle());
   #endif
}

void twoEmbedded()
{
    // Two windows stand in for a host's: the views borrow them and the loop.
    cw::AppWindow hostA ({ 80, 80, 360, 260 }), hostB ({ 480, 80, 360, 260 });
    hostA.setTitle ("host A");
    hostB.setTitle ("host B");
    hostA.setVisible (true);
    hostB.setVisible (true);
    const auto parentA = parentIn (hostA), parentB = parentIn (hostB);
    runFor (300);   // mapped, so the systems have windows to put the views in

    const auto make = [] (const std::string& name)
    {
        cw::WebView::Options options;
        options.fetchResource = [name] (const std::string& path) -> std::optional<cw::Resource>
        {
            if (path != "/") return std::nullopt;
            return cw::Resource { "<!doctype html><body>" + name + "<script>window.hello('" + name
                                      + "').then(function (t) { window.done(t); });</script>", "text/html" };
        };
        return std::make_unique<cw::EmbeddedView> (options);
    };
    auto first = make ("first"), second = make ("second");
    check (first->loadedOK() && second->loadedOK(), "two embedded views are made");

    std::vector<std::string> answers;
    std::optional<cw::WebView::Reply> keptReply;
    for (auto* embedded : { first.get(), second.get() })
    {
        embedded->view().bindAsync ("hello", [&] (const cv::Value& args, cw::WebView::Reply reply)
        {
            keptReply = reply;   // answered once now; answered again after its view has gone, below
            reply (cv::Value ("hi " + args.asArray().at (0).asString()));
        });
        embedded->view().bind ("done", [&] (const cv::Value& args)
        {
            answers.push_back (args.asArray().at (0).asString());
            if (answers.size() == 2) cw::stop();
            return cv::Value();
        });
    }

    check (first->attach (parentA, 340, 240), "a view attaches to a parent");
    check (first->attach (parentB, 340, 240), "and attaches again to another, without a hide first");
    check (second->attach (parentA, 340, 240), "a second view attaches beside it");
    first->setVisible (true);
    second->setVisible (true);
    first->view().navigate ("");
    second->view().navigate ("");

    cw::Timer timeout (60000, [] { cw::stop(); return false; });
    cw::run();
    timeout.clear();
    std::sort (answers.begin(), answers.end());
    check (answers == std::vector<std::string> { "hi first", "hi second" }, "both pages called the program and had their answers");

    first.reset();
    second.reset();
    if (keptReply)
        (*keptReply) (cv::Value ("too late"));   // dropped: its view has gone
    runFor (200);
    std::printf ("ok   a reply after its view has gone is dropped\n");
}

#ifdef __linux__
// The size of the first window inside `parent`, as the X server has it: what the host sees.
std::string childSize (Display* x, ::Window parent)
{
    XSync (x, False);
    ::Window root, up, *children = nullptr;
    unsigned count = 0;
    std::string result = "none";
    if (XQueryTree (x, parent, &root, &up, &children, &count) && count > 0)
    {
        XWindowAttributes a {};
        XGetWindowAttributes (x, children[0], &a);
        result = std::to_string (a.width) + "x" + std::to_string (a.height);
    }
    if (children != nullptr) XFree (children);
    return result;
}

// Sizes are X pixels; the page measures in GTK's logical units, pixels over its scale (GDK_SCALE).
void plainX11Parent()
{
    auto* x = XOpenDisplay (nullptr);
    if (x == nullptr)
        return;
    auto parent = XCreateSimpleWindow (x, DefaultRootWindow (x), 900, 80, 320, 200, 0, 0, 0);
    XMapWindow (x, parent);
    XSync (x, False);

    cw::WebView::Options options;
    options.fetchResource = [] (const std::string& path) -> std::optional<cw::Resource>
    {
        if (path != "/") return std::nullopt;
        return cw::Resource { "<!doctype html><body>plain<script>window.loaded(innerWidth, innerHeight);</script>", "text/html" };
    };
    cw::EmbeddedView embedded (options);
    std::string size;
    embedded.view().bind ("loaded", [&] (const cv::Value& args)
    {
        size = std::to_string (args.asArray().at (0).asInt()) + "x" + std::to_string (args.asArray().at (1).asInt());
        cw::stop();
        return cv::Value();
    });
    check (embedded.attach (parent, 320, 200), "a view attaches to a plain X11 window");
    embedded.setVisible (true);
    embedded.view().navigate ("");
    {
        cw::Timer timeout (60000, [] { cw::stop(); return false; });
        cw::run();
    }
    const int scale = std::max (1, gtk_widget_get_scale_factor (static_cast<GtkWidget*> (embedded.nativeHandle())));
    auto logical = [&] (int w, int h) { return std::to_string (w / scale) + "x" + std::to_string (h / scale); };
    std::printf ("     (at scale %d, the page in the plain window is %s, its window %s)\n", scale, size.c_str(),
                 childSize (x, parent).c_str());
    check (size == logical (320, 200), "and has the size it was given, not 1 x 1");
    check (childSize (x, parent) == "320x200", "and its window is the parent's size in pixels, at any scale");

    // The host makes its window larger; the page follows.
    XResizeWindow (x, parent, 400, 260);
    XSync (x, False);
    std::string after;
    cw::Timer poll (100, [&]
    {
        embedded.view().evaluateJavascript ("innerWidth + 'x' + innerHeight", [&] (const cv::Value& r, const std::string&)
        {
            if (r.isString()) after = r.asString();
            if (after == logical (400, 260)) cw::stop();
        });
        return true;
    });
    {
        cw::Timer timeout (10000, [] { cw::stop(); return false; });
        cw::run();
    }
    poll.clear();
    std::printf ("     (after the host's resize: the page %s, its window %s)\n", after.c_str(), childSize (x, parent).c_str());
    check (after == logical (400, 260), "and follows the window when the host resizes it");
    check (childSize (x, parent) == "400x260", "its window too, in pixels");
    embedded.detach();
    XDestroyWindow (x, parent);
    XCloseDisplay (x);
}
#endif

// A page asks for files by path; only those inside the served folder are found.
void pagePaths()
{
    namespace fs = std::filesystem;
    std::error_code error;
    const auto top = fs::temp_directory_path (error) / "cw-page-path-test";
    fs::remove_all (top, error);
    const auto root = top / "web";
    fs::create_directories (root / "assets", error);
    std::ofstream (root / "a b.js") << "1";
    std::ofstream (top / "secret.txt") << "2";

    auto found = [&] (const char* request) { return cw::fileUnderRoot (root, request).has_value(); };
    const auto script = cw::fileUnderRoot (root, "/a%20b.js?v=1#top");
    check (script && fs::is_regular_file (*script, error), "a request's file is found, its %xx decoded and its query dropped");
    check (found ("/assets/app.js"), "a file in a folder under the root is named");
    check (! found ("/") && ! found (""), "an empty path names nothing");
    check (! found ("//etc/passwd") && ! found ("/%2Fetc/passwd"), "an absolute path is refused, not joined");
    check (! found ("/../secret.txt") && ! found ("/assets/../../secret.txt") && ! found ("/%2e%2e/secret.txt"),
           "a path with .. in it is refused");
    check (! found ("/assets%5C..%5C..%5Csecret.txt") && ! found ("/%zz") && ! found ("/a%00b"), "a backslash, a NUL and a broken escape are refused");
    check (! found ("/a%FFb.js") && ! found ("/%C3") && ! found ("/%C0%AF") && ! found ("/%ED%A0%80") && found ("/caf%C3%A9.js"),
           "a name that does not decode to UTF-8 is refused, one that does is named");
   #ifdef _WIN32
    check (! found ("/C:/Windows/win.ini") && ! found ("/C:secret.txt"), "a drive name is refused");
   #else
    fs::create_symlink (top / "secret.txt", root / "link.txt", error);
    if (! error)
        check (! found ("/link.txt"), "a link out of the root is not followed");
   #endif

    check (cw::sameOrigin ("http://localhost:5173", "http://localhost:5173/editor.html")
           && ! cw::sameOrigin ("http://localhost:5173", "http://localhost:5173.example.com/")
           && ! cw::sameOrigin ("", "https://example.com/"), "only the dev server's own pages are its origin");
    check (cw::sameOrigin ("http://localhost:5173", "blob:http://localhost:5173/0b1c")
           && ! cw::sameOrigin ("http://localhost:5173", "blob:https://example.com/0b1c"),
           "a file one of its pages made to save is the dev server's, another site's is not");
    fs::remove_all (top, error);
}

int main()
{
    pagePaths();
    if (failures != 0)
        return 1;
    if (! cw::initialise())
    {
        std::printf ("no display: skipped\n");
        return 77;
    }
    if (! cw::WebView::runtimeAvailable())
    {
        std::printf ("no web view runtime: skipped\n");
        return 77;
    }

    bool posted = false, afterRan = false;
    int ticks = 0;
    std::thread ([&] { cw::post ([&] { posted = true; }); }).join();
    cw::after (10, [&] { afterRan = true; });
    cw::Timer timer (5, [&] { return ++ticks < 3; });

    cw::AppWindow window ({ 100, 100, 480, 320 });
    window.setTitle ("cw test");
    window.setMinimumSize (200, 150);
    window.setResizable (true);

    cw::WebView::Options options;
    options.fetchResource = [] (const std::string& path) -> std::optional<cw::Resource>
    {
        if (path == "/" || path == "/index.html") return cw::Resource { page, "text/html" };
        if (path == "/script.js") return cw::Resource { script, "text/javascript" };
        return std::nullopt;
    };
    cw::WebView view (options);
    check (view.loadedOK(), "the web view is made");
    if (! view.loadedOK())
        return 1;

    view.addInitScript ("window.initValue = 42;");
    view.bind ("add", [] (const cv::Value& args)
    {
        return cv::Value (args.asArray().at (0).asInt() + args.asArray().at (1).asInt());
    });
    view.bind ("fails", [] (const cv::Value&) -> cv::Value { throw std::runtime_error ("refused"); });
    view.bind ("echo", [] (const cv::Value& args) { return cv::Value (cv::write (args)); });
    // Answered from the loop, the second call first: each answer finds its own call by its id.
    view.bindAsync ("later", [] (const cv::Value& args, cw::WebView::Reply reply)
    {
        const auto n = args.asArray().at (0).asInt();
        cw::after (n == 1 ? 60 : 10, [reply, n] { reply (cv::Value (n * 10)); });
    });
    view.bind ("report", [&] (const cv::Value& args)
    {
        const auto& r = args.asArray().at (0);
        std::printf ("report: %s\n", cv::write (r).c_str());
        auto* init = r.find ("init");
        check (init != nullptr && init->isInt() && init->asInt() == 42, "the init script ran before the page");
        auto* sum = r.find ("sum");
        check (sum != nullptr && sum->isInt() && sum->asInt() == 5, "a bound function answers the page");
        auto* rejected = r.find ("rejected");
        check (rejected != nullptr && rejected->isString() && rejected->asString() == "refused", "a throw rejects the page's call");
        auto* text = r.find ("text");
        check (text != nullptr && text->isString() && text->asString() == R"(["naïve ✓",{"nested":[1,true,null]}])",
               "arguments arrive as JSON");
        auto* later = r.find ("later");
        check (later != nullptr && cv::write (*later) == "[10,20]", "answers given later reach their own calls");
        view.evaluateJavascript ("({ a: 1 + 2, b: 'x' })", [&] (const cv::Value& result, const std::string& error)
        {
            auto* a = result.find ("a");
            check (error.empty() && a != nullptr && a->isNumber() && a->asNumber() == 3, "a script's result comes back");
            waitForFocus();
        });
        return cv::Value();
    });
    // The keyboard goes to the page once its window is in front.
   #ifdef _WIN32
    FocusTrace trace (window.nativeHandle(), view.nativeHandle());
   #endif
    int tries = 0;
    cw::Timer focusPoll;
    waitForFocus = [&]
    {
        window.toFront();
        focusPoll = cw::Timer (100, [&]
        {
            view.evaluateJavascript ("document.hasFocus()", [&] (const cv::Value& result, const std::string&)
            {
                if (! focusPoll.isRunning())
                    return;
               #ifdef _WIN32
                trace.sample();
               #endif
                if ((result.isBool() && result.asBool()) || ++tries > 50)
                {
                    focusPoll.clear();
                   #ifdef _WIN32
                    if (! result.isBool() || ! result.asBool())
                        trace.report();
                   #endif
                    check (result.isBool() && result.asBool(), "the page has the keyboard when its window is in front");
                    cw::stop();
                }
            });
            return true;
        });
    };

    window.setContent (view);
    window.setVisible (true);
    view.navigate ("");

    bool timedOut = false;
    cw::Timer timeout (60000, [&] { timedOut = true; cw::stop(); return false; });
    cw::run();
    timeout.clear();

    check (! timedOut, "the page reported within a minute");
    check (posted, "post from another thread runs on the main thread");
    check (afterRan, "after runs once");
    check (ticks == 3, "a timer stops when its tick says so");
    const auto b = window.getBounds();
    check (b.width > 0 && b.height > 0, "the window has bounds");

    closedEarly (options);
    answerAfterNavigation();
   #ifdef __linux__
    plainX11Parent();
   #endif
    twoEmbedded();
    std::printf ("%s\n", failures == 0 ? "all passed" : "failed");
    return failures == 0 ? 0 : 1;
}
