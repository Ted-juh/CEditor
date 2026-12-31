#pragma once
//
// cb/Process.h — runs another program and reads what it writes, without waiting on it: the
// exporter, the toolchain installer. Standard output and standard error arrive together, as the
// old build log showed them.

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace cb
{

class ChildProcess
{
public:
    ChildProcess() = default;
    ~ChildProcess();                     // a program still running is left to finish
    ChildProcess (const ChildProcess&) = delete;
    ChildProcess& operator= (const ChildProcess&) = delete;

    // The program and its arguments, as they are (no shell). False if it could not be started.
    bool start (const std::vector<std::string>& command, const std::filesystem::path& workingFolder = {});

    // What the program has written since the last call; empty when nothing new. Never blocks.
    std::string read();

    bool isRunning();
    // The exit code once it has stopped; nothing while it runs.
    std::optional<int> exitCode();

    // Ends the program and the programs it started in turn (an exporter runs a build tool,
    // which runs compilers): ending only the first would leave the rest at work.
    void kill();

private:
   #if defined(_WIN32)
    void* processHandle = nullptr;
    void* readPipe = nullptr;
    void* jobHandle = nullptr;   // the job the program and all it starts are in, for kill()
   #else
    int pid = -1;
    int readFd = -1;
   #endif
    std::optional<int> finishedWith;
};

// The program found on PATH under `name` (".exe" added on Windows), or nothing.
std::filesystem::path findOnPath (const std::string& name);

} // namespace cb
