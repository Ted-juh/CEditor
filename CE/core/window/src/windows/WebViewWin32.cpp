// cw::WebView on Windows: WebView2 (Microsoft's SDK, CE/thirdparty/webview2), written from its
// documentation.
//
// The view is a window of our own (a "host"), which the browser's controller is made inside and
// which keeps the controller its size. A cw::AppWindow takes the host as its content; a plug-in makes
// it a child of the host application's window. WebView2 makes its environment and controller on
// the message loop, so the view is ready a moment after the constructor (WebViewImpl.h keeps the
// calls made before then).
//
// The program's pages are served at https://cw.localhost/: a filter on that address hands every
// request for it to Options::fetchResource, before anything goes to the network. The page sends
// with window.chrome.webview.postMessage(text).

#include "../WebViewImpl.h"
#include "Win32.h"

#include <cv/Json.h>

#include <objbase.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <WebView2.h>

#include <atomic>
#include <cwchar>
#include <type_traits>

namespace cw
{

namespace
{
const wchar_t* const hostClass = L"cw.webview";
const char* const homeAddress = "https://cw.localhost/";

// A COM pointer: releases what it holds.
template <typename T>
struct Com
{
    T* p = nullptr;
    Com() = default;
    Com (const Com&) = delete;
    Com& operator= (const Com&) = delete;
    ~Com() { reset(); }
    void reset() { if (p != nullptr) { p->Release(); p = nullptr; } }
    T** put() { reset(); return &p; }
    void set (T* value) { if (value != nullptr) value->AddRef(); reset(); p = value; }
    T* operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }
};

// A WebView2 completion or event handler that calls a function.
template <typename Interface, typename... Args>
class Handler final : public Interface
{
public:
    Handler (REFIID iidIn, std::function<HRESULT (Args...)> f) : iid (iidIn), function (std::move (f)) {}

