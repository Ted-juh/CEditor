#include "Platform.h"

#include "cb/Files.h"

#if defined(_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <shlobj.h>
 #include <shobjidl.h>
#elif defined(__APPLE__)
 // macOS: PlatformMac.mm, in Objective-C++ (cmake/MacDialogs.cmake adds it).
#else
 #include <gtk/gtk.h>
#endif

namespace conspire
{
namespace fs = std::filesystem;

#if defined(_WIN32)

namespace
{
    template <typename T> struct Com
    {
        T* p = nullptr;
        ~Com() { if (p) p->Release(); }
        T** operator&() { return &p; }
        T* operator->() const { return p; }
        explicit operator bool() const { return p != nullptr; }
    };

    std::wstring wide (const std::string& utf8) { return cb::pathFromUtf8 (utf8).wstring(); }

    fs::path pathOf (IShellItem* item)
    {
        PWSTR name = nullptr;
        fs::path result;
        if (SUCCEEDED (item->GetDisplayName (SIGDN_FILESYSPATH, &name)) && name != nullptr)
            result = fs::path (name);
        CoTaskMemFree (name);
        return result;
    }
}

fs::path userFolder (StartFolder which)
{
    PWSTR folder = nullptr;
    fs::path result;
    if (SUCCEEDED (SHGetKnownFolderPath (which == StartFolder::pictures ? FOLDERID_Pictures : FOLDERID_Documents,
                                         0, nullptr, &folder)))
        result = fs::path (folder);
    CoTaskMemFree (folder);
    return result;
}

std::vector<fs::path> runFileDialog (void* parentWindow, const DialogRequest& request)
{
    // Even an existing web view apartment (S_FALSE) needs a matching release.
    struct ComApartment
    {
        HRESULT result = CoInitializeEx (nullptr, COINIT_APARTMENTTHREADED);
        ~ComApartment() { if (SUCCEEDED (result)) CoUninitialize(); }
    } apartment;

    std::vector<fs::path> chosen;
    {
        Com<IFileDialog> dialog;
        if (FAILED (CoCreateInstance (request.save ? CLSID_FileSaveDialog : CLSID_FileOpenDialog, nullptr,
                                      CLSCTX_INPROC_SERVER, IID_PPV_ARGS (&dialog))))
            return chosen;

        FILEOPENDIALOGOPTIONS options = 0;
        dialog->GetOptions (&options);
        options |= FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR;
        options |= request.save ? FOS_OVERWRITEPROMPT : FOS_FILEMUSTEXIST;
        if (request.multiple && ! request.save)
            options |= FOS_ALLOWMULTISELECT;
        if (request.folder && ! request.save)
            options |= FOS_PICKFOLDERS;
        dialog->SetOptions (options);

        if (! request.title.empty())
            dialog->SetTitle (wide (request.title).c_str());

        // The filter strings must outlive SetFileTypes' use of them: keep them here.
        std::vector<std::wstring> names, specs;
        for (auto& f : request.filters)
        {
            std::string spec;
            for (auto& s : f.suffixes)
                spec += (spec.empty() ? "*" : ";*") + s;
            names.push_back (wide (f.name));
            specs.push_back (wide (spec));
        }
        std::vector<COMDLG_FILTERSPEC> types;
        for (std::size_t i = 0; i < names.size(); ++i)
            types.push_back ({ names[i].c_str(), specs[i].c_str() });
        if (! types.empty())
        {
            dialog->SetFileTypes (UINT (types.size()), types.data());
            dialog->SetFileTypeIndex (1);
            if (! request.filters.front().suffixes.empty())
                dialog->SetDefaultExtension (wide (request.filters.front().suffixes.front().substr (1)).c_str());
        }

        if (auto folder = userFolder (request.startIn); ! folder.empty())
        {
            Com<IShellItem> item;
            if (SUCCEEDED (SHCreateItemFromParsingName (folder.c_str(), nullptr, IID_PPV_ARGS (&item))))
                dialog->SetFolder (item.p);
        }
        if (request.save && ! request.suggestedName.empty())
            dialog->SetFileName (wide (request.suggestedName).c_str());

        if (SUCCEEDED (dialog->Show (static_cast<HWND> (parentWindow))))
        {
            if (request.save)
            {
                Com<IShellItem> result;
                if (SUCCEEDED (dialog->GetResult (&result)))
                    if (auto p = pathOf (result.p); ! p.empty())
                        chosen.push_back (p);
            }
            else
            {
                Com<IFileOpenDialog> open;
                Com<IShellItemArray> results;
                if (SUCCEEDED (dialog->QueryInterface (IID_PPV_ARGS (&open))) && SUCCEEDED (open->GetResults (&results)))
                {
                    DWORD count = 0;
                    results->GetCount (&count);
                    for (DWORD i = 0; i < count; ++i)
                    {
                        Com<IShellItem> item;
                        if (SUCCEEDED (results->GetItemAt (i, &item)))
                            if (auto p = pathOf (item.p); ! p.empty())
                                chosen.push_back (p);
                    }
                }
            }
        }
    }

    return chosen;
}

void revealInFileManager (const fs::path& file)
{
    std::error_code error;
    if (fs::exists (file, error))
    {
        if (PIDLIST_ABSOLUTE item = ILCreateFromPathW (file.c_str()))
        {
            SHOpenFolderAndSelectItems (item, 0, nullptr, 0);
            ILFree (item);
            return;
        }
    }
    // Only a folder, and only to look into: "open" on anything else runs it, and the parent of a
    // path that does not exist can be a program ("C:\Windows\System32\calc.exe\x").
    const auto folder = file.parent_path();
    if (fs::is_directory (folder, error))
        ShellExecuteW (nullptr, L"explore", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

bool askYesNo (void* parentWindow, const std::string& title, const std::string& question,
               const std::string& yes, const std::string& no)
{
    // The system's message box has Yes and No; the question names what each means.
    const auto text = wide (question + "\n\nYes: " + yes + ".   No: " + no + ".");
    return MessageBoxW (static_cast<HWND> (parentWindow), text.c_str(), wide (title).c_str(),
                        MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES;
}

#elif defined(__APPLE__)

// All four are in PlatformMac.mm.

#else

namespace
{
    // GTK's patterns match case; a suffix of letters matches either case this way: ".png" -> "*.[pP][nN][gG]".
    std::string anyCase (const std::string& suffix)
    {
        std::string pattern = "*";
        for (char c : suffix)
        {
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))
            {
                const char lower = char (c | 0x20), upper = char (lower - 32);
                pattern += std::string ("[") + lower + upper + "]";
            }
            else
                pattern += c;
        }
        return pattern;
    }
}

fs::path userFolder (StartFolder which)
{
    if (const char* folder = g_get_user_special_dir (which == StartFolder::pictures ? G_USER_DIRECTORY_PICTURES
                                                                                   : G_USER_DIRECTORY_DOCUMENTS))
        return cb::pathFromUtf8 (folder);
    return cb::pathFromUtf8 (g_get_home_dir());
}

std::vector<fs::path> runFileDialog (void* parentWindow, const DialogRequest& request)
{
    std::vector<fs::path> chosen;
    auto* dialog = gtk_file_chooser_native_new (request.title.c_str(),
                                                parentWindow != nullptr ? GTK_WINDOW (parentWindow) : nullptr,
                                                request.save ? GTK_FILE_CHOOSER_ACTION_SAVE
                                                : request.folder ? GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER
                                                : GTK_FILE_CHOOSER_ACTION_OPEN,
                                                request.save ? "_Save" : request.folder ? "_Choose" : "_Open", "_Cancel");
    auto* chooser = GTK_FILE_CHOOSER (dialog);
    gtk_file_chooser_set_local_only (chooser, TRUE);
    if (request.save)
        gtk_file_chooser_set_do_overwrite_confirmation (chooser, TRUE);
    else
        gtk_file_chooser_set_select_multiple (chooser, request.multiple ? TRUE : FALSE);

    for (auto& f : request.filters)
    {
        auto* filter = gtk_file_filter_new();
        gtk_file_filter_set_name (filter, f.name.c_str());
        for (auto& s : f.suffixes)
            gtk_file_filter_add_pattern (filter, anyCase (s).c_str());
        gtk_file_chooser_add_filter (chooser, filter); // the chooser takes it
    }

    const auto folder = userFolder (request.startIn);
    gtk_file_chooser_set_current_folder (chooser, folder.c_str());
    if (request.save && ! request.suggestedName.empty())
        gtk_file_chooser_set_current_name (chooser, request.suggestedName.c_str());

    if (gtk_native_dialog_run (GTK_NATIVE_DIALOG (dialog)) == GTK_RESPONSE_ACCEPT)
    {
        GSList* files = gtk_file_chooser_get_filenames (chooser);
        for (auto* item = files; item != nullptr; item = item->next)
        {
            chosen.push_back (fs::path (static_cast<const char*> (item->data)));
            g_free (item->data);
        }
        g_slist_free (files);
    }
    g_object_unref (dialog);
    return chosen;
}

void revealInFileManager (const fs::path& file)
{
    std::error_code error;
    const auto folder = fs::is_directory (file, error) ? file : file.parent_path();
    // Only a folder: the default program for anything else is not a file manager.
    if (! fs::is_directory (folder, error))
        return;
    if (gchar* uri = g_filename_to_uri (folder.c_str(), nullptr, nullptr))
    {
        g_app_info_launch_default_for_uri (uri, nullptr, nullptr);
        g_free (uri);
    }
}

bool askYesNo (void* parentWindow, const std::string& title, const std::string& question,
               const std::string& yes, const std::string& no)
{
    auto* dialog = gtk_message_dialog_new (parentWindow != nullptr ? GTK_WINDOW (parentWindow) : nullptr,
                                           GTK_DIALOG_MODAL, GTK_MESSAGE_QUESTION, GTK_BUTTONS_NONE, "%s", question.c_str());
    gtk_window_set_title (GTK_WINDOW (dialog), title.c_str());
    gtk_dialog_add_button (GTK_DIALOG (dialog), no.c_str(), GTK_RESPONSE_NO);
    gtk_dialog_add_button (GTK_DIALOG (dialog), yes.c_str(), GTK_RESPONSE_YES);
    gtk_dialog_set_default_response (GTK_DIALOG (dialog), GTK_RESPONSE_NO);
    const bool allowed = gtk_dialog_run (GTK_DIALOG (dialog)) == GTK_RESPONSE_YES;
    gtk_widget_destroy (dialog);
    return allowed;
}

#endif

} // namespace conspire
