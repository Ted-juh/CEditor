// VendorPresetApply.cpp — a vendor preset file put into a hosted plug-in, for both worker
// programs. ported: was VendorPresetLoader.h's applyVendorPresetInWorker, over the old
// framework's plug-in instance.

#include "HostedPlugin.h"
#include "WorkerCommon.h"

#include "HostTypes.h"
#include "VendorPreset.h"

#include <cb/Files.h>
#include <ci/Image.h>   // inflateRaw

#include <optional>

namespace conspire::host::worker
{

namespace
{
std::uint64_t readLE (const std::uint8_t* data, int bytes)
{
    std::uint64_t v = 0;
    for (int i = bytes; --i >= 0;)
        v = (v << 8) | data[i];
    return v;
}

void putLE (Bytes& out, std::uint64_t v, int bytes)
{
    for (int i = 0; i < bytes; ++i)
        out.push_back ((std::uint8_t) (v >> (8 * i)));
}

/** A raw deflate stream (RFC 1951) of stored blocks: no compression, which every inflater reads. */
Bytes deflateStored (std::string_view data)
{
    Bytes out;
    size_t at = 0;
    do
    {
        const auto length = std::min<size_t> (data.size() - at, 65535);
        const bool last = at + length == data.size();
        out.push_back (last ? 1 : 0);   // BFINAL, BTYPE 00, padded to the byte
        putLE (out, length, 2);
        putLE (out, (std::uint16_t) ~length, 2);
        out.insert (out.end(), data.begin() + (std::ptrdiff_t) at, data.begin() + (std::ptrdiff_t) (at + length));
        at += length;
    } while (at < data.size());
    return out;
}

/** Spire 1.5 keeps its displayed name in the VST3 edit controller, separately from the sound
    parameters. Its controller state is NUL-terminated base64 of raw-deflate JSON; this is that
    state with preset_meta.name set, or nothing when it is not in that form (another version
    keeps it otherwise, and recall by parameters still works there). ported: was
    SpirePresetState.h's readSpireController and setSpirePresetName, over the old framework's
    state XML; the controller state is the .vstpreset chunk now, the same bytes. */
std::optional<Bytes> spireControllerNamed (const Bytes& controller, const std::string& name)
{
    std::string text (controller.begin(), controller.end());
    if (const auto end = text.find ('\0'); end != std::string::npos)
        text.resize (end);
    const auto compressed = cb::fromBase64 (text);
    if (! compressed)
        return std::nullopt;
    Bytes json;
    std::string error;
    constexpr size_t maxBytes = 4 * 1024 * 1024;
    if (! ci::inflateRaw (reinterpret_cast<const std::uint8_t*> (compressed->data()), compressed->size(),
                          json, maxBytes, error))
        return std::nullopt;

    auto state = fromJson (std::string_view (reinterpret_cast<const char*> (json.data()), json.size()));
    auto* root = objectOf (state);
    auto* meta = root != nullptr ? root->find ("preset_meta") : nullptr;
    auto* metaObject = meta != nullptr ? objectOf (*meta) : nullptr;
    const auto* current = metaObject != nullptr ? metaObject->find ("name") : nullptr;
    if (current == nullptr || ! current->isString())
        return std::nullopt;
    metaObject->set ("name", name);

    const auto deflated = deflateStored (toJson (state));
    const auto encoded = cb::toBase64 (std::string_view (reinterpret_cast<const char*> (deflated.data()), deflated.size()));
    Bytes terminated (encoded.begin(), encoded.end());
    terminated.push_back (0);
    return terminated;
}

/** The plug-in's state (the .vstpreset chunk layout, VST3PluginState) with its controller chunk
    replaced, so the name goes in alongside the component state it already has. */
void setSpirePresetName (HostedPlugin& instrument, const std::string& name)
{
    Bytes state;
    if (! instrument.getState (state) || state.size() < 48 || std::string_view ((const char*) state.data(), 4) != "VST3")
        return;
    const auto listOffset = readLE (state.data() + 40, 8);
    if (listOffset + 8 > state.size() || std::string_view ((const char*) state.data() + listOffset, 4) != "List")
        return;
    const auto entries = readLE (state.data() + listOffset + 4, 4);
    if (entries > 64 || listOffset + 8 + entries * 20 > state.size())
        return;
    std::optional<Bytes> component, controller;
    for (std::uint64_t i = 0; i < entries; ++i)
    {
        const auto* entry = state.data() + listOffset + 8 + i * 20;
        const auto offset = readLE (entry + 4, 8), length = readLE (entry + 12, 8);
        if (offset > state.size() || length > state.size() - offset)
            return;
        Bytes chunk (state.begin() + (std::ptrdiff_t) offset, state.begin() + (std::ptrdiff_t) (offset + length));
        if (std::string_view ((const char*) entry, 4) == "Comp") component = std::move (chunk);
        else if (std::string_view ((const char*) entry, 4) == "Cont") controller = std::move (chunk);
    }
    if (! component || ! controller)
        return;
    const auto named = spireControllerNamed (*controller, name);
    if (! named)
        return;

    Bytes update (state.begin(), state.begin() + 40);   // "VST3", the version and the class
    putLE (update, 48 + component->size() + named->size(), 8);
    update.insert (update.end(), component->begin(), component->end());
    update.insert (update.end(), named->begin(), named->end());
    update.insert (update.end(), { 'L', 'i', 's', 't' });
    putLE (update, 2, 4);
    update.insert (update.end(), { 'C', 'o', 'm', 'p' });
    putLE (update, 48, 8);
    putLE (update, component->size(), 8);
    update.insert (update.end(), { 'C', 'o', 'n', 't' });
    putLE (update, 48 + component->size(), 8);
    putLE (update, named->size(), 8);
    instrument.setState (update.data(), update.size());
}
} // namespace

/** A vendor preset put into the plug-in. Called only inside a disposable plug-in worker, on its
    message thread. Format parsing is shared with discovery (VendorPreset.h), so a file we cannot
    recall never becomes an apparently usable sound. ported: was VendorPresetLoader.h's
    applyVendorPresetInWorker, over the old framework's plug-in instance. */
bool applyVendorPresetInWorker (HostedPlugin& instrument, const fs::path& file)
{
    if (cb::lowerExtension (file) == "vstpreset")
        return instrument.applyPresetFile (file);

    // Anything else reaches here only from a preset folder that was assigned to this plug-in
    // and passed a test load: the file is the plug-in's own saved component state.
    if (! isNamedVendorPresetFile (file))
        return instrument.applyPresetFile (file);

    const auto preset = readVendorPreset (file);
    if (! preset || ! txt::equalsIgnoreCase (instrument.name(), preset.instrument)
        || ! txt::equalsIgnoreCase (instrument.vendor(), preset.manufacturer))
        return false;

    if (preset.sourceType == "h2p")
    {
        if (instrument.format() != "VST3") return false;
        // Zebra3 uses the same H2P text for component and controller state.
        // ported: the old worker wrapped it in the old framework's state XML; the state is the
        // .vstpreset chunk layout now, the same text in both chunks.
        Bytes state;
        state.insert (state.end(), { 'V', 'S', 'T', '3', 1, 0, 0, 0 });
        Bytes current;
        if (! instrument.getState (current) || current.size() < 48) return false;
        state.insert (state.end(), current.begin() + 8, current.begin() + 40);
        const auto text = preset.componentState;
        const auto putLE = [&state] (std::uint64_t v, int n) { for (int i = 0; i < n; ++i) state.push_back ((std::uint8_t) (v >> (8 * i))); };
        putLE (48 + 2 * text.size(), 8);
        state.insert (state.end(), text.begin(), text.end());
        state.insert (state.end(), text.begin(), text.end());
        state.insert (state.end(), { 'L', 'i', 's', 't' });
        putLE (2, 4);
        state.insert (state.end(), { 'C', 'o', 'm', 'p' });
        putLE (48, 8); putLE (text.size(), 8);
        state.insert (state.end(), { 'C', 'o', 'n', 't' });
        putLE (48 + text.size(), 8); putLE (text.size(), 8);
        if (! instrument.setState (state.data(), state.size())) return false;

        Bytes recalled;
        if (! instrument.getState (recalled) || recalled.size() < 48) return false;
        const auto recalledText = std::string (recalled.begin() + 48, recalled.end());
        return recalledText.find ("#pgm=" + pathText (file.filename())) != std::string::npos
            && recalledText.find ("#AM=" + preset.instrument) != std::string::npos;
    }

    if (preset.sourceType == "spire")
    {
        struct Assignment { size_t parameter; float value; };
        std::vector<Assignment> assignments;
        const auto& parameters = instrument.parameters();
        const auto* properties = objectOf (preset.parameters);
        if (properties == nullptr) return false;
        for (const auto& [key, value] : *properties)
        {
            std::optional<size_t> match;
            for (size_t i = 0; i < parameters.size(); ++i)
                if (parameters[i].name == key)
                {
                    if (match) return false;
                    match = i;
                }
            if (! match) return false;
            assignments.push_back ({ *match, static_cast<float> (doubleOf (value)) });
        }
        // Older SPF2 files predate these global sound controls. Do not inherit an offset
        // from the previously edited sound when importing one of those files.
        for (size_t i = 0; i < parameters.size(); ++i)
        {
            const auto& name = parameters[i].name;
            if ((name == "osc_all_pt" || name == "lfo_all_rt") && ! hasProp (preset.parameters, name))
                assignments.push_back ({ i, parameters[i].defaultValue });
        }
        // Resolve the complete map before touching the instance. Spire exposes its SPF2
        // parameter keys verbatim, avoiding a version-dependent binary-state layout.
        setSpirePresetName (instrument, preset.name);
        for (const auto& assignment : assignments)
            instrument.setValueFromHost (assignment.parameter, assignment.value);
        return true;
    }

    return instrument.applyComponentState (preset.componentState);
}

} // namespace conspire::host::worker
