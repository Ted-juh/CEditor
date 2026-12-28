// Description.cpp — a scanned class as the PLUGIN element the catalogue keeps, and back.
//
// ported: the element was the old framework's plug-in description, written by its own
// serialiser and read back by it in the worker. The attributes HoSTage reads are the same
// (name, manufacturer, version, category, format, isInstrument, numInputs, numOutputs,
// uniqueId, ceId, ceSnapshot, ceClapId) and keep their meaning; `file` names the module and
// `ceClassId` the VST3 class (32 hex digits), which is what the worker now finds the class by.
// The ceId's middle part was the old framework's string hash of the module path and is FNV-1a 64
// now (WorkerHash.h), so a catalogue scanned before gets new ceIds once. An LV2 class's `file` is its
// bundle's folder and `ceLv2Uri` its plug-in URI; its ceId is "LV2-<uri>". An Audio Unit's `file`
// is audioUnitModule (it has no file of its own) and `ceAuComponent` its component, 24 hex digits;
// its ceId is "AU-<type>-<subtype>-<manufacturer>" with the four-character codes as text.

#include "HostedPlugin.h"
#include "WorkerCommon.h"

#include "MiniXml.h"
#include "WorkerHash.h"

namespace conspire::host::worker
{

namespace
{
std::string hexNoZeros (std::uint64_t value)
{
    auto text = hexOf (value, 16);
    const auto first = text.find_first_not_of ('0');
    return first == std::string::npos ? "0" : text.substr (first);
}

std::uint32_t parseHex (const std::string& text)
{
    try { return static_cast<std::uint32_t> (std::stoull (text, nullptr, 16)); }
    catch (...) { return 0; }
}
}

std::string auCodeText (std::uint32_t code)
{
    std::string text;
    for (int shift = 24; shift >= 0; shift -= 8)
    {
        const auto c = static_cast<char> ((code >> shift) & 0xff);
        if (c < 0x20 || c > 0x7e)
            return hexOf (code, 8);
        text += c;
    }
    return text;
}

std::string auClassId (const AuComponentId& id)
{
    return hexOf (id.type, 8) + hexOf (id.subtype, 8) + hexOf (id.manufacturer, 8);
}

std::optional<AuComponentId> parseAuClassId (const std::string& text)
{
    if (text.size() != 24 || text.find_first_not_of ("0123456789abcdefABCDEF") != std::string::npos)
        return std::nullopt;
    AuComponentId id;
    id.type = parseHex (text.substr (0, 8));
    id.subtype = parseHex (text.substr (8, 8));
    id.manufacturer = parseHex (text.substr (16, 8));
    return id;
}

std::string identifierString (const ScannedClass& c)
{
    if (c.format == "AudioUnit")
    {
        const auto id = parseAuClassId (c.classId).value_or (AuComponentId {});
        return "AU-" + auCodeText (id.type) + "-" + auCodeText (id.subtype) + "-" + auCodeText (id.manufacturer);
    }
    if (c.format == "CLAP" || c.format == "LV2")
        return c.format + "-" + c.classId;
    return c.format + "-" + c.name + "-" + workerHashHex (c.file) + "-" + hexNoZeros (c.uniqueId);
}

std::string descriptionXml (const ScannedClass& c, const std::string& snapshot)
{
    xml::Element e;
    e.tag = "PLUGIN";
    e.setAttribute ("name", c.name);
    e.setAttribute ("descriptiveName", c.name);
    e.setAttribute ("format", c.format);
    e.setAttribute ("category", c.category);
    e.setAttribute ("manufacturer", c.vendor);
    e.setAttribute ("version", c.version);
    e.setAttribute ("file", c.file);
    e.setAttribute ("uniqueId", hexNoZeros (c.uniqueId));
    e.setAttribute ("isInstrument", c.isInstrument ? "1" : "0");
    e.setAttribute ("numInputs", std::to_string (c.numInputs));
    e.setAttribute ("numOutputs", std::to_string (c.numOutputs));
    e.setAttribute ("isShell", "0");
    e.setAttribute (c.format == "CLAP" ? "ceClapId" : c.format == "LV2" ? "ceLv2Uri"
                        : c.format == "AudioUnit" ? "ceAuComponent" : "ceClassId", c.classId);
    e.setAttribute ("ceId", identifierString (c));
    if (! snapshot.empty())
        e.setAttribute ("ceSnapshot", snapshot);
    return xml::toString (e);
}

std::unique_ptr<HostedPlugin> loadFromDescription (const std::string& text, std::string& error)
{
    const auto parsed = xml::parse (text);
    if (! parsed.has_value() || ! parsed->hasTagName ("PLUGIN"))
    {
        error = "unreadable plug-in description";
        return {};
    }
    const auto format = parsed->getStringAttribute ("format", "VST3");
    const auto file = pathOfUtf8 (parsed->getStringAttribute ("file"));
    if (file.empty())
    {
        error = "the plug-in description names no module";
        return {};
    }
    if (format == "CLAP")
        return loadClap (file, parsed->getStringAttribute ("ceClapId"), error);
    if (format == "LV2")
        return loadLv2 (file, parsed->getStringAttribute ("ceLv2Uri"), error);
    if (format == "AudioUnit")
    {
       #if defined (__APPLE__)
        return loadAu (parsed->getStringAttribute ("ceAuComponent"), error);
       #else
        error = "Audio Units are hosted on macOS only";
        return {};
       #endif
    }
    if (format == "VST3")
        return loadVst3 (file, parsed->getStringAttribute ("ceClassId"),
                         parsed->getStringAttribute ("ceClassId").empty() ? parseHex (parsed->getStringAttribute ("uniqueId")) : 0u,
                         parsed->getStringAttribute ("name"), error);
    error = "plug-in format " + format + " is not hosted";
    return {};
}

} // namespace conspire::host::worker
