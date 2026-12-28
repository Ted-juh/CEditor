// The wrapper may ask for descriptors before any instance exists. Resolve
// relative to this module, never the host executable or its working directory.
#include <cv/Json.h>
#include <clap/clap.h>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#ifdef _WIN32
 #include <windows.h>
#else
 #include <dlfcn.h>
#endif

namespace baked
{
namespace
{
namespace fs = std::filesystem;
fs::path directory()
{
    static int anchor;
   #ifdef _WIN32
    HMODULE module {};
    wchar_t path[32768];
    if (!GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                             reinterpret_cast<LPCWSTR> (&anchor), &module))
        throw std::runtime_error ("Cannot locate player module");
    auto n = GetModuleFileNameW (module, path, 32768);
    if (!n || n >= 32768) throw std::runtime_error ("Cannot locate player path");
    auto dir = fs::path (path).parent_path();
   #else
    Dl_info module {};
    if (!dladdr (&anchor, &module) || !module.dli_fname)
        throw std::runtime_error ("Cannot locate player module");
    auto dir = fs::canonical (module.dli_fname).parent_path();
   #endif
    if (dir.parent_path().filename() == "Contents") return dir.parent_path() / "Resources";
    return dir;
}

std::string readFile (const char* file)
{
    static const auto root = directory();
    std::ifstream input (root / file, std::ios::binary);
    if (!input) throw std::runtime_error (std::string ("Missing player file: ") + file);
    return {std::istreambuf_iterator<char> (input), {}};
}

struct Identity
{
    std::string id, name, vendor, version;
    Identity()
    {
        auto data = cv::parse (readFile ("identity.json"));
        auto read = [&] (const char* key) -> std::string
        {
            auto* value = data.find (key);
            if (!value || !value->isString() || value->asString().empty()
                || value->asString().find ('\0') != std::string::npos)
                throw std::runtime_error ("Invalid player identity");
            return value->asString();
        };
        id = read ("clapId");
        name = read ("productName");
        vendor = read ("vendor");
        version = read ("version");
    }
};

const Identity& identity()
{
    static const Identity data;
    return data;
}
}

std::string document() { return readFile ("panel.conspire"); }
std::string profiles() { return readFile ("profiles.json"); }
const char* playerId() { return identity().id.c_str(); }
const char* title() { return identity().name.c_str(); }

const clap_plugin_descriptor_t* sidecarDescriptor() noexcept
{
    try
    {
        const auto& data = identity();
        static const char* const features[] = { CLAP_PLUGIN_FEATURE_AUDIO_EFFECT, CLAP_PLUGIN_FEATURE_UTILITY, nullptr };
        static const clap_plugin_descriptor_t descriptor {
            CLAP_VERSION, data.id.c_str(), data.name.c_str(), data.vendor.c_str(),
            "https://github.com/Ted-juh/CEditor", "", "", data.version.c_str(), "Exported MIDI panel", features
        };
        return &descriptor;
    }
    catch (...) { return nullptr; }
}
}
