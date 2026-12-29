#pragma once

// Lv2World — what an LV2 bundle says about its plug-ins, read from its Turtle (Turtle.h), ours
// (Modus Operandi plan, step 14). A bundle is a folder ending in .lv2: its manifest.ttl names the
// plug-ins, their binaries and the files that describe them (rdfs:seeAlso), and those files give
// the ports, the features a plug-in needs, its UIs and its presets. The scanner reads this to
// describe a bundle without running any of it; the live worker reads it to know what to connect.
//
// Only the bundle itself is read for the plug-in's data. Presets are also looked for in the other
// bundles beside it and in the user's LV2 folders (a preset bundle such as ZynAddSubFX.lv2presets
// sits beside the plug-in's).

#include "Turtle.h"

#include <cstdint>
#include <filesystem>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace conspire::host::worker::lv2
{

namespace uri
{
    inline constexpr const char* core    = "http://lv2plug.in/ns/lv2core#";
    inline constexpr const char* atom    = "http://lv2plug.in/ns/ext/atom#";
    inline constexpr const char* midi    = "http://lv2plug.in/ns/ext/midi#";
    inline constexpr const char* ui      = "http://lv2plug.in/ns/extensions/ui#";
    inline constexpr const char* externalUi = "http://kxstudio.sf.net/ns/lv2ext/external-ui#Widget";
    inline constexpr const char* pset    = "http://lv2plug.in/ns/ext/presets#";
    inline constexpr const char* state   = "http://lv2plug.in/ns/ext/state#";
    inline constexpr const char* pprops  = "http://lv2plug.in/ns/ext/port-props#";
    inline constexpr const char* pg      = "http://lv2plug.in/ns/ext/port-groups#";
    inline constexpr const char* rsz     = "http://lv2plug.in/ns/ext/resize-port#";
    inline constexpr const char* units   = "http://lv2plug.in/ns/extension/units#";
    inline constexpr const char* doap    = "http://usefulinc.com/ns/doap#";
    inline constexpr const char* foaf    = "http://xmlns.com/foaf/0.1/";
    inline constexpr const char* time    = "http://lv2plug.in/ns/ext/time#";
}

struct PortInfo
{
    enum class Type { audio, control, atom, cv, other };

    std::uint32_t index = 0;
    std::string symbol, name;
    Type type = Type::other;
    bool input = true;
    bool hasDefault = false, hasMinimum = false, hasMaximum = false;
    float defaultValue = 0.0f, minimum = 0.0f, maximum = 1.0f;
    bool integer = false, toggled = false, enumeration = false, logarithmic = false;
    bool optional = false;        // lv2:connectionOptional
    bool reportsLatency = false;  // lv2:reportsLatency, or designated lv2:latency
    bool sampleRateScaled = false;
    bool notOnGui = false;
    bool notAutomatic = false;    // pprops:notAutomatic: the plug-in asks hosts not to automate it
    std::string group;            // the name of its pg:group (lv2:name, else rdfs:label, else lv2:symbol)
    bool midi = false;            // an atom port that carries midi:MidiEvent
    bool timePosition = false;    // an atom port that takes time:Position
    std::string designation;      // lv2:designation, as an IRI
    std::string unit;             // units:unit, as an IRI
    std::uint32_t minimumSize = 0;  // rsz:minimumSize, for an atom port
    struct ScalePoint { float value; std::string label; };
    std::vector<ScalePoint> scalePoints;   // in value order
};

struct UiInfo
{
    std::string uri;
    std::string type;             // the UI class's IRI (ui:X11UI, ui:WindowsUI, ...)
    std::filesystem::path binary;
    std::filesystem::path bundle;
    std::vector<std::string> requiredFeatures, optionalFeatures, extensionData;
};

struct PresetInfo
{
    std::string uri;
    std::string label;
    std::filesystem::path bundle;
    std::vector<std::filesystem::path> files;   // where its port values and state are (rdfs:seeAlso)
};

struct PluginInfo
{
    std::string uri;
    std::string name, vendor, version;
    std::filesystem::path bundle, binary;
    std::vector<std::string> classes;      // rdf:type, lv2:Plugin's subclasses included
    bool instrument = false;
    std::vector<PortInfo> ports;           // in index order
    std::vector<std::string> requiredFeatures, optionalFeatures, extensionData;
    std::vector<UiInfo> uis;
    std::vector<PresetInfo> presets;

    int audioInputs() const;
    int audioOutputs() const;
    bool midiInput() const;
    bool midiOutput() const;
};

/** Every plug-in in `bundle` (its manifest and the files they point to). An empty list and no
    error: a bundle of something else (a specification, presets only). With `withPresets` the
    presets of each are gathered too, from this bundle and the ones around it. */
std::vector<PluginInfo> readBundle (const std::filesystem::path& bundle, bool withPresets, std::string& error);

/** The port values and state properties of a preset (or of a plug-in's default state, which
    has the same shape), read from its files. */
struct PresetData
{
    struct PortValue { std::string symbol; float value; };
    struct Property { std::string key; std::string type; std::vector<std::uint8_t> value; };
    std::vector<PortValue> ports;
    std::vector<Property> properties;   // value bytes as the type's atom body
    bool found = false;
};

/** Reads `subject`'s port values and state:state from `graph`. Relative paths are under `bundle`. */
PresetData presetDataOf (const ttl::Graph& graph, const ttl::Node& subject, const std::filesystem::path& bundle);
PresetData loadPreset (const PresetInfo& preset, std::string& error);
/** A plug-in's default state (state:state on the plug-in itself), if its data has one. */
PresetData loadDefaultState (const PluginInfo& plugin);

/** Why none of `plugin`'s UIs can be shown in the worker's window on this system, when it has
    UIs and none can be ("This plug-in's window needs Gtk, which HoSTage does not load"); empty
    when one can, or when it has none. The worker shows ui:X11UI on Linux, ui:WindowsUI on
    Windows and ui:CocoaUI on macOS, and loads no toolkit (Lv2Host.cpp). */
std::string uiRefusal (const PluginInfo& plugin);

/** The folders LV2 bundles are looked for in: LV2_PATH, else the platform's usual ones. */
std::vector<std::filesystem::path> searchPath();

} // namespace conspire::host::worker::lv2
