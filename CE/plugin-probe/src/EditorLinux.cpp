// The editor's page on Linux: in the host's process where GTK 3 can be, else in a helper process.
//
// GTK 2 and GTK 3 cannot live in one process: they share GLib's type system and the names of
// their types and functions, and GTK 3 starting in a GTK 2 host (Ardour 8) stops at "cannot
// register existing type 'GdkDisplay'". So the plug-in binary links neither GTK nor WebKitGTK; the
// in-process editor is a module beside it (conspire-editor-gtk.so), loaded only when an editor
// opens in a host without GTK 2. Loading or scanning the plug-in touches no GTK at all.
//
// In a GTK 2 host (or with CONSPIRE_EDITOR_OUT_OF_PROCESS=1, in any host), the program
// conspire-editor beside the plug-in shows the page instead, in a GtkPlug inside the host's X11
// window as the in-process editor does, and the two talk over a socket pair (EditorPipe.h). A
// thread of the plug-in's reads it: it answers the page's requests for the plug-in's own pages
// there and then, and keeps everything else for pump(), on the host's UI thread.
//
// Lifetimes. The helper exits when its socket closes: when the editor closes and when the host
// dies. Closing the editor does not wait on the helper; one that has not gone a second later is
// killed. When the helper dies, the socket says so, the editor shows nothing, and the plug-in goes on.

#include "EditorView.h"
#include "EditorPipe.h"

#include <cv/Json.h>

#include <dlfcn.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <thread>

extern char** environ;

namespace probe
{
namespace
{
// The folder this plug-in's binary is in, with its '/'.
std::string ownFolder()
{
    Dl_info info {};
    if (!dladdr (reinterpret_cast<void*> (&ownFolder), &info) || !info.dli_fname) return {};
    std::string path = info.dli_fname;
    const auto slash = path.rfind ('/');
    return slash == std::string::npos ? std::string ("./") : path.substr (0, slash + 1);
}

// Whether GTK 2 is in this process. Asks the loader only: nothing here may start a GTK.
bool hostHasGtk2()
{
    if (void* gtk2 = dlopen ("libgtk-x11-2.0.so.0", RTLD_LAZY | RTLD_NOLOAD))
    {
        dlclose (gtk2);
        return true;
    }
    if (const auto* major = static_cast<const unsigned*> (dlsym (RTLD_DEFAULT, "gtk_major_version")))
        return *major == 2;
    return false;
}

bool forcedOutOfProcess()
{
    const char* value = std::getenv ("CONSPIRE_EDITOR_OUT_OF_PROCESS");
    return value && *value && std::strcmp (value, "0") != 0;
}

using MakeLocal = EditorView* (*) (const EditorView::Fetch*);

// The in-process editor's module, loaded once and kept (GTK and WebKit are not for unloading).
MakeLocal localModule()
{
    static MakeLocal make = [] () -> MakeLocal
    {
        const auto path = ownFolder() + "conspire-editor-gtk.so";
        void* module = dlopen (path.c_str(), RTLD_NOW | RTLD_LOCAL | RTLD_NODELETE);
        if (!module)
        {
            std::fprintf (stderr, "[editor] %s\n", dlerror());
            return nullptr;
        }
        return reinterpret_cast<MakeLocal> (dlsym (module, "conspireEditorLocal"));
    }();
    return make;
}

struct RemoteView final : EditorView
{
    Fetch fetch;
    int fd = -1;
    pid_t pid = -1;
    std::thread reader;
    std::unique_ptr<pipe::Writer> writer;
    std::atomic<bool> closing { false };

    std::mutex lock;
    std::condition_variable arrived;
    std::deque<pipe::Message> inbox;
    bool dead = false;

    std::map<std::string, Function> functions;
    std::uint64_t plug = 0;

    explicit RemoteView (Fetch f) : fetch (std::move (f)) {}

    bool start (const std::string& program)
    {
        int ends[2];
        if (socketpair (AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, ends) != 0) return false;
        posix_spawn_file_actions_t files;
        posix_spawn_file_actions_init (&files);
        posix_spawn_file_actions_adddup2 (&files, ends[1], 0);   // dup2 clears close-on-exec
        // The host's signal mask and handlers are not the helper's.
        posix_spawnattr_t attributes;
        posix_spawnattr_init (&attributes);
        sigset_t none, all;
        sigemptyset (&none);
        sigfillset (&all);
        posix_spawnattr_setsigmask (&attributes, &none);
        posix_spawnattr_setsigdefault (&attributes, &all);
        posix_spawnattr_setflags (&attributes, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF);
        std::string resources = fetch ? "--resources" : "--html";
        char* arguments[] = { const_cast<char*> (program.c_str()), resources.data(), nullptr };
        const int failed = posix_spawn (&pid, program.c_str(), &files, &attributes, arguments, environ);
        posix_spawnattr_destroy (&attributes);
        posix_spawn_file_actions_destroy (&files);
        close (ends[1]);
        if (failed != 0)
        {
            std::fprintf (stderr, "[editor] cannot start %s: %s\n", program.c_str(), std::strerror (failed));
            close (ends[0]);
            pid = -1;
            return false;
        }
        fd = ends[0];
        writer = std::make_unique<pipe::Writer> (fd);
        reader = std::thread ([this] { read(); });
        return true;
    }

