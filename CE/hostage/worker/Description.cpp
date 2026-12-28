// Description.cpp — a scanned class as the PLUGIN element the catalogue keeps, and back.
//
// ported: the element was the old framework's plug-in description, written by its own
// serialiser and read back by it in the worker. The attributes HoSTage reads are the same
// (name, manufacturer, version, category, format, isInstrument, numInputs, numOutputs,
// uniqueId, ceId, ceSnapshot, ceClapId) and keep their meaning; `file` names the module and
// `ceClassId` the VST3 class (32 hex digits), which is what the worker now finds the class by.
// The ceId's middle part was the old framework's string hash of the module path and is FNV-1a 64
// now (WorkerHash.h), so a catalogue scanned before gets new ceIds once. An LV2 class's `file` is its
// bundle's folder and `ceLv2Uri` its plug-in URI; its ceId is "LV2-<uri>".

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

std::string identifierString (const ScannedClass& c)
{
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
    e.setAttribute (c.format == "CLAP" ? "ceClapId" : c.format == "LV2" ? "ceLv2Uri" : "ceClassId", c.classId);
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
    if (format == "VST3")
        return loadVst3 (file, parsed->getStringAttribute ("ceClassId"),
                         parsed->getStringAttribute ("ceClassId").empty() ? parseHex (parsed->getStringAttribute ("uniqueId")) : 0u,
                         parsed->getStringAttribute ("name"), error);
    error = "plug-in format " + format + " is not hosted";
    return {};
}

} // namespace conspire::host::worker
