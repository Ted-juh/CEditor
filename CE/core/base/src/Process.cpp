#include "cb/Process.h"
#include "cb/Files.h"

#include <chrono>
#include <cstdlib>
#include <thread>

#if defined(_WIN32)
 #define WIN32_LEAN_AND_MEAN
 #define NOMINMAX
 #include <windows.h>
#else
 #include <cerrno>
 #include <csignal>
 #include <fcntl.h>
 #include <sys/wait.h>
 #include <unistd.h>
#endif

namespace cb
{
namespace fs = std::filesystem;

#if defined(_WIN32)

namespace
{
std::wstring wide (const std::string& text)
{
    if (text.empty()) return {};
    const int n = MultiByteToWideChar (CP_UTF8, 0, text.data(), int (text.size()), nullptr, 0);
    std::wstring out (std::size_t (n), L'\0');
    MultiByteToWideChar (CP_UTF8, 0, text.data(), int (text.size()), out.data(), n);
    return out;
}

// One argument quoted the way the C runtime's argument parser reads it back.
void appendQuoted (std::wstring& line, const std::wstring& arg)
{
    if (! arg.empty() && arg.find_first_of (L" \t\n\v\"") == std::wstring::npos)
    {
        line += arg;
        return;
    }
    line += L'"';
    for (std::size_t i = 0;; ++i)
    {
        std::size_t slashes = 0;
        while (i < arg.size() && arg[i] == L'\\') { ++i; ++slashes; }
        if (i == arg.size()) { line.append (slashes * 2, L'\\'); break; }
        if (arg[i] == L'"') { line.append (slashes * 2 + 1, L'\\'); line += L'"'; }
        else { line.append (slashes, L'\\'); line += arg[i]; }
    }
    line += L'"';
}
} // namespace

ChildProcess::~ChildProcess()
{
    if (readPipe) CloseHandle (readPipe);
    if (processHandle) CloseHandle (processHandle);
    if (jobHandle) CloseHandle (jobHandle);   // the job has no kill-on-close: its programs go on
}

bool ChildProcess::start (const std::vector<std::string>& command, const fs::path& workingFolder)
{
    if (command.empty() || processHandle != nullptr)
        return false;

    SECURITY_ATTRIBUTES sa { sizeof (sa), nullptr, TRUE };
    HANDLE readEnd = nullptr, writeEnd = nullptr;
    if (! CreatePipe (&readEnd, &writeEnd, &sa, 0))
        return false;
    SetHandleInformation (readEnd, HANDLE_FLAG_INHERIT, 0);

    std::wstring line;
    for (std::size_t i = 0; i < command.size(); ++i)
    {
        if (i > 0) line += L' ';
        appendQuoted (line, wide (command[i]));
    }

    STARTUPINFOW si {};
    si.cb = sizeof (si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = GetStdHandle (STD_INPUT_HANDLE);
    si.hStdOutput = writeEnd;
    si.hStdError = writeEnd;
    PROCESS_INFORMATION pi {};
    const auto folder = workingFolder.empty() ? std::wstring() : workingFolder.wstring();
    // Started suspended, so it is in its job before it can start a program of its own: every
    // program it starts is then in the job too, and kill() ends them all.
    const BOOL ok = CreateProcessW (nullptr, line.data(), nullptr, nullptr, TRUE,
                                    CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT | CREATE_SUSPENDED,
                                    nullptr, folder.empty() ? nullptr : folder.c_str(), &si, &pi);
    CloseHandle (writeEnd);
    if (! ok)
    {
        CloseHandle (readEnd);
        return false;
    }
    if (HANDLE job = CreateJobObjectW (nullptr, nullptr))
    {
        // Where the job cannot be used, kill() ends the program alone, as it did before.
        if (AssignProcessToJobObject (job, pi.hProcess))
            jobHandle = job;
        else
            CloseHandle (job);
    }
    ResumeThread (pi.hThread);
    CloseHandle (pi.hThread);
    processHandle = pi.hProcess;
    readPipe = readEnd;
    return true;
}

std::string ChildProcess::read()
{
    std::string out;
    if (readPipe == nullptr)
        return out;
    for (;;)
    {
        DWORD available = 0;
        if (! PeekNamedPipe (readPipe, nullptr, 0, nullptr, &available, nullptr) || available == 0)
            break;
        char buffer[16384];
        DWORD got = 0;
        if (! ReadFile (readPipe, buffer, available < sizeof (buffer) ? available : DWORD (sizeof (buffer)), &got, nullptr) || got == 0)
            break;
        out.append (buffer, got);
    }
    return out;
}

bool ChildProcess::isRunning()
{
    if (processHandle == nullptr || finishedWith)
        return false;
    if (WaitForSingleObject (processHandle, 0) == WAIT_TIMEOUT)
        return true;
    DWORD code = 0;
    GetExitCodeProcess (processHandle, &code);
    finishedWith = int (code);
    return false;
}

void ChildProcess::kill()
{
    if (processHandle == nullptr)
        return;
    // The job is held by its handle, so it can be nobody else's: it is ended also when the
    // program itself has gone, for the programs it started and left running.
    if (jobHandle != nullptr && TerminateJobObject (jobHandle, 1))
        return;
    if (isRunning())
        TerminateProcess (processHandle, 1);
}

fs::path findOnPath (const std::string& name)
{
    const auto file = wide (name + ".exe");
    const DWORD n = SearchPathW (nullptr, file.c_str(), nullptr, 0, nullptr, nullptr);
    if (n == 0) return {};
    std::wstring buffer (n, L'\0');
    const DWORD m = SearchPathW (nullptr, file.c_str(), nullptr, n, buffer.data(), nullptr);
    buffer.resize (m);
    return fs::path (buffer);
}

#else

ChildProcess::~ChildProcess()
{
    if (readFd >= 0) ::close (readFd);
    // Collected only here (isRunning() says why), and only if it has ended.
    if (pid > 0)
        ::waitpid (pid, nullptr, WNOHANG);
}

bool ChildProcess::start (const std::vector<std::string>& command, const fs::path& workingFolder)
{
    if (command.empty() || pid > 0)
        return false;
    int fds[2];
    if (::pipe (fds) != 0)
        return false;

    std::vector<char*> argv;
    for (const auto& a : command) argv.push_back (const_cast<char*> (a.c_str()));
    argv.push_back (nullptr);
    const auto folder = workingFolder.empty() ? std::string() : workingFolder.string();

    const pid_t child = ::fork();
    if (child < 0)
    {
        ::close (fds[0]); ::close (fds[1]);
        return false;
    }
    if (child == 0)
    {
        // A group of its own, which every program it starts joins: kill() ends the group.
        ::setpgid (0, 0);
        // Nothing to read: there is no way to send it input, and a program in a group of its own
        // that read the terminal this one was started from would be stopped for it (SIGTTIN).
        if (const int nothing = ::open ("/dev/null", O_RDONLY); nothing >= 0)
        {
            ::dup2 (nothing, STDIN_FILENO);
            if (nothing != STDIN_FILENO) ::close (nothing);
        }
        ::dup2 (fds[1], STDOUT_FILENO);
        ::dup2 (fds[1], STDERR_FILENO);
        ::close (fds[0]); ::close (fds[1]);
        if (! folder.empty() && ::chdir (folder.c_str()) != 0)
            ::_exit (127);
        ::execvp (argv[0], argv.data());
        ::_exit (127);
    }
    ::setpgid (child, child);   // here as well, so the group is there whichever of the two runs first
    ::close (fds[1]);
    ::fcntl (fds[0], F_SETFL, ::fcntl (fds[0], F_GETFL) | O_NONBLOCK);
    ::fcntl (fds[0], F_SETFD, FD_CLOEXEC);
    pid = child;
    readFd = fds[0];
    return true;
}

std::string ChildProcess::read()
{
    std::string out;
    if (readFd < 0)
        return out;
    char buffer[16384];
    for (;;)
    {
        const auto n = ::read (readFd, buffer, sizeof (buffer));
        if (n > 0) { out.append (buffer, std::size_t (n)); continue; }
        if (n < 0 && errno == EINTR) continue;
        break;
    }
    return out;
}

bool ChildProcess::isRunning()
{
    if (pid <= 0 || finishedWith)
        return false;
    // Asked without collecting it (WNOWAIT). A program that has ended and not been collected
    // keeps its id, and that id is also its group's: until this object goes, no other program
    // can be given either, so kill() can never reach a stranger. Collected when it was found
    // ended, the id could go to a new program once the group was empty, and to a new group.
    siginfo_t info {};   // cleared first: not every system clears it when there is nothing to tell
    int r = 0;
    do r = ::waitid (P_PID, static_cast<id_t> (pid), &info, WEXITED | WNOHANG | WNOWAIT);
    while (r != 0 && errno == EINTR);
    if (r == 0 && info.si_pid == 0)
        return true;
    if (r == 0)
        finishedWith = info.si_code == CLD_EXITED ? info.si_status : 128 + info.si_status;
    else
        finishedWith = -1;   // not ours to ask about any more: something else collected it
    return false;
}

void ChildProcess::kill()
{
    // Also when the program itself has ended: what it started may still be running in its
    // group, and the group is still this object's (isRunning()). Not when the program was
    // collected by something else, since then its id may be another program's by now.
    if (pid <= 0)
        return;
    const bool wasRunning = isRunning();
    if (finishedWith && *finishedWith == -1)
        return;
    // The whole group; the program alone where it has no group of its own.
    const auto signalAll = [this] (int signal)
    {
        if (::kill (-pid, signal) != 0)
            ::kill (pid, signal);
    };
    signalAll (SIGTERM);
    // A moment to end in its own way, then ended whatever it is doing: a program that ignores
    // the first signal, or hangs in handling it, would otherwise run on.
    for (int i = 0; i < 20 && ! (wasRunning && ! isRunning()); ++i)
        std::this_thread::sleep_for (std::chrono::milliseconds (10));
    signalAll (SIGKILL);
}

fs::path findOnPath (const std::string& name)
{
    const char* path = std::getenv ("PATH");
    if (path == nullptr) return {};
    std::string all (path), dir;
    std::error_code e;
    for (std::size_t i = 0; i <= all.size(); ++i)
    {
        if (i == all.size() || all[i] == ':')
        {
            if (! dir.empty())
            {
                const auto candidate = fs::path (dir) / name;
                if (fs::is_regular_file (candidate, e) && ::access (candidate.c_str(), X_OK) == 0)
                    return candidate;
            }
            dir.clear();
        }
        else dir += all[i];
    }
    return {};
}

#endif

std::optional<int> ChildProcess::exitCode()
{
    isRunning();
    return finishedWith;
}

} // namespace cb
