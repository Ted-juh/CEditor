#pragma once
#include <cv/Json.h>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace baked
{
struct StandaloneState
{
    using Clock = std::chrono::steady_clock;
    std::string id;
    std::filesystem::path file;
    cv::Object panel, local, parameters;
    bool dirty = false;
    Clock::time_point nextSave {};

    StandaloneState (std::string identity, const cv::Value& document) : id (std::move (identity))
    {
        if (auto* scripting = document.find ("scripting"))
            if (auto* settings = scripting->find ("settings"); settings && settings->isObject())
                panel = settings->asObject();

        namespace fs = std::filesystem;
        fs::path root;
       #ifdef _WIN32
        if (auto* dir = _wgetenv (L"APPDATA")) root = dir;
       #else
        if (auto* dir = std::getenv ("XDG_CONFIG_HOME")) root = dir;
        if (!root.is_absolute())
            if (auto* home = std::getenv ("HOME")) root = fs::path (home) / ".config";
       #endif
        if (!root.is_absolute()) return;
        // The ID comes from the export. Never interpret it as a path.
        uint64_t hash = 14695981039346656037ull;
        for (unsigned char c : id) hash = (hash ^ c) * 1099511628211ull;
        file = root / "CONspire" / "Player" / (std::to_string (hash) + ".json");
        try
        {
            std::ifstream in (file, std::ios::binary);
            if (!in) return;
            auto data = cv::parse (std::string (std::istreambuf_iterator<char> (in), {}));
            auto* saved = data.find ("id");
            if (!saved || !saved->isString() || saved->asString() != id)
            {
                file.clear();
                return;
            }
            auto read = [&] (const char* key, cv::Object& dest)
            {
                if (auto* v = data.find (key); v && v->isObject()) dest = v->asObject();
            };
            read ("panel", panel);
            read ("local", local);
            read ("parameters", parameters);
        }
        catch (const std::exception& e) { std::fprintf (stderr, "Player settings: %s\n", e.what()); }
    }

    cv::Value session() const
    {
        cv::Object storage {{"panel", panel}, {"local", local}};
        return cv::Object {{"storage", storage}};
    }

    void change (bool parameter, const cv::Value& data)
    {
        auto* key = data.find (parameter ? "id" : "key");
        if (!key || !key->isString() || key->asString().empty()) return;
        auto* store = data.find ("store");
        bool useLocal = store && store->isString() && store->asString() == "local";
        auto& target = parameter ? parameters : (useLocal ? local : panel);
        auto* forget = data.find ("forget");
        if (!parameter && forget && forget->isBool() && forget->asBool())
            target.remove (key->asString());
        else if (auto* value = data.find ("value"); value && (!parameter || value->isNumber()))
            target.set (key->asString(), *value);
        else return;
        if (!dirty) nextSave = Clock::now() + std::chrono::milliseconds (250);
        dirty = true;
    }

    void flush (bool closing = false) noexcept
    {
        if (!dirty || file.empty() || (!closing && Clock::now() < nextSave)) return;
        try
        {
            cv::Object data {{"id", id}, {"panel", panel}, {"local", local}, {"parameters", parameters}};
            std::filesystem::create_directories (file.parent_path());
            auto temp = file;
            temp += "." + std::to_string (Clock::now().time_since_epoch().count()) + ".tmp";
            std::ofstream out;
            out.exceptions (std::ios::badbit | std::ios::failbit);
            out.open (temp, std::ios::binary);
            out << cv::write (data);
            out.close();
            std::filesystem::rename (temp, file);
            dirty = false;
        }
        catch (const std::exception& e)
        {
            std::fprintf (stderr, "Player settings: %s\n", e.what());
            nextSave = Clock::now() + std::chrono::seconds (5);
        }
    }

    ~StandaloneState() { flush (true); }
};
}