    ULONG STDMETHODCALLTYPE AddRef() override { return ++references; }
    ULONG STDMETHODCALLTYPE Release() override
    {
        const auto left = --references;
        if (left == 0)
            delete this;
        return left;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface (REFIID asked, void** result) override
    {
        if (result == nullptr)
            return E_POINTER;
        if (IsEqualIID (asked, IID_IUnknown) || IsEqualIID (asked, iid))
        {
            *result = static_cast<Interface*> (this);
            AddRef();
            return S_OK;
        }
        *result = nullptr;
        return E_NOINTERFACE;
    }
    HRESULT STDMETHODCALLTYPE Invoke (Args... args) override { return function ? function (args...) : S_OK; }

private:
    std::atomic<ULONG> references { 1 };
    IID iid;
    std::function<HRESULT (Args...)> function;
};

// Calls `use` with a new handler, then lets go of our reference (WebView2 keeps its own).
template <typename Interface, typename... Args, typename Use>
HRESULT withHandler (REFIID iid, std::type_identity_t<std::function<HRESULT (Args...)>> function, Use&& use)
{
    auto* handler = new Handler<Interface, Args...> (iid, std::move (function));
    const HRESULT result = use (handler);
    handler->Release();
    return result;
}

// --- The loader: linked in (MSVC), or WebView2Loader.dll (others). -----------------------------
//
// Builds that cannot link Microsoft's static loader (MinGW) carry the DLL's bytes inside the
// program (WebView2LoaderData.cpp, made by CMake), so a program or a plug-in stays one file: the
// exporter copies a CLAP or a standalone as a single file. A WebView2Loader.dll beside the module
// wins, so a newer loader can be dropped in; otherwise the carried copy is written once, under
// %LOCALAPPDATA%\CONspire\WebView2\Loader\<size>-<hash>, and loaded from there.

using CreateEnvironmentFunction = HRESULT (STDAPICALLTYPE*) (PCWSTR, PCWSTR, ICoreWebView2EnvironmentOptions*,
                                                              ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler*);
using VersionFunction = HRESULT (STDAPICALLTYPE*) (PCWSTR, LPWSTR*);

struct Loader
{
    CreateEnvironmentFunction createEnvironment = nullptr;
    VersionFunction version = nullptr;
};

#if ! defined (CW_WEBVIEW2_STATIC)
} // namespace
} // namespace cw
extern "C" const unsigned char cwWebView2Loader[];
extern "C" const unsigned long long cwWebView2LoaderSize;
namespace cw
{
namespace
{

HMODULE besideModule()
{
    wchar_t path[MAX_PATH] {};
    if (GetModuleFileNameW (win32::thisModule(), path, MAX_PATH) == 0)
        return nullptr;
    PathRemoveFileSpecW (path);
    PathAppendW (path, L"WebView2Loader.dll");
    return GetFileAttributesW (path) == INVALID_FILE_ATTRIBUTES ? nullptr : LoadLibraryW (path);
}

HMODULE carriedCopy()
{
    if (cwWebView2LoaderSize == 0)
        return nullptr;
    wchar_t localData[MAX_PATH] {};
    if (GetEnvironmentVariableW (L"LOCALAPPDATA", localData, MAX_PATH) == 0)
        return nullptr;
    // FNV-1a of the bytes: a different loader gets a folder of its own.
    unsigned long long hash = 14695981039346656037ull;
    for (unsigned long long i = 0; i < cwWebView2LoaderSize; ++i)
        hash = (hash ^ cwWebView2Loader[i]) * 1099511628211ull;
    wchar_t name[64] {};
    swprintf (name, 64, L"%llu-%016llx", cwWebView2LoaderSize, hash);
    const std::wstring folder = std::wstring (localData) + L"\\CONspire\\WebView2\\Loader\\" + name;
    const std::wstring file = folder + L"\\WebView2Loader.dll";

    WIN32_FILE_ATTRIBUTE_DATA there {};
    const bool present = GetFileAttributesExW (file.c_str(), GetFileExInfoStandard, &there)
                         && ((static_cast<unsigned long long> (there.nFileSizeHigh) << 32) | there.nFileSizeLow) == cwWebView2LoaderSize;
    if (! present)
    {
        SHCreateDirectoryExW (nullptr, folder.c_str(), nullptr);
        // Written beside, then moved into place: another process may be loading it at the same time.
        const std::wstring partial = file + L"." + std::to_wstring (GetCurrentProcessId()) + L".part";
        HANDLE out = CreateFileW (partial.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (out == INVALID_HANDLE_VALUE)
            return nullptr;
        DWORD written = 0;
        const bool ok = WriteFile (out, cwWebView2Loader, static_cast<DWORD> (cwWebView2LoaderSize), &written, nullptr)
                        && written == cwWebView2LoaderSize;
        CloseHandle (out);
        if (! ok || ! MoveFileExW (partial.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING))
            DeleteFileW (partial.c_str());
    }
    return LoadLibraryW (file.c_str());
}
#endif

const Loader& loader()
{
    static const Loader found = []
    {
        Loader l;
       #if defined (CW_WEBVIEW2_STATIC)
        l.createEnvironment = &CreateCoreWebView2EnvironmentWithOptions;
        l.version = &GetAvailableCoreWebView2BrowserVersionString;
       #else
        HMODULE library = besideModule();
        if (library == nullptr)
            library = carriedCopy();
        if (library != nullptr)
        {
            l.createEnvironment = reinterpret_cast<CreateEnvironmentFunction> (
                reinterpret_cast<void*> (GetProcAddress (library, "CreateCoreWebView2EnvironmentWithOptions")));
            l.version = reinterpret_cast<VersionFunction> (
                reinterpret_cast<void*> (GetProcAddress (library, "GetAvailableCoreWebView2BrowserVersionString")));
        }
       #endif
        return l;
    }();
    return found;
}

std::wstring defaultDataFolder()
{
    wchar_t localData[MAX_PATH] {};
    if (GetEnvironmentVariableW (L"LOCALAPPDATA", localData, MAX_PATH) == 0)
        return {};
    wchar_t program[MAX_PATH] {};
    GetModuleFileNameW (nullptr, program, MAX_PATH);
    std::wstring name = PathFindFileNameW (program);
    if (auto dot = name.rfind (L'.'); dot != std::wstring::npos)
        name.resize (dot);
    return std::wstring (localData) + L"\\CONspire\\WebView2\\" + (name.empty() ? std::wstring (L"program") : name);
}

std::string narrowAndFree (LPWSTR text)
{
    auto result = win32::narrow (text);
    CoTaskMemFree (text);
    return result;
}

struct Win32View final : WebView::Impl
{
    HWND host = nullptr;
    bool comStarted = false;
    Com<ICoreWebView2Environment> environment;
    Com<ICoreWebView2Controller> controller;
    Com<ICoreWebView2> web;

    Win32View (WebView& o, WebView::Options opts) : Impl (o, std::move (opts))
    {
        // WebView2 needs a single-threaded apartment; a program has one from cw::initialise, and a
        // plug-in's host has one on its editor's thread. Only if there was none is one made here,
        // and given back when the view goes.
        comStarted = CoInitializeEx (nullptr, COINIT_APARTMENTTHREADED) == S_OK;

        const auto& load = loader();
        if (load.createEnvironment == nullptr)
            return;

        static const bool registered = []
        {
            WNDCLASSEXW windowClass {};
            windowClass.cbSize = sizeof (windowClass);
            windowClass.lpfnWndProc = proc;
            windowClass.hInstance = win32::thisModule();
            windowClass.hCursor = LoadCursorW (nullptr, IDC_ARROW);
            windowClass.lpszClassName = hostClass;
            return RegisterClassExW (&windowClass) != 0;
        }();
        (void) registered;

        host = CreateWindowExW (0, hostClass, L"", WS_POPUP | WS_CLIPCHILDREN, 0, 0, 640, 480, nullptr, nullptr,
                                win32::thisModule(), nullptr);
        if (host == nullptr)
            return;
        SetWindowLongPtrW (host, GWLP_USERDATA, reinterpret_cast<LONG_PTR> (this));

        const auto folder = options.dataFolder.empty() ? defaultDataFolder() : win32::wide (options.dataFolder);
        auto token = alive;
        const HRESULT started = withHandler<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler, HRESULT, ICoreWebView2Environment*> (
            IID_ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler,
            [this, token] (HRESULT result, ICoreWebView2Environment* made) -> HRESULT
            {
                if (! *token)
                    return S_OK;
                if (FAILED (result) || made == nullptr)
                    return S_OK;   // stays not ready: loadedOK() was true, but nothing will show
                environment.set (made);
                return makeController();
            },
            [&] (ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler* handler)
            {
                return load.createEnvironment (nullptr, folder.empty() ? nullptr : folder.c_str(), nullptr, handler);
            });
        created = SUCCEEDED (started);
    }

    ~Win32View() override
    {
        *alive = false;
        if (controller)
            controller->Close();
        web.reset();
        controller.reset();
        environment.reset();
        if (host != nullptr)
        {
            SetWindowLongPtrW (host, GWLP_USERDATA, 0);
            DestroyWindow (host);
        }
        if (comStarted)
            CoUninitialize();
    }

    HRESULT makeController()
    {
        auto token = alive;
        return withHandler<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler, HRESULT, ICoreWebView2Controller*> (
            IID_ICoreWebView2CreateCoreWebView2ControllerCompletedHandler,
            [this, token] (HRESULT result, ICoreWebView2Controller* made) -> HRESULT
            {
                if (! *token)
                {
                    // The view was closed before its browser came: close the browser too.
                    if (SUCCEEDED (result) && made != nullptr)
                        made->Close();
                    return S_OK;
                }
                if (FAILED (result) || made == nullptr)
                    return S_OK;
                controller.set (made);
                if (FAILED (controller->get_CoreWebView2 (web.put())) || ! web)
                    return S_OK;
                setUp();
                becameReady();
                return S_OK;
            },
            [&] (ICoreWebView2CreateCoreWebView2ControllerCompletedHandler* handler)
            {
                return environment->CreateCoreWebView2Controller (host, handler);
            });
    }

    void setUp()
    {
        Com<ICoreWebView2Settings> settings;
        if (SUCCEEDED (web->get_Settings (settings.put())) && settings)
        {
            settings->put_AreDevToolsEnabled (options.developerTools ? TRUE : FALSE);
            settings->put_AreDefaultContextMenusEnabled (options.developerTools ? TRUE : FALSE);
            settings->put_IsStatusBarEnabled (FALSE);
        }

        const auto filter = win32::wide (std::string (homeAddress) + "*");
        web->AddWebResourceRequestedFilter (filter.c_str(), COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);

        EventRegistrationToken registration {};
        auto token = alive;
        withHandler<ICoreWebView2WebResourceRequestedEventHandler, ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs*> (
            IID_ICoreWebView2WebResourceRequestedEventHandler,
            [this, token] (ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs* args) -> HRESULT
            {
                if (*token)
                    serve (args);
                return S_OK;
            },
            [&] (ICoreWebView2WebResourceRequestedEventHandler* handler) { return web->add_WebResourceRequested (handler, &registration); });

        withHandler<ICoreWebView2WebMessageReceivedEventHandler, ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs*> (
            IID_ICoreWebView2WebMessageReceivedEventHandler,
            [this, token] (ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT
            {
                LPWSTR text = nullptr;
                if (*token && SUCCEEDED (args->TryGetWebMessageAsString (&text)) && text != nullptr)
                    receive (narrowAndFree (text));
                return S_OK;
            },
            [&] (ICoreWebView2WebMessageReceivedEventHandler* handler) { return web->add_WebMessageReceived (handler, &registration); });

        withHandler<ICoreWebView2NavigationStartingEventHandler, ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs*> (
            IID_ICoreWebView2NavigationStartingEventHandler,
            [this, token] (ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT
            {
                if (! *token || ! options.allowNavigation)
                    return S_OK;
                LPWSTR uri = nullptr;
                if (FAILED (args->get_Uri (&uri)) || uri == nullptr)
                    return S_OK;
                const auto url = narrowAndFree (uri);
                if (url.rfind (homeAddress, 0) != 0 && url.rfind ("about:", 0) != 0 && url.rfind ("data:", 0) != 0
                    && ! options.allowNavigation (url))
                    args->put_Cancel (TRUE);
                return S_OK;
            },
            [&] (ICoreWebView2NavigationStartingEventHandler* handler) { return web->add_NavigationStarting (handler, &registration); });

        web->AddScriptToExecuteOnDocumentCreated (win32::wide (bootstrapScript ("window.chrome.webview.postMessage(text)")).c_str(), nullptr);
        resize();
        controller->put_IsVisible (TRUE);
    }

    void serve (ICoreWebView2WebResourceRequestedEventArgs* args)
    {
        Com<ICoreWebView2WebResourceRequest> request;
        LPWSTR uri = nullptr;
        if (FAILED (args->get_Request (request.put())) || ! request || FAILED (request->get_Uri (&uri)) || uri == nullptr)
            return;
        const auto path = pathUnder (homeAddress, narrowAndFree (uri));
        std::optional<Resource> found;
        if (! path.empty() && options.fetchResource)
            found = options.fetchResource (path);

        Com<ICoreWebView2WebResourceResponse> response;
        if (found)
        {
            Com<IStream> stream;
            stream.p = SHCreateMemStream (reinterpret_cast<const BYTE*> (found->data.data()), static_cast<UINT> (found->data.size()));
            const auto headers = win32::wide ("Content-Type: " + mimeTypeOrDefault (found->mimeType) + "\r\nAccess-Control-Allow-Origin: *");
            environment->CreateWebResourceResponse (stream.p, 200, L"OK", headers.c_str(), response.put());
        }
        else
            environment->CreateWebResourceResponse (nullptr, 404, L"Not Found", L"", response.put());
        if (response)
            args->put_Response (response.p);
    }

    void resize()
    {
        if (! controller)
            return;
        RECT inside {};
        GetClientRect (host, &inside);
        controller->put_Bounds (inside);
    }

    static LRESULT CALLBACK proc (HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
    {
        auto* self = reinterpret_cast<Win32View*> (GetWindowLongPtrW (hwnd, GWLP_USERDATA));
        if (self != nullptr)
        {
            if (message == WM_SIZE)
            {
                self->resize();
                return 0;
            }
            if (message == WM_SETFOCUS && self->controller)
            {
                self->controller->MoveFocus (COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
                return 0;
            }
            if (message == WM_SHOWWINDOW && self->controller)
                self->controller->put_IsVisible (wParam != 0 ? TRUE : FALSE);
            if (message == win32::parentMovedMessage() && self->controller)
            {
                self->controller->NotifyParentWindowPositionChanged();
                return 0;
            }
        }
        return DefWindowProcW (hwnd, message, wParam, lParam);
    }

    // --- WebView::Impl ---

    void navigateTo (const std::string& url) override { web->Navigate (win32::wide (url).c_str()); }
    void showHTML (const std::string& html) override { web->NavigateToString (win32::wide (html).c_str()); }

    void addScript (const std::string& script) override
    {
        web->AddScriptToExecuteOnDocumentCreated (win32::wide (script).c_str(), nullptr);
    }

    void run (const std::string& script, WebView::ResultCallback done) override
    {
        if (! done)
        {
            web->ExecuteScript (win32::wide (script).c_str(), nullptr);
            return;
        }
        auto token = alive;
        withHandler<ICoreWebView2ExecuteScriptCompletedHandler, HRESULT, LPCWSTR> (
            IID_ICoreWebView2ExecuteScriptCompletedHandler,
            [token, done = std::move (done)] (HRESULT result, LPCWSTR json) -> HRESULT
            {
                if (! *token)
                    return S_OK;
                if (FAILED (result))
                {
                    done ({}, "The script failed.");
                    return S_OK;
                }
                cv::Value value;
                try { value = cv::parse (win32::narrow (json)); } catch (...) {}
                done (value, {});
                return S_OK;
            },
            [&] (ICoreWebView2ExecuteScriptCompletedHandler* handler) { return web->ExecuteScript (win32::wide (script).c_str(), handler); });
    }

    void zoom (double factor) override { if (controller) controller->put_ZoomFactor (factor); }
    void* handle() const override { return host; }
    std::string home() const override { return homeAddress; }
};
} // namespace

WebView::WebView (Options options) : impl (std::make_unique<Win32View> (*this, std::move (options)))
{
}

bool WebView::runtimeAvailable()
{
    const auto& load = loader();
    if (load.version == nullptr)
        return false;
    LPWSTR version = nullptr;
    const bool found = SUCCEEDED (load.version (nullptr, &version)) && version != nullptr && *version != 0;
    CoTaskMemFree (version);
    return found;
}

} // namespace cw
