// conspire-editor: a plug-in's editor page in a process of its own, embedded into the host's X11
// window (EditorLinux.cpp says when and why). Its standard input is a socket to the plug-in
// (EditorPipe.h); it does what the plug-in asks of its view, and sends the page's calls back.
// It exits when the socket closes or says Q: the plug-in closed its editor, or the host died.
//
//   conspire-editor --resources   the plug-in serves the page's files (cw://app/...)
//   conspire-editor --html        the plug-in sends the page as HTML

#include "EditorPipe.h"

#include <cw/EmbeddedView.h>
#include <cv/Json.h>

#include <fcntl.h>
#include <glib-unix.h>
#include <poll.h>

#include <csignal>
#include <cstdio>
#include <cstring>
#include <deque>

namespace
{
using namespace probe;

constexpr int socketFd = 0;

pipe::In in;
pipe::Outbox out;
guint writeWatch = 0;
std::deque<pipe::Message> pending;
cw::EmbeddedView* embedded = nullptr;
GMainLoop* loop = nullptr;
bool busy = false;
std::uint32_t lastRequest = 0;

[[noreturn]] void leave()
{
    std::fflush (stderr);
    _exit (0);   // the X server takes the plug away with the connection
}

void flush()
{
    if (!out.flush (socketFd)) leave();
}

gboolean writable (gint, GIOCondition, gpointer)
{
    flush();
    if (!out.empty()) return G_SOURCE_CONTINUE;
    writeWatch = 0;
    return G_SOURCE_REMOVE;
}

// Writes what the socket takes; the rest goes when it can take more (EditorPipe.h says why).
void send (pipe::Out message)
{
    message.framed();
    out.add (std::move (message.bytes));
    if (out.waiting > pipe::largest) leave();   // the plug-in has stopped reading
    flush();
    if (!out.empty() && writeWatch == 0)
        writeWatch = g_unix_fd_add (socketFd, G_IO_OUT, writable, nullptr);
}

// Reads what has come; waits for something when `wait`, writing what is waiting meanwhile.
// Leaves when the plug-in has gone.
void receive (bool wait)
{
    const auto before = in.buffer.size();
    do
    {
        if (wait)
        {
            pollfd p { socketFd, short (POLLIN | (out.empty() ? 0 : POLLOUT)), 0 };
            while (poll (&p, 1, -1) < 0 && errno == EINTR) {}
            if (p.revents & POLLOUT) flush();
            if (!(p.revents & (POLLIN | POLLHUP | POLLERR))) continue;
        }
        if (!in.read (socketFd)) leave();
    }
    while (wait && in.buffer.size() == before);
    bool bad = false;
    pipe::Message message;
    while (in.next (message, bad)) pending.push_back (std::move (message));
    if (bad) leave();
}

// The page asks for one of the plug-in's files: ask and wait, keeping what else comes meanwhile.
std::optional<cw::Resource> fetch (const std::string& path)
{
    const auto id = ++lastRequest;
    send (pipe::Out (pipe::fetch).u32 (id).text (path));
    for (;;)
    {
        for (std::size_t i = 0; i < pending.size(); ++i)
        {
            if (pending[i].type != pipe::resource) continue;
            auto message = std::move (pending[i]);
            pending.erase (pending.begin() + std::ptrdiff_t (i--));
            std::uint32_t answered;
            std::uint8_t found;
            std::string type, data;
            if (!message.u32 (answered) || !message.u8 (found) || !message.text (type) || !message.text (data)) leave();
            if (answered != id) continue;   // an answer nobody waits for any more
            if (!found) return {};
            return cw::Resource { std::move (data), std::move (type) };
        }
        receive (true);
    }
}

void handle (pipe::Message& message)
{
    auto& view = embedded->view();
    std::string text;
    switch (message.type)
    {
        case pipe::attach:
        {
            std::uint64_t parent;
            std::uint32_t width, height;
            if (!message.u64 (parent) || !message.u32 (width) || !message.u32 (height)) leave();
            const bool ok = embedded->attach (std::uintptr_t (parent), int (width), int (height));
            send (pipe::Out (pipe::attached).u64 (ok ? embedded->x11Window() : 0));
            break;
        }
        case pipe::visible:
        {
            std::uint8_t visible;
            if (!message.u8 (visible)) leave();
            embedded->setVisible (visible != 0);
            break;
        }
        case pipe::bind:
            if (!message.text (text)) leave();
            view.bind (text, [name = text] (const cv::Value& arguments) -> cv::Value
            {
                send (pipe::Out (pipe::call).text (name).text (cv::write (arguments)));
                return {};
            });
            break;
        case pipe::navigate:
            if (!message.text (text)) leave();
            view.navigate (text);
            break;
        case pipe::html:
            if (!message.text (text)) leave();
            view.setHTML (text);
            break;
        case pipe::evaluate:
            if (!message.text (text)) leave();
            view.evaluateJavascript (text);
            break;
        case pipe::quit:
            leave();
        default:
            break;   // an answer nobody waits for any more
    }
}

// What has come, in order; never inside itself (a file asked for while handling one waits).
gboolean drain (gpointer)
{
    if (busy) return G_SOURCE_REMOVE;
    busy = true;
    while (!pending.empty())
    {
        auto message = std::move (pending.front());
        pending.pop_front();
        handle (message);
    }
    busy = false;
    return G_SOURCE_REMOVE;
}

gboolean readable (gint, GIOCondition, gpointer)
{
    receive (false);   // leaves at the socket's end
    drain (nullptr);
    return G_SOURCE_CONTINUE;
}
}

int main (int argc, char** argv)
{
    const bool resources = argc > 1 && std::strcmp (argv[1], "--resources") == 0;
    signal (SIGPIPE, SIG_IGN);

    cw::WebView::Options options;
    if (resources)
        options.fetchResource = [] (const std::string& path) -> std::optional<cw::Resource>
        {
            auto found = fetch (path);
            // Whatever else came while waiting is handled once the page's request is answered.
            if (!pending.empty()) g_idle_add (drain, nullptr);
            return found;
        };
    cw::EmbeddedView view (std::move (options));
    if (!view.loadedOK())
    {
        std::fprintf (stderr, "[conspire-editor] no web view (is there an X11 display?)\n");
        return 1;
    }
    embedded = &view;

    fcntl (socketFd, F_SETFL, fcntl (socketFd, F_GETFL) | O_NONBLOCK);   // reads and writes
    loop = g_main_loop_new (nullptr, FALSE);
    g_unix_fd_add (socketFd, GIOCondition (G_IO_IN | G_IO_HUP | G_IO_ERR), readable, nullptr);
    g_main_loop_run (loop);
    return 0;
}
