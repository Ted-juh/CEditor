// ScriptFiles — ce.file's native side (docs/design/ce-file-module.md): the files and folders a panel's
// scripts may reach, and only those.
//
// The one rule is that a script never names a path. Every file comes from a dialog the person answered
// (open, save, folder), and the page is given an id for it, never the path: this table is id -> file for
// the session, and a request naming an id it does not hold is refused. An id is 32 random hex digits.
//
//   page -> program  "scriptFile"        { requestId, op, ... }
//   program -> page  "scriptFileResult"  { requestId, ok, error, cancelled, file, files, data }
//
// Contents cross as base64. The dialog is handed in, so the tests answer it without a window.

#pragma once

#include "Platform.h"

#include "cv/Value.h"

#include <filesystem>
#include <functional>
#include <map>
#include <random>
#include <string>
#include <vector>

namespace conspire
{

class ScriptFiles
{
public:
    using Dialog = std::function<std::vector<std::filesystem::path> (const DialogRequest&)>;

    static constexpr std::uintmax_t maxBytes = 8 * 1024 * 1024;

    explicit ScriptFiles (Dialog dialogToUse);

    // One request; the answer, with the request's id, ready to send as scriptFileResult.
    cv::Value handle (const cv::Value& request);

    // Forget every file and folder: the panel closed, and next time the person is asked again.
    void forgetAll() { entries.clear(); idsByPath.clear(); }

    // The types a dialog may offer, and only these: never a program or a script file.
    static const std::vector<std::string>& types();
    static std::string typeOf (const std::filesystem::path& file);
    static std::string typeOfName (const std::string& name);
    static bool isPlainName (const std::string& name);

private:
    struct Entry { std::filesystem::path file; bool canWrite = false; bool isFolder = false; };

    Dialog dialog;
    std::map<std::string, Entry> entries;
    std::map<std::string, std::string> idsByPath;
    std::mt19937_64 random { std::random_device {}() };

    std::string newId();
    std::string add (const std::filesystem::path& file, bool canWrite, bool isFolder);
    cv::Value describe (const std::string& id) const;
    const Entry* find (const cv::Value& request, bool folder, std::string& error) const;
    cv::Array listing (const std::filesystem::path& folder, bool canWrite, const std::vector<std::string>& wanted);

    cv::Value open (const cv::Value& request);
    cv::Value save (const cv::Value& request);
    cv::Value read (const cv::Value& request);
    cv::Value write (const cv::Value& request);
    cv::Value folder (const cv::Value& request);
    cv::Value list (const cv::Value& request);
    cv::Value saveIn (const cv::Value& request);
};

} // namespace conspire
