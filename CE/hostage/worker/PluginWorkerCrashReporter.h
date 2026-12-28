#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

namespace conspire::host::plugin_worker
{

/** Best-effort Windows minidump capture for an otherwise unhandled worker fault.

    Installation happens after the disposable process has joined its Windows Job Object and
    before any vendor format or plug-in code is loaded. The implementation deliberately lives
    in a .cpp linked only by worker executables, so Hostage itself never gains a DbgHelp runtime
    dependency merely to list existing dump files.

    ported: the paths and text are the standard library's (UTF-8 text, std::filesystem paths);
    what it writes and where is unchanged.
*/
class PluginWorkerCrashReporter
{
public:
    PluginWorkerCrashReporter() = default;
    ~PluginWorkerCrashReporter();

    PluginWorkerCrashReporter (const PluginWorkerCrashReporter&) = delete;
    PluginWorkerCrashReporter& operator= (const PluginWorkerCrashReporter&) = delete;

    bool install (const std::filesystem::path& dumpDirectory, std::uint32_t generation,
                  const std::string& pluginName, const std::string& workerBuildSha256,
                  std::string& error);
    void reinstall() noexcept;
    bool isInstalled() const noexcept { return state != nullptr; }

private:
    void* state = nullptr;
};

} // namespace conspire::host::plugin_worker
