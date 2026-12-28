// VendorPresetApply.cpp — a vendor preset file put into a hosted plug-in, for both worker
// programs. ported: was VendorPresetLoader.h's applyVendorPresetInWorker, over the old
// framework's plug-in instance.

#include "HostedPlugin.h"
#include "WorkerCommon.h"

#include "HostTypes.h"
#include "VendorPreset.h"

#include <cb/Files.h>

namespace conspire::host::worker
{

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
        // PORT: the old worker also wrote the preset's name into Spire's controller state
        // (SpirePresetState.h: base64 of raw-deflate JSON); that needs a deflate of our own and
        // is not done, so Spire shows its previous preset's name.
        for (const auto& assignment : assignments)
            instrument.setValueFromHost (assignment.parameter, assignment.value);
        return true;
    }

    return instrument.applyComponentState (preset.componentState);
}

} // namespace conspire::host::worker
