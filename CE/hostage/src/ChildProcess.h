#pragma once
//
// ChildProcess.h — one program started by HoSTage and watched until it ends: the scanner worker
// and the live plug-in worker. Ours, on the system's own calls (CreateProcessW on Windows,
// posix_spawn elsewhere); it replaces the old framework's child process with the same few calls
// the coordinator and the proxy made of that one.
//
//   ChildProcess child;
//   if (! child.start ({ exe, "--scan", module }, true)) ...   // true: read its standard output
//   while ((n = child.readProcessOutput (buffer, sizeof (buffer))) > 0) ...
//   child.waitForProcessToFinish (2000); child.getExitCode();
//
// The process is not killed when this object goes; kill() does that. Standard error is left to
// the child's parent's, and with wantStdOut off so is standard output.

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace conspire::host
{

class ChildProcess
{
public:
    ChildProcess();
    ~ChildProcess();
    ChildProcess (const ChildProcess&) = delete;
    ChildProcess& operator= (const ChildProcess&) = delete;

    /** Starts the program named by the first argument (UTF-8) with the rest as its arguments.
        False when it could not be started (on POSIX a missing program is found here, not later). */
    bool start (const std::vector<std::string>& arguments, bool wantStdOut);

    /** Reads what the program wrote to its standard output, blocking until some arrives. 0 when
        it has closed its output (usually: ended), -1 on failure or when output is not wanted. */
    int readProcessOutput (void* destination, int bytes);

    bool isRunning() const;

    /** Waits up to `timeoutMs` (negative: for ever). True when it has ended. */
    bool waitForProcessToFinish (int timeoutMs) const;

    /** Ends the program at once. True when it is not running afterwards. */
    bool kill();

    /** The program's exit code once it has ended (a POSIX program ended by a signal reads as
        128 + the signal); 0 while it runs or when it never started. */
    std::uint32_t getExitCode() const;

    /** The program's process id, 0 when there is none. */
    std::uint32_t processId() const;

private:
    struct Native;
    std::unique_ptr<Native> native;
};

} // namespace conspire::host
