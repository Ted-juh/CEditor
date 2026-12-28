// The editor helper's socket (src/EditorPipe.h) when the socket is small and both ends write at
// once: the helper's end writes without blocking (Outbox) and reads on the same thread, the
// plug-in's end writes from a thread of its own (Writer). And a Writer whose other end has stopped
// reading stops when asked, without waiting on it.

#include "EditorPipe.h"

#include <fcntl.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace probe;

namespace
{
int failures = 0;

void check (bool ok, const char* what)
{
    std::printf ("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++failures;
}

std::string payload (std::size_t size, char seed)
{
    std::string s (size, '\0');
    for (std::size_t i = 0; i < size; ++i) s[i] = char (seed + i * 7);   // NULs included
    return s;
}

// The 64 KiB message first, then a burst of small ones.
std::vector<std::string> burst (char seed)
{
    std::vector<std::string> texts { payload (65536, seed) };
    for (int i = 0; i < 300; ++i) texts.push_back (payload (std::size_t (100 + i * 13), char (seed + i)));
    return texts;
}

void smallBuffers (int fd)
{
    const int size = 4096;
    setsockopt (fd, SOL_SOCKET, SO_SNDBUF, &size, sizeof size);
    setsockopt (fd, SOL_SOCKET, SO_RCVBUF, &size, sizeof size);
}
}

int main()
{
    alarm (30);   // a hang is a failure

    {
        int ends[2];
        socketpair (AF_UNIX, SOCK_STREAM, 0, ends);
        smallBuffers (ends[0]);
        smallBuffers (ends[1]);
        const auto fromHelper = burst ('h'), fromPlugin = burst ('p');

        // The plug-in's end: a Writer, and a thread that reads.
        std::vector<std::string> pluginGot;
        pipe::Writer writer (ends[0]);
        std::thread reader ([&]
        {
            pipe::In in;
            bool bad = false;
            while (pluginGot.size() < fromHelper.size() && !bad && in.read (ends[0]))
            {
                pipe::Message m;
                std::string text;
                while (in.next (m, bad))
                    if (m.type == pipe::call && m.text (text)) pluginGot.push_back (text);
            }
        });
        for (const auto& text : fromPlugin) writer.send (pipe::Out (pipe::evaluate).text (text).framed());

        // The helper's end: everything queued at once, then written and read on one thread.
        fcntl (ends[1], F_SETFL, fcntl (ends[1], F_GETFL) | O_NONBLOCK);
        pipe::Outbox out;
        pipe::In in;
        std::vector<std::string> helperGot;
        for (const auto& text : fromHelper) out.add (pipe::Out (pipe::call).text (text).framed());
        bool ok = true, bad = false;
        while (ok && (helperGot.size() < fromPlugin.size() || !out.empty()))
        {
            ok = out.flush (ends[1]);
            pollfd p { ends[1], short (POLLIN | (out.empty() ? 0 : POLLOUT)), 0 };
            poll (&p, 1, 1000);
            if (p.revents & POLLIN)
            {
                ok = ok && in.read (ends[1]);
                pipe::Message m;
                std::string text;
                while (in.next (m, bad))
                    if (m.type == pipe::evaluate && m.text (text)) helperGot.push_back (text);
                ok = ok && !bad;
            }
        }
        reader.join();
        check (ok, "the helper's end never failed on a full socket");
        check (helperGot == fromPlugin, "the helper got the plug-in's 64 KiB message and burst, whole and in order");
        check (pluginGot == fromHelper, "the plug-in got the helper's 64 KiB call and burst, whole and in order");
        writer.stop();
        close (ends[0]);
        close (ends[1]);
    }

    {
        // A helper that has stalled: it reads nothing, and the plug-in has a megabyte for it.
        int ends[2];
        socketpair (AF_UNIX, SOCK_STREAM, 0, ends);
        smallBuffers (ends[0]);
        smallBuffers (ends[1]);
        pipe::Writer writer (ends[0]);
        bool queued = true;
        for (int i = 0; i < 16; ++i) queued = writer.send (pipe::Out (pipe::resource).text (payload (65536, 'r')).framed()) && queued;
        check (queued, "sending to a stalled helper does not wait");
        std::this_thread::sleep_for (std::chrono::milliseconds (200));
        const auto start = std::chrono::steady_clock::now();
        writer.stop();
        const auto took = std::chrono::steady_clock::now() - start;
        check (took < std::chrono::milliseconds (500), "stopping the writer does not wait on a stalled helper");
        close (ends[0]);
        close (ends[1]);
    }

    std::printf ("%s\n", failures ? "FAILED" : "passed");
    return failures ? 1 : 0;
}
