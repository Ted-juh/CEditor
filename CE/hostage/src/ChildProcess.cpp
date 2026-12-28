#include "ChildProcess.h"

#include <cb/Files.h>

#include <chrono>
#include <mutex>
#include <thread>

#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#else
 #include <cerrno>
 #include <csignal>
 #include <fcntl.h>
 #include <spawn.h>
 #include <sys/stat.h>
 #include <sys/wait.h>
 #include <unistd.h>
 extern char** environ;
#endif

namespace conspire::host
{

#if defined (_WIN32)

namespace
{
std::wstring wide (const std::string& utf8)
{
    return cb::pathFromUtf8 (utf8).wstring();
}

/** One argument as CommandLineToArgvW reads it back: quoted when it has a space, a tab or a
    quote or is empty, backslashes doubled only where a quote follows them. */
std::wstring quoteArgument (const std::wstring& argument)
{
    if (! argument.empty() && argument.find_first_of (L" \t\n\v\"") == std::wstring::npos)
        return argument;

    std::wstring out = L"\"";
    for (auto it = argument.begin();; ++it)
    {
        std::size_t backslashes = 0;
        while (it != argument.end() && *it == L'\\') { ++it; ++backslashes; }
        if (it == argument.end()) { out.append (backslashes * 2, L'\\'); break; }
        if (*it == L'"') { out.append (backslashes * 2 + 1, L'\\'); out += L'"'; }
        else { out.append (backslashes, L'\\'); out += *it; }
    }
    return out + L"\"";
}
}

struct ChildProcess::Native
{
    HANDLE process = nullptr;
    HANDLE readPipe = nullptr;
    DWORD id = 0;

    ~Native()
    {
        if (readPipe != nullptr) CloseHandle (readPipe);
        if (process != nullptr) CloseHandle (process);
    }
};

ChildProcess::ChildProcess() : native (std::make_unique<Native>()) {}
ChildProcess::~ChildProcess() = default;

bool ChildProcess::start (const std::vector<std::string>& arguments, bool wantStdOut)
{
    native = std::make_unique<Native>();
    if (arguments.empty())
        return false;

    std::wstring commandLine;
    for (const auto& argument : arguments)
        commandLine += (commandLine.empty() ? L"" : L" ") + quoteArgument (wide (argument));

    SECURITY_ATTRIBUTES inherit { sizeof (SECURITY_ATTRIBUTES), nullptr, TRUE };
    HANDLE writePipe = nullptr;
    STARTUPINFOW startup {};
    startup.cb = sizeof (startup);
    if (wantStdOut)
    {
        if (! CreatePipe (&native->readPipe, &writePipe, &inherit, 0))
            return false;
        SetHandleInformation (native->readPipe, HANDLE_FLAG_INHERIT, 0);
        startup.dwFlags = STARTF_USESTDHANDLES;
        startup.hStdOutput = writePipe;
        startup.hStdError = GetStdHandle (STD_ERROR_HANDLE);
        startup.hStdInput = GetStdHandle (STD_INPUT_HANDLE);
    }

    PROCESS_INFORMATION info {};
    const auto started = CreateProcessW (nullptr, commandLine.data(), nullptr, nullptr,
                                         wantStdOut ? TRUE : FALSE, CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT,
                                         nullptr, nullptr, &startup, &info);
    if (writePipe != nullptr)
        CloseHandle (writePipe);   // the child holds its own; ours would keep the pipe open for ever
    if (! started)
    {
        native = std::make_unique<Native>();
        return false;
    }
    CloseHandle (info.hThread);
    native->process = info.hProcess;
    native->id = info.dwProcessId;
    return true;
}

int ChildProcess::readProcessOutput (void* destination, int bytes)
{
    if (native->readPipe == nullptr || bytes <= 0)
        return -1;
    DWORD read = 0;
    if (! ReadFile (native->readPipe, destination, static_cast<DWORD> (bytes), &read, nullptr))
        return GetLastError() == ERROR_BROKEN_PIPE ? 0 : -1;
    return static_cast<int> (read);
}

bool ChildProcess::isRunning() const
{
    return native->process != nullptr && WaitForSingleObject (native->process, 0) == WAIT_TIMEOUT;
}

bool ChildProcess::waitForProcessToFinish (int timeoutMs) const
{
    if (native->process == nullptr)
        return true;
    return WaitForSingleObject (native->process, timeoutMs < 0 ? INFINITE : static_cast<DWORD> (timeoutMs))
               == WAIT_OBJECT_0;
}

bool ChildProcess::kill()
{
    if (native->process == nullptr)
        return true;
    if (isRunning())
        TerminateProcess (native->process, 0);
    return waitForProcessToFinish (2000);
}

std::uint32_t ChildProcess::getExitCode() const
{
    DWORD code = 0;
    if (native->process == nullptr || ! GetExitCodeProcess (native->process, &code) || code == STILL_ACTIVE)
        return 0;
    return static_cast<std::uint32_t> (code);
}

std::uint32_t ChildProcess::processId() const { return static_cast<std::uint32_t> (native->id); }

#else

struct ChildProcess::Native
{
    pid_t pid = 0;
    int readPipe = -1;
    // Once reaped, the status is kept: a pid that has been waited for may be reused.
    // Guarded: the proxy asks whether its worker runs from more than one thread.
    mutable std::mutex lock;
    mutable bool reaped = false;
    mutable int status = 0;

