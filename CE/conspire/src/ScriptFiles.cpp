#include "ScriptFiles.h"

#include "cb/Files.h"

#include <algorithm>
#include <cctype>

namespace fs = std::filesystem;

namespace conspire
{
namespace
{
    std::string text (const cv::Value& v, const char* key, std::string otherwise = {})
    {
        auto* f = v.find (key);
        return f != nullptr && f->isString() ? f->asString() : otherwise;
    }
    bool flag (const cv::Value& v, const char* key, bool otherwise)
    {
        auto* f = v.find (key);
        return f != nullptr && f->isBool() ? f->asBool() : otherwise;
    }
    std::string lower (std::string s)
    {
        for (auto& c : s) c = char (std::tolower (static_cast<unsigned char> (c)));
        return s;
    }
    bool has (const std::vector<std::string>& list, const std::string& item)
    {
        return std::find (list.begin(), list.end(), item) != list.end();
    }
    std::vector<std::string> typesFrom (const cv::Value& request)
    {
        std::vector<std::string> out;
        auto* v = request.find ("types");
        if (v == nullptr) return out;
        if (v->isArray())
        {
            for (auto& t : v->asArray())
                if (t.isString() && ! has (out, lower (t.asString()))) out.push_back (lower (t.asString()));
        }
        else if (v->isString() && ! v->asString().empty())
            out.push_back (lower (v->asString()));
        return out;
    }
    std::vector<FileFilter> filtersFor (const std::vector<std::string>& wanted)
    {
        FileFilter f;
        f.name = "Files";
        for (auto& t : wanted)
        {
            f.suffixes.push_back ("." + t);
            if (t == "mid") f.suffixes.push_back (".midi");
        }
        return { f };
    }
    cv::Value failed (const std::string& error) { return cv::Value (cv::Object { { "ok", false }, { "error", error } }); }
    cv::Value cancelled() { return cv::Value (cv::Object { { "ok", false }, { "cancelled", true } }); }

    // As a person sorts names: "2" before "10".
    bool naturalLess (const std::string& a, const std::string& b)
    {
        std::size_t i = 0, j = 0;
        while (i < a.size() && j < b.size())
        {
            if (std::isdigit (static_cast<unsigned char> (a[i])) && std::isdigit (static_cast<unsigned char> (b[j])))
            {
                auto si = i, sj = j;
                while (si < a.size() && a[si] == '0') ++si;
                while (sj < b.size() && b[sj] == '0') ++sj;
                auto ei = si, ej = sj;
                while (ei < a.size() && std::isdigit (static_cast<unsigned char> (a[ei]))) ++ei;
                while (ej < b.size() && std::isdigit (static_cast<unsigned char> (b[ej]))) ++ej;
                if (ei - si != ej - sj) return ei - si < ej - sj;
                if (auto c = a.compare (si, ei - si, b, sj, ej - sj); c != 0) return c < 0;
                i = ei; j = ej;
                continue;
            }
            const auto ca = std::tolower (static_cast<unsigned char> (a[i])), cb = std::tolower (static_cast<unsigned char> (b[j]));
            if (ca != cb) return ca < cb;
            ++i; ++j;
        }
        return a.size() - i < b.size() - j;
    }

    // A file's contents as base64; empty optional (and a reason) when it has gone or is too large.
    bool contents (const fs::path& file, std::string& base64, std::string& error)
    {
        std::error_code ec;
        const auto name = cb::utf8FromPath (file.filename());
        if (! fs::is_regular_file (file, ec)) { error = "\"" + name + "\" is no longer there"; return false; }
        const auto size = fs::file_size (file, ec);
        if (size > ScriptFiles::maxBytes)
        {
            error = "\"" + name + "\" is " + std::to_string (size) + " bytes, and a file can be up to 8 MB";
            return false;
        }
        auto bytes = cb::readFile (file);
        if (! bytes) { error = "\"" + name + "\" could not be read"; return false; }
        base64 = cb::toBase64 (*bytes);
        return true;
    }