    ~RemoteView() override
    {
        // Nothing here waits on the helper: the socket's end tells it to leave, and both threads
        // look up from the socket every tenth of a second. One that has stalled is stopped below.
        closing = true;
        if (fd >= 0) shutdown (fd, SHUT_RDWR);
        if (writer) writer->stop();
        if (reader.joinable()) reader.join();
        if (fd >= 0) close (fd);
        // The helper leaves as soon as its socket closes; one that does not is stopped.
        if (pid > 0)
        {
            const auto until = std::chrono::steady_clock::now() + std::chrono::seconds (1);
            for (;;)
            {
                const auto done = waitpid (pid, nullptr, WNOHANG);
                if (done == pid || (done < 0 && errno != EINTR)) break;
                if (std::chrono::steady_clock::now() > until)
                {
                    kill (pid, SIGKILL);
                    waitpid (pid, nullptr, 0);
                    break;
                }
                std::this_thread::sleep_for (std::chrono::milliseconds (2));
            }
        }
    }

    // Queued for the writer's thread: never waits on the helper.
    bool send (pipe::Out message)
    {
        message.framed();
        return writer && writer->send (std::move (message.bytes));
    }

    // The plug-in's thread on the socket.
    void read()
    {
        pipe::In in;
        bool bad = false;
        while (!bad && !closing)
        {
            pollfd p { fd, POLLIN, 0 };
            const int ready = poll (&p, 1, 100);
            if (ready < 0 && errno != EINTR) break;
            if (ready <= 0) continue;
            if (!in.read (fd)) break;
            pipe::Message message;
            while (in.next (message, bad))
            {
                if (message.type == pipe::fetch)
                {
                    std::uint32_t id;
                    std::string path;
                    if (!message.u32 (id) || !message.text (path)) { bad = true; break; }
                    std::optional<Asset> found;
                    if (fetch) try { found = fetch (path); } catch (...) {}
                    send (pipe::Out (pipe::resource).u32 (id).u8 (found ? 1 : 0)
                              .text (found ? found->type : std::string()).text (found ? found->data : std::string()));
                    continue;
                }
                std::lock_guard guard (lock);
                inbox.push_back (std::move (message));
                arrived.notify_all();
            }
        }
        std::lock_guard guard (lock);
        dead = true;
        arrived.notify_all();
    }

    bool alive()
    {
        std::lock_guard guard (lock);
        return !dead;
    }

    // Waits for the next message of a type, leaving the others in order.
    std::optional<pipe::Message> waitFor (char type, std::chrono::milliseconds limit)
    {
        std::unique_lock guard (lock);
        std::optional<pipe::Message> found;
        arrived.wait_for (guard, limit, [&]
        {
            for (auto it = inbox.begin(); it != inbox.end(); ++it)
                if (it->type == type)
                {
                    found = std::move (*it);
                    inbox.erase (it);
                    return true;
                }
            return dead;
        });
        return found;
    }

    bool loadedOK() const override { return fd >= 0; }

    bool bind (const std::string& name, Function f) override
    {
        functions[name] = std::move (f);
        send (pipe::Out (pipe::bind).text (name));
        return true;   // a helper that has gone shows nothing, and is no reason to fail the editor
    }

    void navigate (const std::string& url) override { send (pipe::Out (pipe::navigate).text (url)); }
    void setHTML (const std::string& html) override { send (pipe::Out (pipe::html).text (html)); }
    bool evaluate (const std::string& script) override { return alive() && send (pipe::Out (pipe::evaluate).text (script)); }

    bool attach (std::uintptr_t parent, int width, int height) override
    {
        plug = 0;
        if (!send (pipe::Out (pipe::attach).u64 (parent).u32 (std::uint32_t (width)).u32 (std::uint32_t (height))))
            return false;
        // The helper makes its view first: the first time, under a software renderer, that takes
        // a few seconds.
        auto answer = waitFor (pipe::attached, std::chrono::seconds (20));
        std::uint64_t id = 0;
        if (!answer || !answer->u64 (id) || id == 0)
        {
            std::fprintf (stderr, "[editor] the editor helper did not attach\n");
            return false;
        }
        plug = id;
        return true;
    }

    bool isAttached() const override { return plug != 0; }
    bool setVisible (bool visible) override
    {
        send (pipe::Out (pipe::visible).u8 (visible ? 1 : 0));
        return plug != 0;
    }
    void* gtkWidget() override { return nullptr; }
    void* nativeHandle() const override { return nullptr; }
    std::uint64_t x11Window() const override { return plug; }

    void pump() override
    {
        std::deque<pipe::Message> calls;
        {
            std::lock_guard guard (lock);
            for (auto it = inbox.begin(); it != inbox.end();)
                if (it->type == pipe::call) { calls.push_back (std::move (*it)); it = inbox.erase (it); }
                else ++it;
        }
        for (auto& message : calls)
        {
            std::string name, arguments;
            if (!message.text (name) || !message.text (arguments)) continue;
            auto function = functions.find (name);
            if (function == functions.end()) continue;
            try { function->second (cv::parse (arguments)); } catch (...) {}
        }
    }
};
}

std::unique_ptr<EditorView> EditorView::make (Fetch fetch)
{
    const bool outOfProcess = forcedOutOfProcess() || hostHasGtk2();
    if (!outOfProcess)
    {
        if (auto make = localModule())
            if (auto* view = make (&fetch))
                return std::unique_ptr<EditorView> (view);
        std::fprintf (stderr, "[editor] no in-process editor; trying the editor helper\n");
    }
    auto remote = std::make_unique<RemoteView> (std::move (fetch));
    if (!remote->start (ownFolder() + "conspire-editor")) return {};
    return remote;
}
}
