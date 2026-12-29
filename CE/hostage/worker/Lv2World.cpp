// Lv2World.cpp — reading an LV2 bundle's Turtle into PluginInfo (Lv2World.h says what is read).

#include "Lv2World.h"
#include <cb/Files.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

namespace conspire::host::worker::lv2
{

namespace fs = std::filesystem;
using ttl::Node;

namespace
{
std::string rdfType()  { return std::string (ttl::ns::rdf) + "type"; }
std::string seeAlso()  { return std::string (ttl::ns::rdfs) + "seeAlso"; }
std::string label()    { return std::string (ttl::ns::rdfs) + "label"; }
std::string core (const char* local) { return std::string (uri::core) + local; }

/** A literal's text, preferring one with no language or English. */
std::string textOf (const ttl::Graph& g, const Node& subject, const std::string& predicate)
{
    std::string any;
    for (const auto& n : g.objects (subject, predicate))
    {
        if (! n.isLiteral()) continue;
        if (n.language.empty() || n.language == "en" || n.language.rfind ("en-", 0) == 0) return n.value;
        if (any.empty()) any = n.value;
    }
    return any;
}

std::vector<std::string> iris (const ttl::Graph& g, const Node& subject, const std::string& predicate)
{
    std::vector<std::string> out;
    for (const auto& n : g.objects (subject, predicate))
        if (n.isIri()) out.push_back (n.value);
    return out;
}

fs::path pathOf (const Node& node)
{
    if (! node.isIri()) return {};
    if (auto path = ttl::pathOfFileUri (node.value)) return *path;
    return {};
}

std::string readText (const fs::path& file)
{
    std::ifstream input (file, std::ios::binary);
    std::ostringstream content;
    content << input.rdbuf();
    return content.str();
}

PortInfo readPort (const ttl::Graph& g, const Node& port)
{
    PortInfo p;
    if (const auto index = g.object (port, core ("index"))) p.index = (std::uint32_t) std::max (0.0, index->number());
    p.symbol = textOf (g, port, core ("symbol"));
    p.name = textOf (g, port, core ("name"));
    if (p.name.empty()) p.name = p.symbol;
    for (const auto& type : iris (g, port, rdfType()))
    {
        if (type == core ("AudioPort")) p.type = PortInfo::Type::audio;
        else if (type == core ("ControlPort")) p.type = PortInfo::Type::control;
        else if (type == core ("CVPort")) p.type = PortInfo::Type::cv;
        else if (type == std::string (uri::atom) + "AtomPort") p.type = PortInfo::Type::atom;
        else if (type == core ("OutputPort")) p.input = false;
        else if (type == core ("InputPort")) p.input = true;
    }
    if (const auto v = g.object (port, core ("default")); v && v->isLiteral()) { p.hasDefault = true; p.defaultValue = (float) v->number(); }
    if (const auto v = g.object (port, core ("minimum")); v && v->isLiteral()) { p.hasMinimum = true; p.minimum = (float) v->number(); }
    if (const auto v = g.object (port, core ("maximum")); v && v->isLiteral()) { p.hasMaximum = true; p.maximum = (float) v->number(); }
    for (const auto& property : iris (g, port, core ("portProperty")))
    {
        if (property == core ("integer")) p.integer = true;
        else if (property == core ("toggled")) p.toggled = true;
        else if (property == core ("enumeration")) p.enumeration = true;
        else if (property == core ("connectionOptional")) p.optional = true;
        else if (property == core ("reportsLatency")) p.reportsLatency = true;
        else if (property == core ("sampleRate")) p.sampleRateScaled = true;
        else if (property == std::string (uri::pprops) + "logarithmic") p.logarithmic = true;
        else if (property == std::string (uri::pprops) + "notOnGUI") p.notOnGui = true;
        else if (property == std::string (uri::pprops) + "notAutomatic") p.notAutomatic = true;
    }
    if (const auto group = g.object (port, std::string (uri::pg) + "group"))
    {
        p.group = textOf (g, *group, core ("name"));
        if (p.group.empty()) p.group = textOf (g, *group, label());
        if (p.group.empty()) p.group = textOf (g, *group, core ("symbol"));
    }
    if (const auto d = g.object (port, core ("designation")); d && d->isIri())
    {
        p.designation = d->value;
        if (p.designation == core ("latency") && ! p.input) p.reportsLatency = true;
    }
    if (const auto u = g.object (port, std::string (uri::units) + "unit"); u && u->isIri()) p.unit = u->value;
    for (const auto& supported : iris (g, port, std::string (uri::atom) + "supports"))
    {
        if (supported == std::string (uri::midi) + "MidiEvent") p.midi = true;
        if (supported == std::string (uri::time) + "Position") p.timePosition = true;
    }
    if (const auto size = g.object (port, std::string (uri::rsz) + "minimumSize"))
        p.minimumSize = (std::uint32_t) std::clamp (size->number(), 0.0, 64.0 * 1024 * 1024);
    for (const auto& point : g.objects (port, core ("scalePoint")))
    {
        const auto value = g.object (point, std::string (ttl::ns::rdf) + "value");
        if (! value) continue;
        p.scalePoints.push_back ({ (float) value->number(), textOf (g, point, label()) });
    }
    std::sort (p.scalePoints.begin(), p.scalePoints.end(), [] (const auto& a, const auto& b) { return a.value < b.value; });
    return p;
}

std::string vendorOf (const ttl::Graph& g, const Node& plugin)
{
    const auto maintainerName = [&g] (const Node& owner) -> std::string
    {
        for (const auto& m : g.objects (owner, std::string (uri::doap) + "maintainer"))
            if (auto name = textOf (g, m, std::string (uri::foaf) + "name"); ! name.empty()) return name;
        for (const auto& m : g.objects (owner, std::string (uri::doap) + "developer"))
            if (auto name = textOf (g, m, std::string (uri::foaf) + "name"); ! name.empty()) return name;
        return {};
    };
    if (auto name = maintainerName (plugin); ! name.empty()) return name;
    if (const auto project = g.object (plugin, core ("project")))
    {
        if (auto name = maintainerName (*project); ! name.empty()) return name;
        if (auto name = textOf (g, *project, std::string (uri::doap) + "name"); ! name.empty()) return name;
    }
    return {};
}

/** A version's numbers, in order ("1.10.2" is 1, 10, 2), to compare two by. */
std::vector<long long> versionNumbers (const std::string& text)
{
    std::vector<long long> numbers;
    // A prerelease sorts below its numeric release, regardless of rc number.
    // Ignore build metadata. Keep comparing numeric runs within a suffix.
    const auto core = text.substr (0, text.find ('+'));
    const auto dash = core.find ('-');
    for (std::size_t at = 0; at < core.size();)
    {
        if (at == dash)
        {
            while (! numbers.empty() && numbers.back() == 0) numbers.pop_back();
            numbers.push_back (-2);
        }
        if (! std::isdigit ((unsigned char) core[at])) { ++at; continue; }
        long long n = 0;
        for (; at < core.size() && std::isdigit ((unsigned char) core[at]); ++at)
            n = std::min (n * 10 + (text[at] - '0'), 1000000000000LL);
        numbers.push_back (n);
    }
    while (! numbers.empty() && numbers.back() == 0) numbers.pop_back();   // 1.0 is 1
    if (dash == std::string::npos) numbers.push_back (-1); // after prereleases, before the next patch
    return numbers;
}

/** The product's version as its maker wrote it: the newest release's doap:revision (`doap:release
    [ doap:revision "1.0.0" ]`, what an exported panel carries; a plug-in that lists its history has
    several, in no order Turtle promises), else a bare doap:revision on the plug-in, else
    lv2:minorVersion.microVersion, which is the plug-in's interface version and has no major part
    (an exported 1.0.0 read 0.0 by it alone). */
std::string versionOf (const ttl::Graph& g, const Node& plugin)
{
    const auto revision = std::string (uri::doap) + "revision";
    std::string newest;
    for (const auto& release : g.objects (plugin, std::string (uri::doap) + "release"))
        if (auto text = textOf (g, release, revision);
            ! text.empty() && (newest.empty() || versionNumbers (newest) < versionNumbers (text)))
            newest = std::move (text);
    if (! newest.empty()) return newest;
    if (auto text = textOf (g, plugin, revision); ! text.empty()) return text;
    const auto minor = g.object (plugin, core ("minorVersion"));
    const auto micro = g.object (plugin, core ("microVersion"));
    if (! minor && ! micro) return {};
    return std::to_string ((long long) (minor ? minor->number() : 0)) + "." + std::to_string ((long long) (micro ? micro->number() : 0));
}

void addFile (ttl::Graph& g, std::set<fs::path>& loaded, const fs::path& file, std::string& error)
{
    if (file.empty() || ! loaded.insert (file).second) return;
    std::error_code fileError;
    if (! fs::is_regular_file (file, fileError)) return;
    std::string problem;
    if (! g.parseFile (file, problem) && error.empty()) error = problem;
}

/** Presets for `plugins` in the bundle `graph` (its manifest) came from. */
void collectPresets (const ttl::Graph& g, const fs::path& bundle, std::map<std::string, std::vector<PresetInfo>>& out)
{
    const auto appliesTo = core ("appliesTo");
    for (const auto& t : g.triples())
    {
        if (t.predicate.value != appliesTo || ! t.object.isIri() || ! t.subject.isIri()) continue;
        const auto found = out.find (t.object.value);
        if (found == out.end()) continue;
        if (! g.has (t.subject, rdfType(), Node::iri (std::string (uri::pset) + "Preset"))) continue;
        auto& list = found->second;
        if (std::any_of (list.begin(), list.end(), [&t] (const auto& p) { return p.uri == t.subject.value; })) continue;
        PresetInfo preset;
        preset.uri = t.subject.value;
        preset.bundle = bundle;
        preset.label = textOf (g, t.subject, label());
        for (const auto& file : g.objects (t.subject, seeAlso()))
            if (auto path = pathOf (file); ! path.empty()) preset.files.push_back (path);
        list.push_back (std::move (preset));
    }
}

void fillPresetLabels (std::vector<PresetInfo>& presets)
{
    std::map<fs::path, std::unique_ptr<ttl::Graph>> graphs;
    for (auto& preset : presets)
    {
        if (! preset.label.empty()) continue;
        for (const auto& file : preset.files)
        {
            std::error_code error;
            if (fs::file_size (file, error) > 2 * 1024 * 1024 || error) continue;   // too big to read for a name
            auto& graph = graphs[file];
            if (! graph)
            {
                graph = std::make_unique<ttl::Graph>();
                std::string problem;
                graph->parseFile (file, problem);
            }
            preset.label = textOf (*graph, Node::iri (preset.uri), label());
            if (! preset.label.empty()) break;
        }
        if (preset.label.empty())
        {
            const auto cut = preset.uri.find_last_of ("#/");
            preset.label = cut == std::string::npos ? preset.uri : preset.uri.substr (cut + 1);
        }
    }
}

int countPorts (const PluginInfo& p, PortInfo::Type type, bool input)
{
    return (int) std::count_if (p.ports.begin(), p.ports.end(), [&] (const PortInfo& port) { return port.type == type && port.input == input; });
}

std::vector<std::uint8_t> bytesOf (const std::string& text, bool terminate)
{
    std::vector<std::uint8_t> out (text.begin(), text.end());
    if (terminate) out.push_back (0);
    return out;
}

template <class T> std::vector<std::uint8_t> bytesOf (T value)
{
    std::vector<std::uint8_t> out (sizeof (T));
    std::memcpy (out.data(), &value, sizeof (T));
    return out;
}

std::vector<std::uint8_t> base64 (const std::string& text)
{
    std::vector<std::uint8_t> out;
    std::uint32_t buffer = 0;
    int bits = 0;
    for (const auto c : text)
    {
        int v;
        if (c >= 'A' && c <= 'Z') v = c - 'A';
        else if (c >= 'a' && c <= 'z') v = c - 'a' + 26;
        else if (c >= '0' && c <= '9') v = c - '0' + 52;
        else if (c == '+' || c == '-') v = 62;
        else if (c == '/' || c == '_') v = 63;
        else continue;   // padding and white space
        buffer = (buffer << 6) | (std::uint32_t) v;
        bits += 6;
        if (bits >= 8)
        {
            bits -= 8;
            out.push_back ((std::uint8_t) (buffer >> bits));
        }
    }
    return out;
}
} // namespace

int PluginInfo::audioInputs() const  { return countPorts (*this, PortInfo::Type::audio, true); }
int PluginInfo::audioOutputs() const { return countPorts (*this, PortInfo::Type::audio, false); }
bool PluginInfo::midiInput() const
{
    return std::any_of (ports.begin(), ports.end(), [] (const PortInfo& p) { return p.type == PortInfo::Type::atom && p.input && p.midi; });
}
bool PluginInfo::midiOutput() const
{
    return std::any_of (ports.begin(), ports.end(), [] (const PortInfo& p) { return p.type == PortInfo::Type::atom && ! p.input && p.midi; });
}

std::vector<fs::path> searchPath()
{
    std::vector<fs::path> out;
    const auto add = [&out] (const fs::path& p)
    {
        std::error_code error;
        if (! p.empty() && fs::is_directory (p, error) && std::find (out.begin(), out.end(), p) == out.end()) out.push_back (p);
    };
   #if defined (_WIN32)
    const char separator = ';';
   #else
    const char separator = ':';
   #endif
    if (const auto variable = cb::pathFromEnvironment ("LV2_PATH"); ! variable.empty())
    {
        std::stringstream list (cb::utf8FromPath (variable));
        for (std::string item; std::getline (list, item, separator);)
            if (! item.empty()) add (cb::pathFromUtf8 (item));
        return out;
    }
   #if defined (_WIN32)
    if (const auto appData = cb::pathFromEnvironment ("APPDATA"); ! appData.empty()) add (appData / "LV2");
    if (const auto common = cb::pathFromEnvironment ("COMMONPROGRAMFILES"); ! common.empty()) add (common / "LV2");
   #elif defined (__APPLE__)
    if (const auto* home = std::getenv ("HOME")) add (fs::path (home) / "Library/Audio/Plug-Ins/LV2");
    add ("/Library/Audio/Plug-Ins/LV2");
   #else
    if (const auto* home = std::getenv ("HOME")) add (fs::path (home) / ".lv2");
    add ("/usr/local/lib/lv2");
    add ("/usr/lib/lv2");
   #endif
    return out;
}

std::vector<PluginInfo> readBundle (const fs::path& bundleToRead, bool withPresets, std::string& error)
{
    std::error_code fileError;
    const auto bundle = fs::weakly_canonical (bundleToRead, fileError);
    const auto manifest = bundle / "manifest.ttl";
    if (! fs::is_regular_file (manifest, fileError))
    {
        error = "the bundle has no manifest.ttl: " + ttl::pathText (bundle);
        return {};
    }

    ttl::Graph manifestGraph;
    if (! manifestGraph.parseFile (manifest, error)) return {};

    const auto pluginType = Node::iri (core ("Plugin"));
    const auto plugins = manifestGraph.subjects (rdfType(), pluginType);
    if (plugins.empty()) return {};

    // The plug-ins' own data: the manifest and every file it points to for a plug-in or a UI.
    ttl::Graph g;
    std::set<fs::path> loaded;
    std::string dataError;
    addFile (g, loaded, manifest, dataError);
    for (const auto& t : manifestGraph.triples())
    {
        if (t.predicate.value != seeAlso()) continue;
        const bool isPreset = manifestGraph.has (t.subject, rdfType(), Node::iri (std::string (uri::pset) + "Preset"));
        if (! isPreset) addFile (g, loaded, pathOf (t.object), dataError);
    }

    std::vector<PluginInfo> out;
    std::map<std::string, std::vector<PresetInfo>> presets;
    for (const auto& subject : plugins)
    {
        if (! subject.isIri()) continue;
        PluginInfo p;
        p.uri = subject.value;
        p.bundle = bundle;
        if (const auto binary = g.object (subject, core ("binary"))) p.binary = pathOf (*binary);
        p.name = textOf (g, subject, std::string (uri::doap) + "name");
        if (p.name.empty()) p.name = textOf (g, subject, label());
        if (p.name.empty()) p.name = p.uri;
        p.vendor = vendorOf (g, subject);
        p.version = versionOf (g, subject);
        p.classes = iris (g, subject, rdfType());
        p.requiredFeatures = iris (g, subject, core ("requiredFeature"));
        p.optionalFeatures = iris (g, subject, core ("optionalFeature"));
        p.extensionData = iris (g, subject, core ("extensionData"));
        for (const auto& port : g.objects (subject, core ("port")))
            p.ports.push_back (readPort (g, port));
        std::sort (p.ports.begin(), p.ports.end(), [] (const PortInfo& a, const PortInfo& b) { return a.index < b.index; });
        p.instrument = std::find (p.classes.begin(), p.classes.end(), core ("InstrumentPlugin")) != p.classes.end()
                    || (p.audioInputs() == 0 && p.audioOutputs() > 0 && p.midiInput());
        for (const auto& uiNode : g.objects (subject, std::string (uri::ui) + "ui"))
        {
            if (! uiNode.isIri()) continue;
            UiInfo ui;
            ui.uri = uiNode.value;
            ui.bundle = bundle;
            for (const auto& type : iris (g, uiNode, rdfType()))
                if ((type.rfind (uri::ui, 0) == 0 && type != std::string (uri::ui) + "UI") || type == uri::externalUi) { ui.type = type; break; }
            if (const auto binary = g.object (uiNode, std::string (uri::ui) + "binary")) ui.binary = pathOf (*binary);
            ui.requiredFeatures = iris (g, uiNode, core ("requiredFeature"));
            ui.optionalFeatures = iris (g, uiNode, core ("optionalFeature"));
            ui.extensionData = iris (g, uiNode, core ("extensionData"));
            p.uis.push_back (std::move (ui));
        }
        if (p.binary.empty())
        {
            if (error.empty()) error = "the plug-in " + p.uri + " names no binary";
            continue;
        }
        presets[p.uri];
        out.push_back (std::move (p));
    }
    if (error.empty() && out.empty() && ! dataError.empty()) error = dataError;

    if (withPresets && ! out.empty())
    {
        collectPresets (manifestGraph, bundle, presets);
        // Other bundles: the ones beside this one, and the user's and the system's LV2 folders.
        // Only a manifest that names one of these plug-ins is parsed.
        auto folders = searchPath();
        folders.insert (folders.begin(), bundle.parent_path());
        std::set<fs::path> seen { bundle };
        for (const auto& folder : folders)
            for (fs::directory_iterator it (folder, fs::directory_options::skip_permission_denied, fileError), end;
                 ! fileError && it != end; it.increment (fileError))
            {
                const auto other = it->path();
                if (! seen.insert (other).second || ! fs::is_regular_file (other / "manifest.ttl", fileError)) continue;
                const auto text = readText (other / "manifest.ttl");
                if (std::none_of (out.begin(), out.end(), [&text] (const PluginInfo& p) { return text.find (p.uri) != std::string::npos; }))
                    continue;
                ttl::Graph otherGraph;
                std::string problem;
                if (otherGraph.parse (text, ttl::fileUri (other / "manifest.ttl"), problem))
                    collectPresets (otherGraph, other, presets);
            }
        for (auto& p : out)
        {
            p.presets = std::move (presets[p.uri]);
            fillPresetLabels (p.presets);
        }
    }
    return out;
}

PresetData presetDataOf (const ttl::Graph& g, const Node& subject, const fs::path& bundle)
{
    PresetData data;
    for (const auto& port : g.objects (subject, core ("port")))
    {
        const auto symbol = textOf (g, port, core ("symbol"));
        const auto value = g.object (port, std::string (uri::pset) + "value");
        if (symbol.empty() || ! value) continue;
        data.ports.push_back ({ symbol, (float) value->number() });
        data.found = true;
    }
    const auto xsd = std::string (ttl::ns::xsd), atom = std::string (uri::atom);
    for (const auto& state : g.objects (subject, std::string (uri::state) + "state"))
    {
        const auto range = g.triples();
        for (const auto& t : range)
        {
            if (! (t.subject == state)) continue;
            PresetData::Property property;
            property.key = t.predicate.value;
            const auto& o = t.object;
            if (o.isIri())
            {
                property.type = atom + "URI";
                property.value = bytesOf (o.value, true);
            }
            else if (! o.isLiteral())
                continue;   // an object or a vector: not read in this version
            else if (o.datatype.empty() || o.datatype == xsd + "string" || o.datatype == atom + "String")
            {
                property.type = atom + "String";
                property.value = bytesOf (o.value, true);
            }
            else if (o.datatype == xsd + "int" || o.datatype == xsd + "integer" || o.datatype == atom + "Int")
            {
                const auto v = std::strtoll (o.value.c_str(), nullptr, 10);
                if (v >= INT32_MIN && v <= INT32_MAX) { property.type = atom + "Int"; property.value = bytesOf ((std::int32_t) v); }
                else { property.type = atom + "Long"; property.value = bytesOf ((std::int64_t) v); }
            }
            else if (o.datatype == xsd + "long" || o.datatype == atom + "Long")
            {
                property.type = atom + "Long";
                property.value = bytesOf ((std::int64_t) std::strtoll (o.value.c_str(), nullptr, 10));
            }
            else if (o.datatype == xsd + "float" || o.datatype == xsd + "decimal" || o.datatype == atom + "Float")
            {
                property.type = atom + "Float";
                property.value = bytesOf ((float) o.number());
            }
            else if (o.datatype == xsd + "double" || o.datatype == atom + "Double")
            {
                property.type = atom + "Double";
                property.value = bytesOf (o.number());
            }
            else if (o.datatype == xsd + "boolean" || o.datatype == atom + "Bool")
            {
                property.type = atom + "Bool";
                property.value = bytesOf ((std::int32_t) (o.value == "true" || o.value == "1"));
            }
            else if (o.datatype == atom + "Path")
            {
                property.type = atom + "Path";
                auto path = cb::pathFromUtf8 (o.value);
                if (path.is_relative()) path = bundle / path;
                property.value = bytesOf (ttl::pathText (path), true);
            }
            else if (o.datatype == xsd + "base64Binary")
            {
                property.type = atom + "Chunk";
                property.value = base64 (o.value);
            }
            else
            {
                // A type of the plug-in's own, written as text: kept as its text.
                property.type = o.datatype;
                property.value = bytesOf (o.value, true);
            }
            data.properties.push_back (std::move (property));
            data.found = true;
        }
    }
    return data;
}

PresetData loadPreset (const PresetInfo& preset, std::string& error)
{
    ttl::Graph g;
    for (const auto& file : preset.files)
    {
        std::string problem;
        if (! g.parseFile (file, problem)) error = problem;
    }
    auto data = presetDataOf (g, Node::iri (preset.uri), preset.bundle);
    if (! data.found && error.empty()) error = "the preset has no values: " + preset.uri;
    return data;
}

PresetData loadDefaultState (const PluginInfo& plugin)
{
    std::string error;
    ttl::Graph g;
    g.parseFile (plugin.bundle / "manifest.ttl", error);
    ttl::Graph manifest;
    manifest.parseFile (plugin.bundle / "manifest.ttl", error);
    for (const auto& file : manifest.objects (Node::iri (plugin.uri), seeAlso()))
        if (auto path = pathOf (file); ! path.empty()) g.parseFile (path, error);
    PresetData data;
    const auto subject = Node::iri (plugin.uri);
    if (! g.object (subject, std::string (uri::state) + "state")) return data;
    data = presetDataOf (g, subject, plugin.bundle);
    data.ports.clear();   // lv2:port on the plug-in is its ports, not values
    return data;
}

} // namespace conspire::host::worker::lv2
