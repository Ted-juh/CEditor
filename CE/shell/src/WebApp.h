// WebApp.h — a program's window: a choc window holding a choc web view that shows the program's
// page (Modus Operandi plan, steps 3 and 9; INFOrmant and Interrogator both use it).
//
// The page asks with window.<callName>(command, argument) and the program's handler answers. The
// page's files are built into the program (WebResources.h); <PROGRAM>_WEB_ROOT serves them from a
// folder instead, while working on the page. <PROGRAM>_DEBUG opens the web view's developer tools,
// and <PROGRAM>_LOG=1 writes log() lines to stderr. MIDI goes to the page every 30 ms through a
// PageDelivery, once the page has said it is listening.
//
// Header-only, because it includes choc's window, and only a program's main file should: on
// Linux that brings in GTK.

#pragma once

#include "PageDelivery.h"
#include "Program.h"
#include "WebResources.h"

// The message loop first: on Linux it brings in GTK, which choc's window header uses without including.
#include <choc/gui/choc_MessageLoop.h>
#include <choc/gui/choc_DesktopWindow.h>
#include <choc/gui/choc_WebView.h>
#include <choc/text/choc_JSON.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <sstream>
#include <string>

namespace moshell
{

class WebApp
{
public:
    struct Options
    {
        std::string title;              // the window's title
        std::string page;               // "/informant.html": what the web view opens
        std::string callName;           // "informant_call": the function the page calls
        int width = 980, height = 640;
        int minWidth = 520, minHeight = 360;
    };

    using Handler = std::function<choc::value::Value (const std::string& command, const choc::value::ValueView& argument)>;

    /** Opens the window. `closed` runs when the person closes it. Check failedToStart() after. */
    WebApp (Options o, Handler h, std::function<void()> closed)
        : options (std::move (o)), handler (std::move (h))
    {
        if (auto root = environment ("_WEB_ROOT"); ! root.empty())
            webRootOnDisk = std::filesystem::path (root);

        window = std::make_unique<choc::ui::DesktopWindow> (choc::ui::Bounds { 80, 80, options.width, options.height });
        window->setWindowTitle (options.title);
        window->setResizable (true);
        window->setMinimumSize (options.minWidth, options.minHeight);
        window->windowClosed = std::move (closed);

        choc::ui::WebView::Options webOptions;
        webOptions.enableDebugMode = ! environment ("_DEBUG").empty();
        webOptions.fetchResource = [this] (const std::string& path) { return fetch (path); };
        webview = std::make_unique<choc::ui::WebView> (webOptions);

        bool works = webview->loadedOK();
       #if defined(_WIN32)
        works = works && webView2RuntimeIsInstalled();
       #endif
        if (! works)
        {
            // A window with nothing in it would say nothing, so say why, and stop.
           #if defined(_WIN32)
            auto text = widen (program().name + " needs the Microsoft Edge WebView2 Runtime, and could not start it.\n\n"
                               "Windows 11 has it. On Windows 10, install the \"Evergreen\" runtime from "
                               "https://developer.microsoft.com/microsoft-edge/webview2/ and start "
                               + program().name + " again.");
            MessageBoxW (nullptr, text.c_str(), widen (program().name).c_str(), MB_OK | MB_ICONERROR);
           #else
            std::fprintf (stderr, "%s could not create its web view, so it cannot show its window.\n", program().name.c_str());
           #endif
            failed = true;
            return;
        }

        webview->bind (options.callName, [this] (const choc::value::ValueView& args) -> choc::value::Value
        {
            try
            {
                auto command = args.size() > 0 ? args[0].getWithDefault<std::string> ({}) : std::string();
                auto argument = args.size() > 1 ? choc::value::Value (args[1]) : choc::value::Value();
                return handler (command, argument);
            }
            catch (const std::exception& e)
            {
                return choc::json::create ("error", std::string (e.what()));
            }
        });

        window->setContent (webview->getViewHandle());
        window->setVisible (true);
    }

    ~WebApp()
    {
        batchTimer.clear();
        webview.reset();
        window.reset();
    }

    bool failedToStart() const      { return failed; }

    /** Hands the page what the delivery holds, every 30 ms, from now on. */
    void deliverEvery30ms (PageDelivery& delivery)
    {
        batchTimer = choc::messageloop::Timer (30, [this, &delivery]
        {
            if (auto script = delivery.takeScript(); ! script.empty())
                evaluate (script);
            return true;
        });
    }