    ~Native()
    {
        if (readPipe >= 0) ::close (readPipe);
        // A child that has ended is reaped here, so it is not left as a zombie.
        if (pid > 0 && ! reaped) { int ignored = 0; ::waitpid (pid, &ignored, WNOHANG); }
    }

    bool poll() const
    {
        const std::scoped_lock guard (lock);
        if (pid <= 0 || reaped) return reaped;
        int s = 0;
        const auto result = ::waitpid (pid, &s, WNOHANG);
        if (result == pid) { reaped = true; status = s; }
        else if (result < 0 && errno == ECHILD) { reaped = true; status = 0; }
        return reaped;
    }
};

ChildProcess::ChildProcess() : native (std::make_unique<Native>()) {}
ChildProcess::~ChildProcess() = default;

bool ChildProcess::start (const std::vector<std::string>& arguments, bool wantStdOut)
{
    native = std::make_unique<Native>();
    if (arguments.empty())
        return false;

    // posix_spawn reports a program it could not run as an exit code of 127, indistinguishable
    // from the program's own; so a missing or unrunnable file is refused here first.
    struct stat info {};
    if (::stat (arguments.front().c_str(), &info) != 0 || ! S_ISREG (info.st_mode)
        || ::access (arguments.front().c_str(), X_OK) != 0)
        return false;

    std::vector<char*> argv;
    for (const auto& argument : arguments)
        argv.push_back (const_cast<char*> (argument.c_str()));
    argv.push_back (nullptr);

    int pipeEnds[2] { -1, -1 };
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init (&actions);
    if (wantStdOut)
    {
        if (::pipe (pipeEnds) != 0)
        {
            posix_spawn_file_actions_destroy (&actions);
            return false;
        }
        ::fcntl (pipeEnds[0], F_SETFD, FD_CLOEXEC);
        posix_spawn_file_actions_adddup2 (&actions, pipeEnds[1], STDOUT_FILENO);
        posix_spawn_file_actions_addclose (&actions, pipeEnds[0]);
        posix_spawn_file_actions_addclose (&actions, pipeEnds[1]);
    }

    pid_t pid = 0;
    const auto result = posix_spawn (&pid, argv[0], &actions, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy (&actions);
    if (pipeEnds[1] >= 0)
        ::close (pipeEnds[1]);   // the child holds its own; ours would keep the pipe open for ever
    if (result != 0)
    {
        if (pipeEnds[0] >= 0) ::close (pipeEnds[0]);
        return false;
    }
    native->pid = pid;
    native->readPipe = pipeEnds[0];
    return true;
}

int ChildProcess::readProcessOutput (void* destination, int bytes)
{
    if (native->readPipe < 0 || bytes <= 0)
        return -1;
    for (;;)
    {
        const auto read = ::read (native->readPipe, destination, static_cast<size_t> (bytes));
        if (read < 0 && errno == EINTR)
            continue;
        return static_cast<int> (read);
    }
}

bool ChildProcess::isRunning() const
{
    return native->pid > 0 && ! native->poll();
}

bool ChildProcess::waitForProcessToFinish (int timeoutMs) const
{
    if (native->pid <= 0)
        return true;
    const auto start = std::chrono::steady_clock::now();
    while (! native->poll())
    {
        if (timeoutMs >= 0 && std::chrono::steady_clock::now() - start >= std::chrono::milliseconds (timeoutMs))
            return false;
        std::this_thread::sleep_for (std::chrono::milliseconds (2));
    }
    return true;
}

bool ChildProcess::kill()
{
    if (native->pid <= 0)
        return true;
    if (isRunning())
        ::kill (native->pid, SIGKILL);
    return waitForProcessToFinish (2000);
}

std::uint32_t ChildProcess::getExitCode() const
{
    if (native->pid <= 0 || ! native->poll())
        return 0;
    if (WIFEXITED (native->status))
        return static_cast<std::uint32_t> (WEXITSTATUS (native->status));
    if (WIFSIGNALED (native->status))
        return static_cast<std::uint32_t> (128 + WTERMSIG (native->status));
    return 0;
}

std::uint32_t ChildProcess::processId() const { return static_cast<std::uint32_t> (native->pid > 0 ? native->pid : 0); }

#endif

} // namespace conspire::host
