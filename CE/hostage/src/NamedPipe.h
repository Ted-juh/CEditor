#pragma once
//
// NamedPipe.h — a duplex byte pipe between two processes, found by name. Ours, written for the
// live plug-in worker's control channel; it replaces the old framework's named pipe and keeps
// what the existing worker (still built on that one until step 14) expects to find:
//
//   Windows   one duplex pipe, \\.\pipe\<name>, in byte mode. The host creates it and waits for
//             the worker to connect; the worker opens it as a file.
//   elsewhere two FIFOs, <name>_in and <name>_out, in /tmp unless the name is already a path
//             (the host's are under $XDG_RUNTIME_DIR). The creator reads <name>_in and writes
//             <name>_out; the other side writes <name>_in and reads <name>_out. The creator
//             makes both (mode 0666, as before) and removes them when it closes.
//
// That arrangement was read off the old build's system calls (strace of its own protocol test),
// not out of the old framework's source.
//
// read() and write() move at most the bytes asked for and return how many moved, waiting up to
// `timeoutMs` for the first of them (negative: for ever). 0 or less means nothing moved: the
// time ran out, the other end went, or the pipe is closed. One thread may read while another
// writes.

#include <memory>
#include <string>

namespace conspire::host
{

class NamedPipe
{
public:
    NamedPipe();
    ~NamedPipe();
    NamedPipe (const NamedPipe&) = delete;
    NamedPipe& operator= (const NamedPipe&) = delete;

    /** The host's end. With mustNotExist, a pipe of that name already there is a failure. */
    bool createNewPipe (const std::string& name, bool mustNotExist);

    /** The other process's end. */
    bool openExisting (const std::string& name);

    void close();
    bool isOpen() const;

    int read (void* destination, int bytes, int timeoutMs);
    int write (const void* source, int bytes, int timeoutMs);

private:
    struct Native;
    std::unique_ptr<Native> native;
};

} // namespace conspire::host