    bool decode (const cv::Value& request, std::string& out, std::string& error)
    {
        auto bytes = cb::fromBase64 (text (request, "data"));
        if (! bytes) { error = "the data could not be read"; return false; }
        if (bytes->size() > ScriptFiles::maxBytes)
        {
            error = "it is " + std::to_string (bytes->size()) + " bytes, and a file can be up to 8 MB";
            return false;
        }
        out = std::move (*bytes);
        return true;
    }
}

ScriptFiles::ScriptFiles (Dialog d) : dialog (std::move (d)) {}

const std::vector<std::string>& ScriptFiles::types()
{
    static const std::vector<std::string> list { "syx", "mid", "json", "txt", "csv" };
    return list;
}

std::string ScriptFiles::typeOf (const fs::path& file)
{
    auto ext = cb::lowerExtension (file);
    if (! ext.empty() && ext[0] == '.') ext.erase (0, 1);
    return ext == "midi" ? std::string ("mid") : ext;
}

std::string ScriptFiles::typeOfName (const std::string& name)
{
    const auto dot = name.rfind ('.');
    if (dot == std::string::npos) return {};
    auto ext = lower (name.substr (dot + 1));
    return ext == "midi" ? std::string ("mid") : ext;
}

bool ScriptFiles::isPlainName (const std::string& name)
{
    bool blank = true;
    for (char c : name) if (! std::isspace (static_cast<unsigned char> (c))) blank = false;
    return ! blank && name.find ('/') == std::string::npos && name.find ('\\') == std::string::npos
        && name.find ("..") == std::string::npos && name.find (':') == std::string::npos && name != ".";
}

std::string ScriptFiles::newId()
{
    static const char* hex = "0123456789abcdef";
    std::string id;
    for (int half = 0; half < 2; ++half)
    {
        auto bits = random();
        for (int i = 0; i < 16; ++i, bits >>= 4) id += hex[bits & 15];
    }
    return id;
}

std::string ScriptFiles::add (const fs::path& file, bool canWrite, bool isFolder)
{
    const auto key = cb::utf8FromPath (file);
    if (auto it = idsByPath.find (key); it != idsByPath.end())
    {
        auto& entry = entries[it->second];
        entry.canWrite = entry.canWrite || canWrite;
        return it->second;
    }
    const auto id = newId();
    entries[id] = { file, canWrite, isFolder };
    idsByPath[key] = id;
    return id;
}

cv::Value ScriptFiles::describe (const std::string& id) const
{
    const auto& e = entries.at (id);
    std::error_code ec;
    const auto size = e.isFolder ? 0 : fs::file_size (e.file, ec);
    return cv::Value (cv::Object {
        { "id", id },
        { "name", cb::utf8FromPath (e.file.filename()) },
        { "type", e.isFolder ? std::string() : typeOf (e.file) },
        { "size", ec ? 0LL : static_cast<long long> (size) },
        { "canWrite", e.canWrite },
        { "isFolder", e.isFolder } });
}

const ScriptFiles::Entry* ScriptFiles::find (const cv::Value& request, bool folder, std::string& error) const
{
    const auto it = entries.find (text (request, "id"));
    if (it == entries.end())
    {
        error = folder ? "that is not a folder the person chose with ce.file.folder"
                       : "that is not a file the person chose with ce.file.open, save or folder";
        return nullptr;
    }
    if (it->second.isFolder != folder)
    {
        error = folder ? "that is a file, not a folder" : "that is a folder, not a file";
        return nullptr;
    }
    return &it->second;
}

cv::Array ScriptFiles::listing (const fs::path& dir, bool canWrite, const std::vector<std::string>& wanted)
{
    std::vector<fs::path> files;
    std::error_code ec;
    for (auto& entry : fs::directory_iterator (dir, ec))
        if (entry.is_regular_file (ec) && ! entry.is_symlink (ec))
            files.push_back (entry.path());
    std::sort (files.begin(), files.end(), [] (const fs::path& a, const fs::path& b)
               { return naturalLess (cb::utf8FromPath (a.filename()), cb::utf8FromPath (b.filename())); });
    cv::Array out;
    for (auto& f : files)
    {
        const auto t = typeOf (f);
        if (! has (types(), t) || (! wanted.empty() && ! has (wanted, t))) continue;
        out.push_back (describe (add (f, canWrite, false)));
    }
    return out;
}

cv::Value ScriptFiles::handle (const cv::Value& request)
{
    const auto op = text (request, "op");
    cv::Value out;
    if (op == "open") out = open (request);
    else if (op == "save") out = save (request);
    else if (op == "read") out = read (request);
    else if (op == "write") out = write (request);
    else if (op == "folder") out = folder (request);
    else if (op == "list") out = list (request);
    else if (op == "saveIn") out = saveIn (request);
    else if (op == "forget") { forgetAll(); out = cv::Value (cv::Object { { "ok", true } }); }
    else out = failed ("\"" + op + "\" is not something ce.file does");
    if (auto* id = request.find ("requestId")) out.asObject().set ("requestId", *id);
    return out;
}

cv::Value ScriptFiles::open (const cv::Value& request)
{
    const auto wanted = typesFrom (request);
    if (wanted.empty()) return failed ("types must name what to open, from syx, mid, json, txt and csv");
    for (auto& t : wanted)
        if (! has (types(), t)) return failed ("\"" + t + "\" is not a type ce.file opens: syx, mid, json, txt or csv");

    auto d = openRequest (text (request, "title", "Open"), filtersFor (wanted), flag (request, "multiple", false));
    const bool writable = flag (request, "writable", false);
    const bool readNow = flag (request, "read", true);
    const auto chosen = dialog (d);
    if (chosen.empty()) return cancelled();

    cv::Array files;
    std::string errors;
    auto note = [&errors] (const std::string& e) { errors += (errors.empty() ? "" : "; ") + e; };
    for (auto& f : chosen)
    {
        const auto name = cb::utf8FromPath (f.filename());
        if (! has (wanted, typeOf (f))) { note ("\"" + name + "\" is not one of the types asked for"); continue; }
        std::string base64, error;
        if (readNow && ! contents (f, base64, error)) { note (error); continue; }
        std::error_code ec;
        if (! readNow && fs::file_size (f, ec) > maxBytes) { note ("\"" + name + "\" is larger than 8 MB"); continue; }
        auto entry = describe (add (f, writable, false));
        if (readNow) entry.asObject().set ("data", base64);
        files.push_back (std::move (entry));
    }
    cv::Value out (cv::Object { { "ok", ! files.empty() }, { "files", cv::Value (std::move (files)) } });
    if (! errors.empty()) out.asObject().set ("error", errors);
    return out;
}

cv::Value ScriptFiles::save (const cv::Value& request)
{
    const auto name = text (request, "name");
    const auto type = typeOfName (name);
    if (! isPlainName (name) || ! has (types(), type))
        return failed ("the name must end in .syx, .mid, .json, .txt or .csv, and hold no folder");
    std::string data, error;
    if (! decode (request, data, error)) return failed (error);

    const auto chosen = dialog (saveRequest (text (request, "title", "Save"), filtersFor ({ type }), name));
    if (chosen.empty()) return cancelled();
    // The type the script asked for, whatever the person typed after the name.
    auto file = chosen.front();
    if (typeOf (file) != type) file.replace_extension ("." + type);
    if (! cb::writeFileAtomically (file, data))
        return failed ("\"" + cb::utf8FromPath (file.filename()) + "\" could not be written");
    return cv::Value (cv::Object { { "ok", true }, { "file", describe (add (file, true, false)) } });
}

cv::Value ScriptFiles::read (const cv::Value& request)
{
    std::string error;
    const auto* e = find (request, false, error);
    if (e == nullptr) return failed (error);
    std::string base64;
    if (! contents (e->file, base64, error)) return failed (error);
    return cv::Value (cv::Object { { "ok", true }, { "data", base64 } });
}

cv::Value ScriptFiles::write (const cv::Value& request)
{
    std::string error;
    const auto* e = find (request, false, error);
    if (e == nullptr) return failed (error);
    const auto name = cb::utf8FromPath (e->file.filename());
    if (! e->canWrite)
        return failed ("\"" + name + "\" may not be written: the person must save to it first, or open it with writable");
    std::string data;
    if (! decode (request, data, error)) return failed (error);
    if (! cb::writeFileAtomically (e->file, data)) return failed ("\"" + name + "\" could not be written");
    return cv::Value (cv::Object { { "ok", true } });
}

cv::Value ScriptFiles::folder (const cv::Value& request)
{
    const bool writable = flag (request, "writable", false);
    const auto chosen = dialog (folderRequest (text (request, "title", "Choose a folder")));
    std::error_code ec;
    if (chosen.empty() || ! fs::is_directory (chosen.front(), ec)) return cancelled();
    const auto dir = chosen.front();
    return cv::Value (cv::Object { { "ok", true }, { "file", describe (add (dir, writable, true)) },
                                   { "files", cv::Value (listing (dir, writable, {})) } });
}

cv::Value ScriptFiles::list (const cv::Value& request)
{
    std::string error;
    const auto* e = find (request, true, error);
    if (e == nullptr) return failed (error);
    const auto dir = e->file;
    const bool canWrite = e->canWrite;
    return cv::Value (cv::Object { { "ok", true }, { "files", cv::Value (listing (dir, canWrite, typesFrom (request))) } });
}

cv::Value ScriptFiles::saveIn (const cv::Value& request)
{
    std::string error;
    const auto* e = find (request, true, error);
    if (e == nullptr) return failed (error);
    if (! e->canWrite) return failed ("the folder was not chosen writable, so nothing may be written in it");
    const auto name = text (request, "name");
    if (! isPlainName (name)) return failed ("\"" + name + "\" is not a plain file name: no /, \\ or .. in it");
    const auto dir = e->file;
    const auto target = dir / cb::pathFromUtf8 (name);
    if (target.parent_path() != dir) return failed ("\"" + name + "\" is not a plain file name");
    if (! has (types(), typeOf (target))) return failed ("the name must end in .syx, .mid, .json, .txt or .csv");
    std::error_code ec;
    if (fs::exists (target, ec) && ! flag (request, "replace", false))
        return failed ("\"" + name + "\" is there already, and replace was not asked for");
    std::string data;
    if (! decode (request, data, error)) return failed (error);
    if (! cb::writeFileAtomically (target, data)) return failed ("\"" + name + "\" could not be written");
    return cv::Value (cv::Object { { "ok", true }, { "file", describe (add (target, true, false)) },
                                   { "files", cv::Value (listing (dir, true, {})) } });
}

} // namespace conspire
