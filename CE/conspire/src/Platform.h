// Platform.h — what CONspire asks of the operating system beyond its window: file dialogs,
// showing a file in the file manager, and the person's usual folders. Written against each
// system's own interface (Windows' shell COM dialogs and GTK on Linux in Platform.cpp, AppKit's
// panels on macOS in PlatformMac.mm), with no framework.

#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace conspire
{

struct FileFilter
{
    std::string name;                   // "Panels"
    std::vector<std::string> suffixes;  // ".conspire", ".cescript.json": what a chosen name ends in
};

enum class StartFolder { documents, pictures };

struct DialogRequest
{
    bool save = false;
    bool folder = false;                // choose a folder rather than a file
    bool multiple = false;              // open only
    std::string title;
    std::vector<FileFilter> filters;    // the first is shown first
    std::string suggestedName;          // save only
    StartFolder startIn = StartFolder::documents;
};

inline DialogRequest openRequest (std::string title, std::vector<FileFilter> filters, bool multiple = false,
                                  StartFolder startIn = StartFolder::documents)
{
    DialogRequest r;
    r.multiple = multiple;
    r.title = std::move (title);
    r.filters = std::move (filters);
    r.startIn = startIn;
    return r;
}

inline DialogRequest folderRequest (std::string title)
{
    DialogRequest r;
    r.folder = true;
    r.title = std::move (title);
    return r;
}

inline DialogRequest saveRequest (std::string title, std::vector<FileFilter> filters, std::string suggestedName = {},
                                  StartFolder startIn = StartFolder::documents)
{
    DialogRequest r;
    r.save = true;
    r.title = std::move (title);
    r.filters = std::move (filters);
    r.suggestedName = std::move (suggestedName);
    r.startIn = startIn;
    return r;
}

// Runs the system's own dialog, modal to `parentWindow` (cw::AppWindow::nativeHandle()), and returns
// what the person chose: nothing when they cancelled. A save never asks twice: the system's
// dialog asks before replacing a file.
std::vector<std::filesystem::path> runFileDialog (void* parentWindow, const DialogRequest& request);

// A yes-or-no question in the system's own dialog, modal to `parentWindow`; true for `yes`.
bool askYesNo (void* parentWindow, const std::string& title, const std::string& question,
               const std::string& yes, const std::string& no);

// Opens the file manager at the file, selected where the system can, else at its folder.
void revealInFileManager (const std::filesystem::path& file);

std::filesystem::path userFolder (StartFolder which);

} // namespace conspire
