#pragma once
// HoSTage's own effects: a reverb, a delay, a compressor and an EQ. They play in the rack like a
// plug-in's effect does, in this process, with no file to install and no window of their own;
// the Chain dock is where they are set. PluginCatalog knows nothing of them: findClass answers for
// them from builtInEffects(), and InstrumentHostService's instantiator makes them.
//
// None of them has a dry/wet control. The insert's own Mix is that control, for these as for a
// plug-in, so a reverb gives only its reverb; mixWhenInserted says where Mix starts.

#include "PluginCatalog.h"

#include <cr/Processor.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace conspire::host::builtin
{

inline constexpr const char* reverbId     = "hostage.builtin.reverb";
inline constexpr const char* delayId      = "hostage.builtin.delay";
inline constexpr const char* compressorId = "hostage.builtin.compressor";
inline constexpr const char* eqId         = "hostage.builtin.eq";

/** The module the built-in classes belong to: always present, never scanned, no file behind it. */
const ModuleRecord& effectsModule();

/** One of the classes above, or nullptr when `ceId` is not a built-in effect's. */
const PluginClassRecord* findEffect (const std::string& ceId);

/** Where an insert's Mix starts for this class: part way for the reverb and the delay, which add
    to the sound, full for what replaces it. 1 for anything that is not a built-in effect. */
float mixWhenInserted (const std::string& ceId);

/** `tempo` is asked for the beats per minute on the audio thread. nullptr for an unknown ceId. */
std::unique_ptr<cr::Processor> createEffect (const std::string& ceId, std::function<double()> tempo);

/** Whether this processor is one of these: it has no editor window to open. */
bool isEffect (const cr::Processor& processor);

/** One setting of one of these as it is now. */
struct SettingView
{
    float position = 0.0f;      // 0..1, as a parameter has it
    float real = 0.0f;          // in its own unit; a choice's number, for a choice
    bool off = false;           // a cut turned all the way out
    int choices = 0;            // how many there are to choose from; 0 for a value
    std::string text;
};

/** Nothing for a processor that is not one of these, or has no such setting. */
std::optional<SettingView> settingOf (const cr::Processor& processor, const std::string& id);

/** The time between two of the delay's echoes: a note of the song's tempo, or milliseconds. */
double delaySeconds (bool followsTempo, int note, double milliseconds, double tempo) noexcept;

} // namespace conspire::host::builtin
