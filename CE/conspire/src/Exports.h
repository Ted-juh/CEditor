// Exports.h — the page's export and toolchain commands, run as child processes (cb/Process.h): the
// exporter (tools/scripts/export-panel-vst3.mjs, step 12) and the scripting toolchains
// (tools/toolchains/languages.mjs). Their lines go to the page as they come.
//
//   buildVst3 { data, guid, productName } -> buildProgress { line } ..., buildComplete { ok, code, message, path }
//   toolchainStatus                       -> toolchainStatus { ...languages.mjs status, or nodeMissing }
//   provisionToolchains / removeToolchains { languages } -> toolchainProgress { line } ..., toolchainDone { ok, code }
//   cancelBuild / cancelToolchains        -> ends the running job and all it started; its usual last event follows

#pragma once

#include "Bridge.h"
#include "cb/Process.h"

#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace conspire
{

class Exports
{
public:
    explicit Exports (Bridge& bridge);
    // Called often on the main thread: reads what the running jobs wrote.
    void poll();

    // Where tools/scripts/export-panel-vst3.mjs is: beside the program, above it, or the checkout
    // it was built from. Empty when none.
    static std::filesystem::path sourceRoot();
    static std::filesystem::path findNode();
    /** An installed CONspire's ready-built player templates (templates/ beside the program, with
        tools/scripts/export-panel-template.mjs), or empty in a source tree. */
    static std::filesystem::path installedTemplates();
    // Whether `file` is inside a folder exports are written to (the two buildVst3 uses), so the
    // page may ask for it to be shown in the file manager, also after a restart.
    static bool isExportOutput (const std::filesystem::path& file);

    // What each export is stamped with, under "exportEdition" in its panel: { edition, order }
    // (Licence::exportStamp). Unset: nothing is stamped (the tests).
    std::function<cv::Value()> exportStamp;

private:
    struct Job
    {
        cb::ChildProcess process;
        std::string pending;
        std::string progressEvent;
        std::function<void (int code)> finished;
        std::function<bool (const std::string& line)> filter; // false: keep the line from the page
        // When set, the job is ended if it is still running then: a job the page waits on
        // without showing it must not be able to wait for ever.
        std::optional<std::chrono::steady_clock::time_point> deadline;
    };

    Bridge& bridge;
    std::unique_ptr<Job> build, toolchain, status;
    std::string statusOutput;
    std::string exportResult;     // the exporter's EXPORT-RESULT line, as JSON text
    std::filesystem::path defaultExportPath;

    void buildVst3 (const cv::Value& payload);
    void runToolchains (const cv::Value& payload, const char* subcommand);
    void toolchainStatus();
    bool pump (std::unique_ptr<Job>& job);
};

} // namespace conspire