    void evaluate (const std::string& script)
    {
        if (webview)
            webview->evaluateJavascript (script);
    }

    /** Calls window.<function>(value) on the page, if the page has defined it. */
    void callPage (const std::string& function, const choc::value::ValueView& value)
    {
        evaluate ("window." + function + " && window." + function + "(" + choc::json::toString (value) + ")");
    }

    std::optional<choc::ui::Bounds> bounds() const
    {
        if (window)
            return window->getBounds();
        return {};
    }

    /** <PROGRAM>_LOG=1 writes these lines to stderr. */
    static void log (const std::string& text)
    {
        static const bool enabled = ! environment ("_LOG").empty();
        if (enabled)
            std::fprintf (stderr, "[%s] %s\n", program().name.c_str(), text.c_str());
    }

    /** The value of <PROGRAM><suffix>, or empty. */
    static std::string environment (const std::string& suffix)
    {
        const char* value = std::getenv ((program().environment + suffix).c_str());
        return value != nullptr ? std::string (value) : std::string();
    }

    static std::string mimeTypeFor (const std::filesystem::path& file)
    {
        auto ext = file.extension().string();
        if (ext == ".html") return "text/html";
        if (ext == ".js" || ext == ".mjs") return "text/javascript";
        if (ext == ".css") return "text/css";
        if (ext == ".svg") return "image/svg+xml";
        if (ext == ".png") return "image/png";
        if (ext == ".json") return "application/json";
        if (ext == ".woff2") return "font/woff2";
        return "application/octet-stream";
    }

private:
    std::optional<choc::ui::WebView::Options::Resource> fetch (const std::string& requested)
    {
        auto path = requested.empty() || requested == "/" ? options.page : requested;
        if (auto query = path.find_first_of ("?#"); query != std::string::npos)
            path.resize (query);

        if (! webRootOnDisk.empty())
        {
            auto relative = std::filesystem::path (path.substr (1)).lexically_normal();
            if (relative.empty() || *relative.begin() == "..")
                return {};
            std::ifstream in (webRootOnDisk / relative, std::ios::binary);
            if (! in)
                return {};
            std::stringstream bytes;
            bytes << in.rdbuf();
            return choc::ui::WebView::Options::Resource (bytes.str(), mimeTypeFor (relative));
        }

        for (auto& r : webResources())
            if (path == r.path)
                return choc::ui::WebView::Options::Resource (std::string_view (reinterpret_cast<const char*> (r.data), r.size), r.mimeType);

        return {};
    }

   #if defined(_WIN32)
    static std::wstring widen (const std::string& utf8)
    {
        if (utf8.empty())
            return {};
        auto size = MultiByteToWideChar (CP_UTF8, 0, utf8.data(), (int) utf8.size(), nullptr, 0);
        std::wstring wide ((size_t) size, L'\0');
        MultiByteToWideChar (CP_UTF8, 0, utf8.data(), (int) utf8.size(), wide.data(), size);
        return wide;
    }

    /** Whether the WebView2 Runtime is installed. choc starts WebView2 without waiting for it, so a
        missing runtime would otherwise give a window that never fills. This asks the loader choc
        builds in, with WebView2's own GetAvailableCoreWebView2BrowserVersionString. */
    static bool webView2RuntimeIsInstalled()
    {
        auto loader = choc::ui::getWebview2LoaderDLL();
        if (! loader)
            return false;
        using GetVersionFn = HRESULT (STDAPICALLTYPE*) (PCWSTR, LPWSTR*);
        auto getVersion = reinterpret_cast<GetVersionFn> (loader.findFunction ("GetAvailableCoreWebView2BrowserVersionString"));
        if (getVersion == nullptr)
            return false;
        LPWSTR version = nullptr;
        const bool found = SUCCEEDED (getVersion (nullptr, &version)) && version != nullptr && *version != 0;
        CoTaskMemFree (version);
        return found;
    }
   #endif

    Options options;
    Handler handler;
    std::filesystem::path webRootOnDisk;
    std::unique_ptr<choc::ui::DesktopWindow> window;
    std::unique_ptr<choc::ui::WebView> webview;
    choc::messageloop::Timer batchTimer;
    bool failed = false;
};

} // namespace moshell
