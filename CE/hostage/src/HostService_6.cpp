// HostService_6.cpp — InstrumentHostService, old lines 17535–22495 (CE/hostage/PORTING.md, "The
// ranges"): libraryAvailability, syncLibrary, the catalogue, rack captures, emitLibrary, preset and
// program scans, beatbox, build pads, preset audition, sound comparison, library loads, soundcheck,
// changes, surface cues and meters, setlist preloads, failover, surface slots and layouts, the
// Mackie section, surface pages, pads and controls, tool pages, recompilePerformance; the capture
// helpers, retrospective clips, freeze, MIDI loops, range capture, macro learn and gesture
// recording, through cancelGestureRecording.

#include "HostCount.h"
#include "HostServiceAll.h"
#include "ChordText.h"
#include "HeldGesture.h"

#include <cstring>

namespace conspire::host
{

// -- range 6's gap helpers: what the old framework gave and the ported types do not ------------
namespace
{
/** Every character of `text` is one of `allowed` (UTF-8 aware: each code point is looked for). */
bool containsOnlyCharacters (const std::string& text, const std::string& allowed)
{
    const auto permitted = txt::codePoints (allowed);
    for (const auto c : txt::codePoints (text))
        if (std::find (permitted.begin(), permitted.end(), c) == permitted.end()) return false;
    return true;
}

/** ported: the old processor had programs; a cr::Processor does not, and only the isolated
    worker's proxy keeps a program list. Anything else has none. */
int processorProgramCount (cr::Processor& processor)
{
    auto* proxy = dynamic_cast<IsolatedPluginProxy*> (&processor);
    return proxy != nullptr ? proxy->getNumPrograms() : 0;
}
std::string processorProgramName (cr::Processor& processor, int index)
{
    auto* proxy = dynamic_cast<IsolatedPluginProxy*> (&processor);
    return proxy != nullptr ? proxy->getProgramName (index) : std::string();
}
int processorCurrentProgram (cr::Processor& processor)
{
    auto* proxy = dynamic_cast<IsolatedPluginProxy*> (&processor);
    return proxy != nullptr ? proxy->getCurrentProgram() : 0;
}
void setProcessorProgram (cr::Processor& processor, int index)
{
    if (auto* proxy = dynamic_cast<IsolatedPluginProxy*> (&processor))
        proxy->setCurrentProgram (index);
}

/** The component's own state out of a VST3 plug-in's state as the worker hands it over: a
    .vstpreset's layout (worker/Vst3Host.cpp, writePresetChunks), a header, the chunks, then a
    list saying where each chunk is. Empty when the bytes are not that, or hold no "Comp" chunk. */
std::vector<std::uint8_t> componentChunkOfState (const std::vector<std::uint8_t>& state)
{
    const auto size = (std::uint64_t) state.size();
    const auto little = [&state] (std::uint64_t at, int bytes)
    {
        std::uint64_t value = 0;
        for (int i = 0; i < bytes; ++i) value |= (std::uint64_t) state[(std::size_t) at + (std::size_t) i] << (8 * i);
        return value;
    };
    if (size < 48 || std::memcmp (state.data(), "VST3", 4) != 0) return {};
    const auto list = little (40, 8);
    if (list > size - 8 || std::memcmp (state.data() + list, "List", 4) != 0) return {};
    const auto entries = little (list + 4, 4);
    if (entries > 64 || entries * 20 > size - 8 - list) return {};
    for (std::uint64_t i = 0; i < entries; ++i)
    {
        const auto entry = list + 8 + i * 20;
        if (std::memcmp (state.data() + entry, "Comp", 4) != 0) continue;
        const auto offset = little (entry + 4, 8), length = little (entry + 12, 8);
        if (offset > size || length > size - offset) return {};
        return { state.begin() + (std::ptrdiff_t) offset, state.begin() + (std::ptrdiff_t) (offset + length) };
    }
    return {};
}

/** ported: the rack takes its MIDI as cr::MidiEvents, the service builds a cm::MidiBuffer. */
cr::MidiEvents rackEvents (const cm::MidiBuffer& buffer)
{
    int bytes = 0;
    for (const auto& e : buffer) bytes += e.message.getRawDataSize();
    cr::MidiEvents events (std::max (1, buffer.getNumEvents()), std::max (1, bytes));
    for (const auto& e : buffer)
        events.add (e.samplePosition, e.message.getRawData(), e.message.getRawDataSize());
    return events;
}

/** ported: the rack's soundcheck meter is cr::SoundcheckMeter, whose reading has the same fields
    as ours; read it into ours. */
bool readRackSoundcheck (const cr::SoundcheckMeter& meter, SoundcheckMeter::Reading& out)
{
    cr::SoundcheckMeter::Reading reading;
    if (! meter.read (reading)) return false;
    out.token = reading.token;
    out.samples = reading.samples;
    out.energy = reading.energy;
    out.seconds = reading.seconds;
    out.peak = reading.peak;
    out.invalid = reading.invalid;
    return true;
}

/** ported: the old processor listed its parameters; a cr::Processor that has any is also a
    cr::ParameterOwner. */
std::vector<cr::Parameter*> processorParameters (cr::Processor& processor)
{
    auto* owner = dynamic_cast<cr::ParameterOwner*> (&processor);
    return owner != nullptr ? owner->getParameters() : std::vector<cr::Parameter*>();
}

/** ported: the rack carries a page's screen layout as the value it was saved as; the old rack
    model read it into widgets on load (RackModel.cpp, screenLayoutFromVar). The same read. */
std::vector<ctrl49::LayoutWidget> screenLayoutWidgets (const cv::Value& layout)
{
    std::vector<ctrl49::LayoutWidget> out;
    const auto* widgets = arrayOf (prop (layout, "widgets"));
    if (widgets == nullptr)
        return out;
    const auto isWhole = [] (const cv::Value& v) { return v.isInt(); };
    for (const auto& w : *widgets)
    {
        ctrl49::WidgetKind kind = ctrl49::WidgetKind::dial;
        if (out.size() == ctrl49::kMaxLayoutWidgets
            || ! w.isObject() || ! ctrl49::widgetKindFromName (textOf (prop (w, "kind")), kind))
            continue;
        const auto& control = prop (w, "control");
        const auto& index = prop (control, "index");
        const auto& text = prop (w, "text");
        auto widget = ctrl49::sanitizedWidget (kind, doubleOf (prop (w, "x")), doubleOf (prop (w, "y")),
                                               doubleOf (prop (w, "w")), doubleOf (prop (w, "h")),
                                               textOf (prop (control, "kind")),
                                               isWhole (index) ? intOf (index) : -1,
                                               text.isString() ? firstCharacters (text.asString(), (int) ctrl49::kMaxWidgetLabel)
                                                               : std::string());
        if (kind == ctrl49::WidgetKind::envelope)
            if (const auto* stages = arrayOf (prop (w, "controls")))
                for (std::size_t i = 0; i < std::min ((std::size_t) 4, stages->size()); ++i)
                {
                    const auto& stage = (*stages)[i];
                    const auto& at = prop (stage, "index");
                    widget.stages[i] = ctrl49::sanitizedControl (textOf (prop (stage, "kind")), isWhole (at) ? intOf (at) : -1);
                }
        if (kind == ctrl49::WidgetKind::strip)
            ctrl49::setStripRun (widget, prop (w, "first").isNull() ? 1 : intOf (prop (w, "first")),
                                 prop (w, "count").isNull() ? ctrl49::kSwitchCount : intOf (prop (w, "count")));
        if (kind == ctrl49::WidgetKind::meter)
        {
            const auto& source = prop (w, "source");
            const auto& at = prop (source, "index");
            if (textOf (prop (source, "kind")) == "part" && isWhole (at)
                && intOf (at) >= 0 && intOf (at) < ctrl49::kMaxMeterPart)
                widget.meterPart = intOf (at);
        }
        out.push_back (std::move (widget));
    }
    return out;
}

/** How many steps a command sequence holds (the rack keeps the steps as a value). */
int stepCount (const cv::Value& steps) { return sizeOf (steps); }

/** Every `from` in `text`, in any case, made `to` (the old string's replace, ignoring case). */
std::string replaceIgnoringCase (const std::string& text, const std::string& from, const std::string& to)
{
    if (from.empty()) return text;
    std::string out;
    std::size_t at = 0;
    for (;;)
    {
        const auto rest = std::string_view (text).substr (at);
        const auto hit = txt::indexOfIgnoreCase (rest, from);
        if (hit < 0) { out.append (rest); return out; }
        out.append (rest.substr (0, (std::size_t) hit));
        out.append (to);
        at += (std::size_t) hit + from.size();
    }
}

/** ported: the rack answers chordsLive as a value (cp/RackStages.cpp writes it); the fields the
    old struct had, read back. */
struct ChordsLiveView
{
    bool present = false;
    int lastChord = -1;
    std::uint32_t pads = 0;
    std::vector<int> padChords;
};
std::vector<int> stringsOrNumbers (const cv::Value& list)
{
    std::vector<int> out;
    if (const auto* items = arrayOf (list))
        for (const auto& item : *items) out.push_back (intOf (item));
    return out;
}
ChordsLiveView chordsLiveOf (const cv::Value& live)
{
    ChordsLiveView out;
    out.present = boolOf (prop (live, "present"));
    out.lastChord = hasProp (live, "lastChord") ? intOf (prop (live, "lastChord")) : -1;
    out.pads = (std::uint32_t) int64Of (prop (live, "pads"));
    for (const auto& chord : stringsOrNumbers (prop (live, "padChords")))
        out.padChords.push_back (chord);
    out.padChords.resize ((std::size_t) std::max ((int) out.padChords.size(), (int) perf::MidiFxSettings::maxPads), -1);
    return out;
}

/** ported: the old colour's HSV made into 0xRRGGBB, ours (hue, saturation, value in 0..1). */
int rgbFromHsv (float hue, float saturation, float value)
{
    hue = hue - std::floor (hue);
    const float h = hue * 6.0f;
    const int sector = std::min (5, (int) h);
    const float f = h - (float) sector;
    const float p = value * (1.0f - saturation);
    const float q = value * (1.0f - saturation * f);
    const float t = value * (1.0f - saturation * (1.0f - f));
    float r = value, g = t, b = p;
    switch (sector)
    {
        case 0: r = value; g = t; b = p; break;
        case 1: r = q; g = value; b = p; break;
        case 2: r = p; g = value; b = t; break;
        case 3: r = p; g = q; b = value; break;
        case 4: r = t; g = p; b = value; break;
        default: r = value; g = p; b = q; break;
    }
    const auto byte = [] (float x) { return std::clamp ((int) std::lround (x * 255.0f), 0, 255); };
    return (byte (r) << 16) | (byte (g) << 8) | byte (b);
}

std::string bytesAsText (const std::vector<std::uint8_t>& bytes)
{
    return std::string (reinterpret_cast<const char*> (bytes.data()), bytes.size());
}

std::string bytesToBase64 (const std::vector<std::uint8_t>& bytes)
{
    return cb::toBase64 ({ reinterpret_cast<const char*> (bytes.data()), bytes.size() });
}

/** Base64 text back to bytes; false when it is not base64. */
bool bytesFromBase64 (std::vector<std::uint8_t>& out, const std::string& text)
{
    const auto decoded = cb::fromBase64 (text);
    if (! decoded) return false;
    out.assign (decoded->begin(), decoded->end());
    return true;
}

/** ported: the old framework's shared application data folder (ProgramData on Windows, /Library
    on macOS, /opt elsewhere). */
fs::path commonApplicationDataFolder()
{
   #if defined (_WIN32)
    return cb::pathFromEnvironment ("ProgramData");
   #elif defined (__APPLE__)
    return "/Library";
   #else
    return "/opt";
   #endif
}

/** A preset root under `base`, or nothing when there is no base to put it under. */
fs::path presetRootUnder (const fs::path& base, const char* child)
{
    return base.empty() ? fs::path() : (child != nullptr ? base / child : base);
}

void dropEmptyPaths (std::vector<fs::path>& paths)
{
    paths.erase (std::remove_if (paths.begin(), paths.end(), [] (const fs::path& p) { return p.empty(); }), paths.end());
}
} // namespace

LibraryAvailability InstrumentHostService::libraryAvailability() const
{
    return [this] (const LibraryRecord& record) { return recordUnavailableReason (record).empty(); };
}

LibraryStore::SyncReport InstrumentHostService::syncLibrary (bool readOthers)
{
    const auto report = readOthers ? libraryStore->sync (*library) : libraryStore->write (*library);
    if (report.ok())
    {
        libraryWriteErrorReported = false;
        return report;
    }

    // Said once, not once per favourite: see libraryWriteErrorReported.
    if (libraryWriteErrorReported)
        return report;

    libraryWriteErrorReported = true;
    switch (report.result)
    {
        case LibraryStore::SyncResult::busy:
            emitError ("The sound library is busy in another CONspire. Changes made here are kept, "
                       "and will be saved as soon as it is free.");
            break;
        case LibraryStore::SyncResult::closed:
            emitError ("Library changes are not being saved: the library at \""
                       + pathText (libraryFile()) + "\" could not be opened when CONspire "
                       "started, and has been left untouched.");
            break;
        case LibraryStore::SyncResult::failed:
        case LibraryStore::SyncResult::synced:
            emitError ("Could not save to the sound library at \"" + pathText (libraryFile())
                       + "\" (" + report.error + "). Changes made here are kept, and saving them "
                       "will be tried again.");
            break;
    }
    return report;
}

// ported: was inline in the header; moved here, beside syncLibrary, because the header only
// declares LibraryStore (PORTING.md, "Inline bodies moved out of the header").
bool InstrumentHostService::saveLibrary() { return syncLibrary (false).ok(); }

void InstrumentHostService::tickLibrarySync()
{
    if (! libraryLoaded || ! libraryStore->isOpen())
        return;

    const auto now = cb::counterMs32();
    if (now - lastLibrarySyncCheckMs < 1000)
        return;
    lastLibrarySyncCheckMs = now;

    if (! library->hasPendingChanges() && ! libraryStore->othersHaveWritten())
        return;

    if (const auto report = syncLibrary (true); report.ok() && report.changedByOthers > 0)
        emitLibrary (*libraryView);
}

bool InstrumentHostService::saveCatalog()
{
    if (catalog->saveTo (catalogFile()))
    {
        catalogWriteErrorReported = false;
        return true;
    }

    if (catalogWriteErrorReported)
        return false;
    catalogWriteErrorReported = true;

    const auto failure = catalog->lastSaveFailure();
    emitError (failure == PluginCatalog::SaveFailure::unreadableSource
                 ? "Plug-in catalogue changes are not being saved because the existing file "
                   "could not be read. It was left untouched."
               : failure == PluginCatalog::SaveFailure::newerSchema
                 ? "This CONspire build cannot save the plug-in catalogue because it was written "
                   "by a newer version. The newer file was left untouched."
                 : failure == PluginCatalog::SaveFailure::lockUnavailable
                 ? "The plug-in catalogue is busy in another CONspire instance. Its changes were "
                   "left pending in this instance."
                 : "Could not save the plug-in catalogue to \""
                     + pathText (catalogFile()) + "\".");
    return false;
}

/** A saved rack is the rack: the songs stay where they are, in the show. */
LibraryRecord InstrumentHostService::rackRecordOf (const Performance& played, const std::string& name) const
{
    auto captured = played;
    stripShow (captured);
    captured.name = name;
    captured.rackRecordId.clear();
    captured.rackBaseline.clear();
    captured.rackTouched = false;
    captured.savedAs.clear();

    LibraryRecord record;
    record.type = "rack";
    record.sourceType = "rackCapture";
    record.name = name;
    record.rackManifestJson = toJson (captured.toVar());
    record.fingerprint = workerHashHex (record.rackManifestJson);

    // What each part sounded like, harvested from the library record it was playing. This
    // is the whole of what makes a substitute possible later: a rack that knows only which
    // plug-in it wanted can do nothing when that plug-in is gone.
    for (const auto& part : captured.parts)
    {
        if (part.pluginCeId.empty())
            continue;

        CapturedPart description;
        description.partId = part.partId;
        description.pluginCeId = part.pluginCeId;
        description.pluginName = part.pluginName;
        if (const auto* source = library->find (part.lastPresetRecordId); source != nullptr)
        {
            description.presetName = source->name;
            description.sonic = source->sonic;
        }
        record.parts.push_back (std::move (description));
    }
    return record;
}

std::string InstrumentHostService::saveRackCapture(const Performance& captured,const std::string& name)
{
    return saveCapturedLibraryRecord (rackRecordOf (captured, name));
}

void InstrumentHostService::makeSongRigFromSound(const std::string& itemId,const std::string& partId,
                                                 const std::string& recordId)
{
    ensureLibrary();
    const auto& model = rack->getPerformance();
    const auto* part = model.findPart(partId);
    const auto* sound = library->find(recordId);
    const auto& songs = model.setlist.items;
    const auto song = std::find_if(songs.begin(),songs.end(),[&](const auto& item){ return item.itemId == itemId; });
    if (song == songs.end() || !part || part->hardware || part->liveInput || !sound || sound->type != "preset"
        || !options.instantiate || !recordUnavailableReason(*sound).empty())
    {
        emitError("Choose an available instrument sound, an instrument part and a song.");
        return;
    }
    PluginClassRecord plugin;
    std::string modulePath;
    {
        const std::scoped_lock lock(catalogLock);
        const ModuleRecord* module = nullptr;
        if (const auto* found = findClass(sound->targetCeId,&module); found && found->isInstrument && module)
        {
            plugin = *found;
            modulePath = module->path;
        }
    }
    if (modulePath.empty() || ! safeModeRefusal(modulePath).empty())
    {
        emitError("The sound's instrument is unavailable for this rig.");
        return;
    }
    std::string error;
    auto captured = rack->captureState(&error);
    if (! error.empty()) { emitError(error); return; }
    const auto serial = ++songRigSerial;
    pendingSongRigs[itemId] = serial;
    options.instantiate(plugin.descriptionXml,options.sampleRate,options.blockSize,
        [this,token=alive,serial,itemId,partId,prior=song->rackRecordId,title=song->name+" · "+sound->name,
         sound=*sound,plugin,modulePath,captured=std::move(captured)]
        (std::unique_ptr<cr::Processor> processor,const std::string& failure) mutable
        {
            if (!token->load()) return;
            const auto pending = pendingSongRigs.find(itemId);
            if (pending == pendingSongRigs.end() || pending->second != serial) return;
            pendingSongRigs.erase(pending);
            if (stageLocked) return;
            const auto& items = rack->getPerformance().setlist.items;
            const auto target = std::find_if(items.begin(),items.end(),[&](const auto& item){ return item.itemId==itemId; });
            if (target == items.end() || target->rackRecordId != prior) return;
            if (!processor) { emitError("Could not prepare the song rig. "+failure); return; }
            std::vector<std::uint8_t> blob;
            try
            {
                processor->prepare(options.sampleRate,options.blockSize);
                if (const auto message = applyRecordState(*processor,sound); ! message.empty()) { emitError(message); return; }
                if (auto* worker = dynamic_cast<PluginWorkerBoundary*>(processor.get()))
                {
                    std::string reason;
                    if (!worker->readFreshState(blob,reason)) { emitError("Could not capture the song sound. "+reason); return; }
                }
                else blob = processor->getState();
            }
            catch (...) { emitError("The plug-in failed while preparing the song rig."); return; }
            if (blob.empty())
            {
                emitError("The plug-in did not return a restorable preset for this song.");
                return;
            }
            auto* dest = captured.findPart(partId);
            dest->pluginCeId = plugin.ceId;
            dest->pluginName = plugin.name;
            dest->pluginVendor = plugin.vendor;
            dest->pluginModulePath = modulePath;
            dest->lastPresetName = sound.name;
            dest->lastPresetRecordId = sound.recordId;
            dest->morphRecordIdA.clear(); dest->morphRecordIdB.clear();
            dest->morphNameA.clear(); dest->morphNameB.clear(); dest->morphAmount = 0;
            dest->stateBlobBase64 = cb::toBase64({ (const char*) blob.data(), blob.size() });
            dest->stateBlobHash = SessionRecovery::hashState(dest->stateBlobBase64);
            const auto id = saveRackCapture(captured,title);
            if (id.empty()) return;
            cv::Object assign;
            assign.set ("cmd","setSetlistItem");
            assign.set ("itemId",itemId);
            assign.set ("rackRecordId",id);
            assign.set ("discreteAssignment",true);
            // The factory may complete inline or on a later message-loop turn. Give the
            // actual assignment its own undo boundary in both cases.
            const ScopedValueSetter<bool> commitScope(handlingCommand,false);
            handleCommand(cv::Value(assign));
            LibraryQuery racks;
            racks.type = "rack";
            emitLibrary(racks,"setlist");
        });
}

std::string InstrumentHostService::saveCapturedLibraryRecord (LibraryRecord record)
{
    const auto name = record.name;
    const auto recordId = library->addCapturedRecord (std::move (record));
    if (const auto report = libraryStore->write (*library); ! report.ok())
    {
        // A capture is confirmed only once it is on disk. It is not left pending like a
        // favourite: "saved" would then be a claim that a crash before the next sync makes
        // false. Taken back instead (the journal forgets it too), and said so.
        library->removeRecord (recordId);
        emitError ("Could not save \"" + name + "\" to the sound library at \""
                   + pathText (libraryFile()) + "\": "
                   + (report.result == LibraryStore::SyncResult::busy
                        ? std::string ("it is busy in another CONspire. Try again in a moment.")
                        : report.result == LibraryStore::SyncResult::closed
                            ? std::string ("it could not be opened when CONspire started.")
                            : report.error + "."));
        return {};
    }
    if (options.emit != nullptr)
    {
        cv::Object result;
        result.set ("name", name);
        options.emit ("instrumentHostLibrarySaved", cv::Value (result));
    }
    return recordId;
}

void InstrumentHostService::emitLibrary (const LibraryQuery& query, const std::string& consumer,
                                         int offset, int limit)
{
    if (options.emit == nullptr)
        return;

    const auto isAvailable = libraryAvailability();
    cv::Array recordVars;
    int presets = 0, racks = 0, chains = 0, missing = 0;

    // The view the host re-sends on its own reaches as far as the page had asked.
    if (consumer.empty() && offset == 0 && limit == 0 && &query == &*libraryView)
        limit = libraryViewLimit;

    const auto matches = searchLibrary (*library, query, isAvailable);
    const auto matchCount = (int) matches.size();
    const auto first = clampTo (0, matchCount, offset);
    // Compared against what is left, so a huge limit cannot overflow the sum.
    const auto last = limit > 0 ? first + std::min (matchCount - first, limit) : matchCount;

    for (int index = first; index < last; ++index)
    {
        const auto* record = matches[(std::size_t) index];
        const auto reason = recordUnavailableReason (*record);

        cv::Object r;
        r.set ("recordId",     record->recordId);
        r.set ("type",         record->type);
        r.set ("sourceType",   record->sourceType);
        r.set ("targetCeId",   record->targetCeId);
        {
            const std::scoped_lock lock (catalogLock);
            const auto* plugin = findClass (record->targetCeId);
            r.set ("isEffect", plugin != nullptr && ! plugin->isInstrument && record->type == "preset");
        }
        r.set ("name",         record->name);
        r.set ("manufacturer", record->manufacturer);
        r.set ("instrument",   record->instrument);
        r.set ("category",     record->category);
        r.set ("factory",      record->factory);
        r.set ("missing",      record->missing);
        // Only ever true when the query asked for hidden rows, so the page can mark the folded
        // ones and offer to unfold them rather than showing them as ordinary sounds.
        r.set ("hidden",       record->hidden);
        r.set ("addedAtMs",    (double) record->addedAtMs);
        r.set ("loadCount",    record->loadCount);
        r.set ("lastLoadedAtMs", (double) record->lastLoadedAtMs);
        r.set ("auditionCount", record->auditionCount);
        r.set ("available",    reason.empty());
        r.set ("reason",       reason);
        r.set ("favourite",    record->user.favourite);
        r.set ("rating",       record->user.rating);
        r.set ("notes",        record->user.notes);
        r.set ("tags",         [record] { cv::Array a;
                                                   for (const auto& t : record->user.tags) a.push_back (t);
                                                   return a; }());
        r.set ("collections",  [record] { cv::Array a;
                                                   for (const auto& c : record->user.collections) a.push_back (c);
                                                   return a; }());

        // The saves, without their blobs: the rail needs when and what they were called, and a
        // payload carrying eighteen kilobytes per version per record would be unusable.
        if (! record->versions.empty())
        {
            cv::Array versionVars;
            for (const auto& version : record->versions)
            {
                cv::Object v;
                v.set ("versionId", version.versionId);
                v.set ("label",     version.label);
                v.set ("savedAtMs", (double) version.savedAtMs);
                v.set ("origin",    version.origin);
                v.set ("bytes",     version.stateLoaded ? (int) version.stateBlobBase64.length()
                                                                 : version.stateLength);
                versionVars.push_back (cv::Value (v));
            }
            r.set ("versions", versionVars);
        }
        if (! record->branchedFromRecordId.empty())
        {
            r.set ("branchedFrom", record->branchedFromRecordId);
            if (const auto* origin = library->find (record->branchedFromRecordId))
                r.set ("branchedFromName", origin->name);
        }

        // Which ones are instant. A snapshot is a cache, so this changes between answers and is
        // reported per answer rather than stored on the record.
        r.set ("instant", snapshots != nullptr
                                     && snapshots->has (snapshotKeyFor (record->fingerprint,
                                                                        record->recordId)));

        // The measured half, only when there is one. An absent `sonic` is how the browser tells
        // "not measured yet" from "measured and dark", which are not the same thing.
        if (record->sonic.measured)
        {
            const auto& sonic = record->sonic;
            cv::Object m;
            m.set ("silent",        sonic.silent);
            m.set ("brightness",    sonic.brightness);
            m.set ("centroidHz",    sonic.centroidHz);
            m.set ("attack",        sonic.attack);
            m.set ("attackSeconds", sonic.attackSeconds);
            m.set ("tail",          sonic.tail);
            m.set ("tailSeconds",   sonic.tailSeconds);
            m.set ("width",         sonic.width);
            m.set ("noisiness",     sonic.noisiness);
            m.set ("dynamics",      sonic.dynamics);
            m.set ("cost",          sonic.cost);
            m.set ("costPercent",   sonic.costPercent);
            m.set ("latencySamples", sonic.latencySamples);
            m.set ("envelope", [&sonic] { cv::Array a;
                                                   for (auto v : sonic.envelope) a.push_back (v);
                                                   return a; }());
            r.set ("sonic", cv::Value (m));
        }

        // Why it has no measurement, when the auditioner tried and got none. The browser draws
        // this instead of an empty thumbprint: "not heard yet" and "the plug-in crashed while
        // playing it" are different things to be told.
        if (! record->sonicRefusal.empty())
            r.set ("sonicRefusal", record->sonicRefusal);

        recordVars.push_back (cv::Value (r));
    }

    for (const auto& record : library->allRecords())
    {
        if (record.type == "preset")     ++presets;
        else if (record.type == "chain") ++chains;
        else                             ++racks;
        if (record.missing) ++missing;
    }

    cv::Object counts;
    counts.set ("total",   (int) library->allRecords().size());
    counts.set ("presets", presets);
    counts.set ("racks",   racks);
    counts.set ("chains",  chains);
    counts.set ("missing", missing);
    counts.set ("matched", (int) matches.size());
    counts.set ("measured", [this] { int n = 0;
                                              for (const auto& r : library->allRecords())
                                                  if (r.sonic.measured) ++n;
                                              return n; }());
    counts.set ("measurable", (int) analysisBacklog (false).size());
    // Tried and it would not. These are not in `measurable` — that is the point of remembering
    // a refusal — so without their own count they would simply vanish from the arithmetic and
    // "12 measured, nothing left to do" would be quietly hiding three sounds nobody can hear.
    counts.set ("refused", [this] { int n = 0;
                                             for (const auto& r : library->allRecords())
                                                 if (! r.sonic.measured && ! r.sonicRefusal.empty())
                                                     ++n;
                                             return n; }());
    // The same refusals split by what could be done about them (see RefusalCause in Library.h).
    // Counted over every record rather than over the query's matches, because this sits beside
    // `refused` above and has to add up to it — a breakdown of whatever happens to be filtered
    // would be a different number under the same heading.
    counts.set ("refusedByCause", [this]
    {
        cv::Object byCause;
        for (const auto& r : library->allRecords())
            if (! r.sonic.measured && ! r.sonicRefusal.empty())
            {
                const auto id = refusalCauseId (refusalCause (r.sonicRefusal));
                byCause.set (id, intOf (prop (byCause, id)) + 1);
            }
        return cv::Value (byCause);
    }());
    // What arrived in the same fortnight the rail's own row offers, so the number on the row is
    // the number of records that row would show.
    counts.set ("addedRecently", [this] { int n = 0;
                                                   const auto now = cb::nowMs();
                                                   for (const auto& r : library->allRecords())
                                                       if (recordAddedWithin (r, 14, now))
                                                           ++n;
                                                   return n; }());
    // Folded away. Counted separately from `total` — which stays the whole library, because
    // that is what it has always meant — so the page can say how many rows the default browse
    // is not showing. A fold nobody can count is a fold nobody can undo.
    counts.set ("hidden", [this] { int n = 0;
                                            for (const auto& r : library->allRecords())
                                                if (r.hidden) ++n;
                                            return n; }());
    // WHAT YOU OWN VERSUS WHAT YOU PLAY. Two numbers rather than one, because "you own 12,000
    // and have played 40" is the whole sentence, and either half alone is not worth saying.
    counts.set ("everLoaded", [this] { int n = 0;
                                                for (const auto& r : library->allRecords())
                                                    if (! r.hidden && r.loadCount > 0) ++n;
                                                return n; }());
    counts.set ("neverLoaded", [this] { int n = 0;
                                                 for (const auto& r : library->allRecords())
                                                     if (! r.hidden && r.loadCount <= 0) ++n;
                                                 return n; }());
    counts.set ("snapshots", snapshots != nullptr ? snapshots->count() : 0);
    counts.set ("snapshotBytes", (double) (snapshots != nullptr ? snapshots->bytes() : 0));

    // Every facet, with its own selection lifted while counting — see Library.h. The browser
    // draws these as chips and never invents a value the library does not hold.
    const auto facets = libraryFacets (*library, query, isAvailable);
    auto facetArray = [] (const std::vector<LibraryFacetValue>& values)
    {
        cv::Array out;
        for (const auto& value : values)
        {
            cv::Object v;
            v.set ("value",    value.value);
            v.set ("count",    value.count);
            v.set ("selected", value.selected);
            v.set ("excluded", value.excluded);
            out.push_back (cv::Value (v));
        }
        return out;
    };

    cv::Object facetVar;
    facetVar.set ("types",         facetArray (facets.types));
    facetVar.set ("categories",    facetArray (facets.categories));
    facetVar.set ("tags",          facetArray (facets.tags));
    facetVar.set ("instruments",   facetArray (facets.instruments));
    facetVar.set ("manufacturers", facetArray (facets.manufacturers));
    facetVar.set ("sources",       facetArray (facets.sources));

    // A saved query carries its own count, because a rail entry that cannot say how many is a
    // rail entry nobody clicks. It is the same search, run again — the point of a smart
    // collection is that it is never stale.
    cv::Array collectionVars;
    for (const auto& collection : library->allSmartCollections())
    {
        cv::Object c;
        c.set ("collectionId", collection.collectionId);
        c.set ("name",         collection.name);
        c.set ("query",        libraryQueryToVar (collection.query));
        c.set ("count",        (int) searchLibrary (*library, collection.query, isAvailable).size());
        collectionVars.push_back (cv::Value (c));
    }

    // The static collections a record can name are the other half of the rail, and they are
    // gathered from the records rather than declared anywhere.
    std::map<std::string, int> statics;
    for (const auto& record : library->allRecords())
        for (const auto& name : record.user.collections)
            if (! name.empty())
                ++statics[name];

    cv::Array staticVars;
    for (const auto& [name, count] : statics)
    {
        cv::Object c;
        c.set ("name",  name);
        c.set ("count", count);
        staticVars.push_back (cv::Value (c));
    }

    // The same sound, filed twice. Computed on every answer rather than cached, because the
    // set changes the moment anything is measured or removed, and a stale fold is worse than
    // none: it hides records that are no longer duplicates of anything.
    cv::Array duplicateVars;
    for (const auto& set : libraryDuplicates (*library))
    {
        cv::Object d;
        d.set ("keyRecordId", set.keyRecordId);
        d.set ("identical",   set.identical);
        d.set ("recordIds",   [&set] { cv::Array a;
                                                for (const auto& id : set.recordIds) a.push_back (id);
                                                return a; }());
        std::string name;
        if (const auto* key = library->find (set.keyRecordId))
            name = key->name;
        d.set ("name", name);
        duplicateVars.push_back (cv::Value (d));
    }

    cv::Object root;
    root.set ("records", recordVars);
    root.set ("offset",  first);
    root.set ("duplicates", duplicateVars);
    // `query` and `type` stay the flat strings the command surface has always echoed; `request`
    // is the whole query, so a page can restore its chips from the answer alone.
    root.set ("query",   query.text);
    root.set ("type",    query.type);
    root.set ("request", libraryQueryToVar (query));
    if (! consumer.empty())
        root.set ("consumer", consumer);
    root.set ("counts",  cv::Value (counts));
    root.set ("facets",  cv::Value (facetVar));
    root.set ("scanning", libraryScanBusy);
    root.set ("scanReport", libraryScanReport);
    root.set ("updateFinished", libraryScanFinished);
    root.set ("smartCollections", collectionVars);
    root.set ("collections", staticVars);
    root.set ("paths",   [this] { cv::Array a;
                                           for (const auto& p : libraryPaths) a.push_back (p);
                                           return a; }());
    root.set ("stateFolders", [this] { cv::Array a;
        for (const auto& folder : stateFolders)
        {
            cv::Object f;
            f.set ("path", folder.path);
            f.set ("ceId", folder.ceId);
            f.set ("plugin", folder.pluginName);
            f.set ("extension", folder.extension);
            f.set ("status", folder.status);
            f.set ("detail", folder.detail);
            f.set ("count", folder.count);
            a.push_back (cv::Value (f));
        }
        return a; }());
    options.emit ("instrumentHostLibrary", cv::Value (root));
}

void InstrumentHostService::scanVstPresets()
{
    if (libraryScanBusy) return;
    libraryScanBusy = true;
    libraryScanFinished = false;
    libraryScanReport.clear();
    if (libraryScanThread.joinable()) libraryScanThread.join();
    emitLibrary (*libraryView);
    PluginCatalog snapshot;
    {
        const std::scoped_lock lock (catalogLock);
        snapshot = *catalog;
    }
    std::vector<StateFolder> checkedFolders;
    for (const auto& folder : stateFolders)
        if (folder.status == "ok") checkedFolders.push_back (folder);
    auto body = [this, token = alive, snapshot, paths = libraryPaths, checkedFolders]() mutable
    {
        const auto cancelled = [token] { return ! token->load(); };
        // ported: the old framework's special locations are folders:: and
        // commonApplicationDataFolder() now; a location that cannot be said is left out.
        std::vector<fs::path> vstRoots {
            presetRootUnder (folders::userDocuments(), "VST3 Presets"),
            presetRootUnder (commonApplicationDataFolder(), "VST3 Presets"),
            presetRootUnder (folders::userApplicationData(), "VST3 Presets"),
            presetRootUnder (folders::commonDocuments(), "VST3 Presets"),
        };
        dropEmptyPaths (vstRoots);
        for (const auto& path : paths)
            if (cb::pathFromUtf8 (path).is_absolute()) vstRoots.push_back (cb::pathFromUtf8 (path));
        auto records = discoverVstPresetFiles (snapshot, vstRoots, cancelled);
        appendAll (records, discoverVendorPresets (snapshot, vendorPresetRoots (snapshot, paths), cancelled));
        // Checked preset folders are re-read, not re-tested: a file added since is the same
        // format the test already accepted.
        std::vector<std::pair<std::string, std::vector<LibraryRecord>>> folderRecords;
        for (const auto& folder : checkedFolders)
            for (const auto& plugin : presetCatalogueClasses (snapshot))
                if (plugin.ceId == folder.ceId)
                {
                    folderRecords.emplace_back (folder.path, discoverStateFiles (cb::pathFromUtf8 (folder.path),
                                                                                 folder.extension, plugin, cancelled));
                    break;
                }
        // Plug-ins whose presets sit in a folder of their own, in a format read only by them.
        std::vector<fs::path> dataRoots {
            folders::userDocuments(),
            folders::commonDocuments(),
            commonApplicationDataFolder(),
            folders::userApplicationData(),
           #if defined (_WIN32)
            cb::pathFromEnvironment ("LOCALAPPDATA"),
           #endif
        };
        dropEmptyPaths (dataRoots);
        std::map<std::string, cv::Value> candidates;
        if (options.includeDefaultScanRoots)
            for (const auto& plugin : presetCatalogueClasses (snapshot))
                if (const auto found = findPresetCandidate (plugin, dataRoots); found.isObject())
                    candidates[plugin.ceId] = found;
        if (cancelled()) return;
        auto finish = [this, token, snapshot, records = std::move (records),
                       folderRecords = std::move (folderRecords), candidates = std::move (candidates)]() mutable
        {
            if (! token->load()) return;
            presetCandidates = std::move (candidates);
            for (auto& [path, found] : folderRecords)
                indexStateFolder (findStateFolder (path), std::move (found));
            saveStateFolders();
            for (const auto& source : { "vstpreset", "nksf", "fxp", "spire", "h2p" })
            {
                std::vector<LibraryRecord> matches;
                for (const auto& record : records)
                    if (record.sourceType == source) matches.push_back (record);
                library->mergeVendorScan (source, std::move (matches));
            }
            // Old versions indexed Zebra3's generic MIDI slots as named presets. Retire
            // those even if program discovery cannot launch a worker on this scan.
            std::vector<std::string> slots;
            for (const auto& record : library->allRecords())
                if (record.sourceType == "programList"
                    && isUheProgramSlot (record.instrument, record.manufacturer, record.name))
                    slots.push_back (record.recordId);
            for (const auto& id : slots) library->removeRecord (id);
            saveLibrary();
            scanCataloguePrograms (std::make_shared<std::vector<PluginClassRecord>> (
                presetCatalogueClasses (snapshot)), 0);
        };
        if (options.onControlThread != nullptr) options.onControlThread (std::move (finish));
        else post (std::move (finish));
    };
    if (options.scanExecutor != nullptr) options.scanExecutor (std::move (body));
    else libraryScanThread = std::thread (std::move (body));
}

void InstrumentHostService::scanCataloguePrograms (
    std::shared_ptr<std::vector<PluginClassRecord>> classes, int index)
{
    if ((std::size_t) index >= classes->size())
    {
        saveLibrary();
        refreshScanReportCounts();
        libraryScanBusy = false;
        libraryScanFinished = true;
        for (const auto& part : rack->getPerformance().parts)
            if (syncTyrellPresetName (part.partId)) emitState();
        emitLibrary (*libraryView);
        return;
    }
    const auto plugin = (*classes)[(std::size_t) index];
    std::string refusal;
    {
        const std::scoped_lock lock (catalogLock);
        const ModuleRecord* module = nullptr;
        if (findClass (plugin.ceId, &module) == nullptr || module == nullptr)
            refusal = "No longer in the catalogue";
        else if (const auto reason = module->unavailableReason(); ! reason.empty())
            refusal = reason;
        else refusal = safeModeRefusal (module->path);
    }
    auto finish = [this, token = alive, classes, index, plugin]
        (std::unique_ptr<cr::Processor> processor, const std::string& error)
    {
        if (! token->load()) return;
        const bool instantiated = processor != nullptr;
        int unnamedPrograms = 0;
        if (processor != nullptr)
            for (int i = 0; i < processorProgramCount (*processor); ++i)
                if (isUheProgramSlot (plugin.name, plugin.vendor, processorProgramName (*processor, i))) ++unnamedPrograms;
        if (processor != nullptr) ingestProcessorPrograms (*processor, plugin);
        processor.reset(); // Release this isolated instance before starting the next one.
        int count = 0, files = 0, programs = 0, unavailable = 0;
        for (const auto& record : library->allRecords())
            if (record.targetCeId == plugin.ceId
                && (isVendorPresetSource (record.sourceType) || record.sourceType == "programList"))
            {
                if (record.missing || ! recordUnavailableReason (record).empty()) { ++unavailable; continue; }
                ++count;
                if (record.sourceType == "programList") ++programs; else ++files;
            }
        cv::Object row;
        row.set ("name", plugin.name);
        row.set ("kind", plugin.isInstrument ? "Instrument" : "Effect");
        row.set ("count", count);
        row.set ("files", files);
        row.set ("programs", programs);
        row.set ("unavailable", unavailable);
        row.set ("unnamedPrograms", unnamedPrograms);
        row.set ("ceId", plugin.ceId);
        // Only a failure is a reason; a plug-in whose presets are in a format of its own is not
        // broken, and the report says what can be done about it instead of flagging it.
        row.set ("reason", ! error.empty() ? error : ! instantiated
            ? std::string ("Plug-in could not be opened for program discovery") : std::string());
        const auto candidate = presetCandidates.find (plugin.ceId);
        row.set ("candidate", count == 0 && candidate != presetCandidates.end()
                                         ? candidate->second : cv::Value());
        libraryScanReport.push_back (cv::Value (row));
        emitLibrary (*libraryView);
        scanCataloguePrograms (classes, index + 1);
    };
    if (! refusal.empty() || options.instantiate == nullptr)
        finish (nullptr, ! refusal.empty() ? refusal : "Program discovery is unavailable in this build");
    else
        options.instantiate (plugin.descriptionXml, options.sampleRate, options.blockSize, std::move (finish));
}

bool InstrumentHostService::syncTyrellPresetName (const std::string& partId)
{
    const auto* part = rack->getPerformance().findPart (partId);
    if (part == nullptr || ! txt::equalsIgnoreCase (part->pluginName, "TyrellN6")
        || ! txt::equalsIgnoreCase (part->pluginVendor, "u-he")) return false;
    // Preserve user-named HoSTage snapshots. Native preset selections are identified
    // by the filename in the live component state, never by a MIDI slot number.
    const auto* previous = library->find (part->lastPresetRecordId);
    if (previous != nullptr && previous->sourceType != "programList" && previous->sourceType != "h2p")
        return false;
    auto* processor = rack->getInstrument (partId);
    if (processor == nullptr) return false;
    std::vector<std::uint8_t> state;
    if (auto* worker = dynamic_cast<PluginWorkerBoundary*> (processor))
    {
        std::string error;
        if (! worker->readFreshState (state, error)) return false;
    }
    else state = processor->getState();
    // ported: the old wrapper kept the component's state as base64 inside XML; the worker hands
    // over a .vstpreset's chunks (worker/Vst3Host.cpp, getState), and the component's is "Comp".
    const auto native = componentChunkOfState (state);
    if (native.empty()) return false;
    const auto header = txt::trim (txt::upToFirstOccurrenceOf (bytesAsText (native), "\n", false, false));
    if (! txt::startsWith (header, "#pgm=") || ! txt::endsWithIgnoreCase (header, ".h2p")) return false;
    const auto name = txt::dropLastCharacters (txt::substring (header, 5), 4);
    if (name.empty()) return false;
    if (previous != nullptr && previous->sourceType == "h2p" && previous->name == name) return false;
    std::string id;
    for (const auto& record : library->allRecords())
        if (record.targetCeId == part->pluginCeId && record.sourceType == "h2p"
            && ! record.missing && record.name == name)
        {
            if (! id.empty()) { id.clear(); break; } // duplicate filenames in different banks
            id = record.recordId;
        }
    return (part->lastPresetName != name || part->lastPresetRecordId != id)
        && rack->setPartLastPreset (partId, id, name);
}

bool InstrumentHostService::ingestProgramList (const std::string& partId)
{
    // Layer B of the layered preset engine (baseline §6.2): a plug-in that exposes its
    // factory programs through the program-list interface gets them into the ONE library,
    // beside .vstpreset files and captured state, the moment it is live — no separate scan.
    // The old framework surfaced IUnitInfo program lists through the standard program API (ported:
    // the isolated worker's proxy keeps them now), and the API's
    // mandatory single program is not a list, so below two programs there is nothing to say.
    auto* instrument = targetProcessor (partId);
    if (instrument == nullptr) return false;
    PluginClassRecord plugin;
    if (const auto* part = rack->getPerformance().findPart (partId))
    { plugin.ceId = part->pluginCeId; plugin.name = part->pluginName; plugin.vendor = part->pluginVendor; }
    else if (const auto* slot = rack->getPerformance().findEffect (partId))
    { plugin.ceId = slot->pluginCeId; plugin.name = slot->pluginName; plugin.vendor = slot->pluginVendor; }
    if (plugin.ceId.empty()) return false;
    return ingestProcessorPrograms (*instrument, plugin);
}

bool InstrumentHostService::ingestProcessorPrograms (cr::Processor& processor,
                                                     const PluginClassRecord& plugin)
{
    auto* instrument = &processor;

    if (auto* worker = dynamic_cast<PluginWorkerBoundary*> (instrument))
        if (! worker->refreshProgramList()) return false;

    const auto count = processorProgramCount (*instrument);
    if (count <= 1)
        return false;

    // A slot with nothing in it is not a sound. Plug-ins with a bank of user slots report
    // the unused ones as "Empty" (or as no name at all), and a library with two hundred
    // records called Empty is a library nobody browses. Such slots are left out; a list
    // that is nothing but such slots — the bank not loaded yet, or never filled — says
    // nothing, and a list that is one name repeated says no more.
    const auto placeholder = [&plugin] (const std::string& name)
    {
        const auto lower = txt::toLowerCase (txt::trim (name));
        return lower.empty() || lower == "empty" || lower == "(empty)" || lower == "<empty>"
            || lower == "[empty]" || containsOnlyCharacters (lower, "-_.…")
            || isUheProgramSlot (plugin.name, plugin.vendor, name);
    };

    ensureLibrary();
    const auto scope = "program://" + plugin.ceId + "/";
    std::vector<LibraryRecord> scanned;
    std::vector<std::string> distinctNames;
    for (int i = 0; i < count; ++i)
    {
        const auto reported = processorProgramName (*instrument, i);
        if (placeholder (reported))
            continue;
        txt::addIfNotAlreadyThere (distinctNames, txt::toLowerCase (txt::trim (reported)));

        LibraryRecord record;
        record.type = "preset";
        record.sourceType = "programList";
        record.factory = true;
        record.sourceLocator = scope + std::to_string (i);
        record.name = reported;
        record.instrument = plugin.name;
        record.manufacturer = plugin.vendor;
        record.targetCeId = plugin.ceId;
        // Index and name together: a reordered or renamed factory list reads as changed
        // content, and the scoped merge then keeps ids where the identity really held.
        record.fingerprint = workerHashHex (record.sourceLocator + "|" + record.name);
        scanned.push_back (std::move (record));
    }

    // Records an earlier build made out of placeholder slots go, whatever the list says now:
    // they never named a sound, so there is nothing for "missing" to be repaired back to.
    std::vector<std::string> stale;
    for (const auto& record : library->allRecords())
        if (record.sourceType == "programList" && txt::startsWith (record.sourceLocator, scope)
            && placeholder (record.name))
            stale.push_back (record.recordId);
    for (const auto& id : stale)
        library->removeRecord (id);

    if (scanned.size() < 2 || distinctNames.size() < 2)
    {
        if (! stale.empty())
            saveLibrary();
        return ! stale.empty();
    }

    // Scoped to this class so refreshing one plug-in's list never marks another's missing.
    library->mergeVendorScan ("programList", std::move (scanned), scope);
    saveLibrary();
    return true;
}

std::string InstrumentHostService::beatboxEndpoint (const RackPart& mic) const
{
    const auto endpoint = inputInterfaceKey() + "|" + mic.inputConnection + "|" + std::to_string (mic.audioReturnChannel);
    return workerHashHex (endpoint) + ".json";
}

cv::Value InstrumentHostService::beatboxProfile (const std::string& endpoint) const
{
    cv::Value table;
    if (options.dataDirectory != fs::path())
        table = fromJson (loadFileAsString (options.dataDirectory / ("Beatbox") / (endpoint)));
    if (! table.isObject()) table = cv::Value (cv::Object());
    if (auto it = unsavedBeatboxProfiles.find (endpoint); it != unsavedBeatboxProfiles.end())
        if (const auto* fields = objectOf (it->second))
            for (const auto& [name, value] : *fields)
                objectOf (table)->set (name, value);
    return table;
}

void InstrumentHostService::tickBeatbox()
{
    if(beatbox.mode!="train" && beatbox.mode!="record")return;
    auto* tools=rack->inputTools(beatbox.input);
    const auto* mic = rack->getPerformance().findPart (beatbox.input);
    const auto* pattern = rack->getPerformance().findPattern (beatbox.pattern);
    const auto* lane = pattern ? pattern->findLane (beatbox.lane) : nullptr;
    if (! tools || ! mic || ! pattern || beatboxEndpoint (*mic) != beatbox.endpoint
        || (beatbox.mode == "train" && (!lane || lane->type != perf::LaneType::drum || lane->drumNote != beatbox.trainingNote)))
    {
        if (tools) tools->beatbox.stop();
        beatbox = {};
        emitState();
        return;
    }
    auto& transport=rack->getEngine().getTransport();
    if(beatbox.mode=="record" && !transport.isPlaying()){tools->beatbox.stop();beatbox.mode={};beatbox.hits.clear();emitState();return;}
    const auto now=cb::counterMs();
    double latencyMs=0;
    if(audioDevice != nullptr)
    {
        const auto d=audioDevice->info();
        latencyMs=1000.0*(d.inputLatency+d.outputLatency)/std::max(1.0,d.sampleRate);
    }
    if(auto measured=measuredRoundTrips.find(audioTimingKey());measured!=measuredRoundTrips.end())
        latencyMs=measured->second;
    cr::BeatboxCapture::Hit hit;bool changed=false;
    while(tools->beatbox.pop(hit))
    {
        if(beatbox.mode=="train")
        {
            beatbox.examples.push_back (hit.shape);
            changed = true;
            if (beatbox.examples.size() == 4)
            {
                tools->beatbox.stop();
                beatbox.mode.clear();
                beatbox.classes[beatbox.lane] = beatbox.examples;
                cv::Array rows;
                for (const auto& shape : beatbox.examples)
                {
                    cv::Array values;
                    for (float value : shape) values.push_back (value);
                    rows.push_back (values);
                }
                auto& pending = unsavedBeatboxProfiles[beatbox.endpoint];
                if (! pending.isObject()) pending = cv::Value (cv::Object());
                objectOf (pending)->set (std::to_string (beatbox.trainingNote), rows);
                const auto table = beatboxProfile (beatbox.endpoint);
                if (options.dataDirectory != fs::path()
                    && ! writeTextAtomically (options.dataDirectory / ("Beatbox") / (beatbox.endpoint),
                                              toJson (table)))
                    emitError ("Microphone training is available for this session, but could not be saved.");
                else if (options.dataDirectory != fs::path())
                    unsavedBeatboxProfiles.erase (beatbox.endpoint);
                break;
            }
            continue;
        }
        const double beat=transport.getPositionPpq()-(now-hit.atMs+latencyMs)*transport.getTempo()/60000.0;
        if(beat<beatbox.start){beatbox.leak=std::max(beatbox.leak,(double)hit.peak);continue;}
        if(beat>=beatbox.end || hit.peak<beatbox.leak*1.15 || beatbox.hits.size()>=512)continue;
        double best=1e9,second=1e9;std::string bestLane;
        for(const auto& cls:beatbox.classes) if(cls.second.size()==4)
        {
            double distance=0;
            for(size_t j=0;j<4;++j)
            {
                double mean=0;for(auto& example:cls.second)mean+=example[j]*.25;
                const auto delta=mean-hit.shape[j];distance+=delta*delta;
            }
            if(distance<best){second=best;best=distance;bestLane=cls.first;}
            else second=std::min(second,distance);
        }
        cv::Value row{cv::Object()};auto& fields=*objectOf (row);
        fields.set ("laneId",bestLane);fields.set ("beat",beat-beatbox.start);
        fields.set ("unsure",best>.5 || best>=.8*second);
        fields.set ("velocity",clampTo(1,127,roundToInt(127*std::sqrt(hit.peak))));
        beatbox.hits.push_back (row);changed=true;
    }
    if(beatbox.mode=="record" && transport.getPositionPpq()>beatbox.end+.5)
    {beatbox.mode="review";tools->beatbox.stop();changed=true;}
    if(changed)emitState();
}

void InstrumentHostService::releaseBuildPad (const std::string& key)
{
    auto node = heldBuildPads.extract(key);
    if(node.empty())return;
    rack->getEngine().stopRepeat(node.mapped().repeatSlot);
    if(node.mapped().erased.empty())return;
    const auto& held=node.mapped();
    cv::Value command{cv::Object()};
    auto& fields=*objectOf (command);
    fields.set ("cmd","kitEraseSteps");
    fields.set ("patternId",held.pattern);
    fields.set ("laneId",held.lane);
    cv::Array indices;
    for (auto index:held.erased) indices.push_back (index);
    fields.set ("indices",indices);
    handleCommand(command);
}

void InstrumentHostService::tickBuildPads()
{
    if(kitProbe.deadline && cb::counterMs()>=kitProbe.deadline)
    {
        const auto probe=kitProbe;kitProbe={};
        auto peaks=rack->readKitOutputs(probe.part);
        std::sort(peaks.begin(),peaks.end(),[](auto a,auto b){return a.second>b.second;});
        auto& rig=rack->getPerformance();const auto* part=rig.findPart(probe.part);
        const auto* pattern=rig.findPattern(probe.pattern);const auto* lane=pattern?pattern->findLane(probe.lane):nullptr;
        kitProbeResult="No isolated extra output detected.";
        if(part && lane && !peaks.empty() && peaks[0].second>.001f && (peaks.size()==1 || peaks[0].second>peaks[1].second*2))
            for(const auto& out:part->extraOuts)if(out.pairIndex==peaks[0].first)
            {
                cv::Object fields;fields.set ("label",lane->name);
                rack->setExtraOut(part->partId,out.pairIndex,out.gain,fields);
                kitProbeResult=lane->name+" on "+std::to_string(out.pairIndex*2+1)+"/"+std::to_string(out.pairIndex*2+2);savePerformance();break;
            }
        emitState();
    }
    auto& engine = rack->getEngine();
    const auto& rig = rack->getPerformance();
    for (auto it=heldBuildPads.begin();it!=heldBuildPads.end();)
    {
        auto& held=(it++)->second;
        const auto* pattern=rig.findPattern(held.pattern);
        const auto* lane=pattern ? pattern->findLane(held.lane) : nullptr;
        if (!lane || pattern->kitMode!=held.mode) continue;
        if (held.mode=="erase")
        {
            const auto* song=engine.getSong();
            int clip=song ? song->indexOfClip(held.clip) : -1;
            if (clip<0 || !engine.isClipActive(clip)) continue;
            // The lane may have been shortened (or emptied) since the pad went down: the walk
            // keeps to the steps it has now, and starts over if the last step it saw is gone.
            const int count=std::min(lane->stepCount,(int)lane->steps.size());
            if(count<=0) continue;
            int step=(int)std::floor(engine.clipPhase(clip)*pattern->lengthPpq()*lane->stepsPerBeat) % count;
            if(step<0) step=0;
            int index=(held.lastStep<0 || held.lastStep>=count) ? step : held.lastStep;
            for(int n=0;n<count;++n)
            {
                if(lane->steps[index].active) held.erased.insert(index);
                if(index==step) break;
                index=(index+1)%count;
            }
            if(const auto* compiled=engine.getSong())
            {
                const int p=compiled->indexOfPattern(pattern->patternId);
                const auto l=(size_t)(lane-pattern->lanes.data());
                if(p>=0 && l<compiled->patterns[(size_t)p].lanes.size())
                    if(const auto& mask=compiled->patterns[(size_t)p].lanes[l].erased)
                    {
                        // The mask has a bit for each of the first 64 steps; shifting by more is not defined.
                        uint64_t removed=0;for(int at:held.erased)if(at>=0 && at<64)removed|=1ULL<<at;
                        mask->fetch_or(removed,std::memory_order_relaxed);
                    }
            }
            held.lastStep=step;
            continue;
        }

    }
}

void InstrumentHostService::stopPresetAudition()
{
    if (! presetAuditionHeldNotes.empty() && ! presetAuditionPartId.empty())
    {
        cm::MidiBuffer noteOffs;
        for (const auto note : presetAuditionHeldNotes)
            noteOffs.addEvent (cm::MidiMessage::noteOff (1, note), 0);
        rack->sendPartMidi (presetAuditionPartId, rackEvents (noteOffs));
    }

    presetAuditionEvents.clear();
    presetAuditionHeldNotes.clear();
    presetAuditionPartId = {};
    presetAuditionStartedMs = 0.0;
    presetAuditionPlaying = false;
}

void InstrumentHostService::startPresetAudition (const std::string& partId, bool force)
{
    stopPresetAudition();

    const auto& settings = rack->getPerformance().presetAudition;
    if (! settings.enabled && ! force)
        return;

    const auto* part = rack->getPerformance().findPart (partId);
    if (part == nullptr || (! part->hardware && rack->getInstrument (partId) == nullptr))
    {
        emitError ("The audition target has no instrument to play.");
        return;
    }
    if (! part->hardware && options.enableAudio && ! audioRunning)
    {
        emitError ("Audio is off, so the audition phrase cannot be heard. Open Audio & MIDI "
                   "and pick an output device.");
        return;
    }

    std::vector<PresetAuditionEvent> plan;
    const auto addNote = [&] (int interval, double atMs)
    {
        const auto note = clampTo (0, 127, settings.rootNote + interval);
        plan.push_back ({ atMs, note, settings.velocity, true });
        plan.push_back ({ atMs + (double) settings.noteLengthMs, note, 0, false });
    };
    for (const auto& [interval, atMs] : auditionPhraseNotes (settings))
        addNote (interval, atMs);

    std::sort (plan.begin(), plan.end(), [] (const PresetAuditionEvent& a,
                                             const PresetAuditionEvent& b)
    {
        if (! approximatelyEqual (a.dueMs, b.dueMs))
            return a.dueMs < b.dueMs;
        // Repeated notes retrigger cleanly when an off and the next on share a boundary.
        return (int) a.noteOn < (int) b.noteOn;
    });

    presetAuditionPartId = partId;
    presetAuditionStartedMs = cb::counterMs();
    presetAuditionPlaying = ! plan.empty();
    for (auto& event : plan)
        presetAuditionEvents.push_back (std::move (event));
    tickPresetAudition(); // The first note is immediate; later ones ride the normal UI pump.
}

void InstrumentHostService::tickPresetAudition()
{
    if (! presetAuditionPlaying)
        return;

    const auto elapsed = cb::counterMs() - presetAuditionStartedMs;
    cm::MidiBuffer due;
    std::vector<PresetAuditionEvent> delivered;
    while (! presetAuditionEvents.empty() && presetAuditionEvents.front().dueMs <= elapsed)
    {
        auto event = presetAuditionEvents.front();
        presetAuditionEvents.pop_front();
        due.addEvent (event.noteOn
                        ? cm::MidiMessage::noteOn (1, event.note,
                                                      (std::uint8_t) event.velocity)
                        : cm::MidiMessage::noteOff (1, event.note), 0);
        delivered.push_back (event);
    }

    if (! due.isEmpty())
    {
        if (! rack->sendPartMidi (presetAuditionPartId, rackEvents (due)))
        {
            presetAuditionEvents.clear();
            presetAuditionHeldNotes.clear();
            presetAuditionPlaying = false;
            emitError ("The audition phrase could not reach its target part.");
            emitState();
            return;
        }
        for (const auto& event : delivered)
            if (event.noteOn)
                presetAuditionHeldNotes.insert (event.note);
            else
                presetAuditionHeldNotes.erase (event.note);
    }

    if (presetAuditionEvents.empty() && presetAuditionHeldNotes.empty())
    {
        presetAuditionPlaying = false;
        presetAuditionPartId = {};
        emitState();
    }
}

bool InstrumentHostService::startSoundComparison (
    const std::string& partId, const std::vector<std::string>& requestedRecordIds)
{
    if (soundComparison.active)
        finishSoundComparison (false);

    const auto* part = rack->getPerformance().findPart (partId);
    auto* instrument = rack->getInstrument (partId);
    if (part == nullptr || instrument == nullptr || part->hardware)
    {
        emitError ("Focus a software instrument before starting Sound Comparison Mode.");
        return false;
    }

    std::vector<std::string> candidates;
    const auto consider = [&] (const LibraryRecord& record)
    {
        if (candidates.size() >= 20 || record.type != "preset"
            || record.sourceType == "hardwarePatch" || record.targetCeId != part->pluginCeId
            || record.missing || ! recordUnavailableReason (record).empty())
            return;
        txt::addIfNotAlreadyThere (candidates, record.recordId);
    };

    if (requestedRecordIds.empty())
    {
        for (const auto& record : library->allRecords())
            consider (record);
    }
    else
    {
        for (const auto& recordId : requestedRecordIds)
            if (const auto* record = library->find (recordId))
                consider (*record);
    }

    if (candidates.size() < 2)
    {
        emitError ("Sound Comparison Mode needs at least two available presets for "
                   + part->pluginName + ".");
        return false;
    }

    soundComparison = {};
    soundComparison.active = true;
    soundComparison.partId = partId;
    soundComparison.recordIds = std::move (candidates);
    soundComparison.originalPresetRecordId = part->lastPresetRecordId;
    soundComparison.originalPresetName = part->lastPresetName;
    soundComparison.originalState = instrument->getState();

    auto first = txt::indexOf (soundComparison.recordIds, part->lastPresetRecordId);
    if (first < 0)
        first = 0;
    if (! applySoundComparisonIndex (first))
    {
        finishSoundComparison (false);
        return false;
    }
    return true;
}

bool InstrumentHostService::applySoundComparisonIndex (int index)
{
    if (! soundComparison.active
        || ! isPositiveAndBelow (index, soundComparison.recordIds.size()))
        return false;

    const auto* record = library->find (soundComparison.recordIds[(std::size_t) index]);
    auto* part = const_cast<Performance&> (rack->getPerformance())
                   .findPart (soundComparison.partId);
    auto* instrument = rack->getInstrument (soundComparison.partId);
    if (record == nullptr || part == nullptr || instrument == nullptr
        || record->targetCeId != part->pluginCeId)
    {
        emitError ("A compared preset or its target instrument is no longer available.");
        return false;
    }

    if (isVendorPresetSource (record->sourceType))
    {
        if (options.applyVstPreset == nullptr
            || ! options.applyVstPreset (*instrument, cb::pathFromUtf8 (record->sourceLocator)))
        {
            emitError ("The plug-in refused this preset: " + record->name);
            return false;
        }
    }
    else if (record->sourceType == "programList")
    {
        const auto program = presetProgramIndex (record->sourceLocator);
        if (program < 0 || program >= processorProgramCount (*instrument))
        {
            emitError ("The plug-in no longer has this program: " + record->name);
            return false;
        }
        setProcessorProgram (*instrument, program);
    }
    else if (record->sourceType == "userState")
    {
        std::vector<std::uint8_t> decoded;
        if (! bytesFromBase64 (decoded, record->stateBlobBase64))
        {
            emitError ("The captured state for " + record->name + " is damaged.");
            return false;
        }
        instrument->setState (decoded.data(), (int) decoded.size());
    }
    else
    {
        emitError ("That library record cannot be compared as a software preset.");
        return false;
    }

    soundComparison.index = index;
    rack->setPartLastPreset (soundComparison.partId, record->recordId, record->name);
    startPresetAudition (soundComparison.partId, true);
    emitState();
    return true;
}

void InstrumentHostService::finishSoundComparison (bool keepSelection)
{
    if (! soundComparison.active)
        return;

    const auto closing = soundComparison;
    soundComparison = {};
    stopPresetAudition();

    if (! keepSelection)
    {
        if (auto* instrument = rack->getInstrument (closing.partId))
            if (closing.originalState.size() > 0)
                instrument->setState (closing.originalState.data(),
                                                 (int) closing.originalState.size());
        rack->setPartLastPreset (closing.partId, closing.originalPresetRecordId,
                               closing.originalPresetName);
    }

    // Only Keep or Cancel persists. Stepping between candidates never overwrites the rig,
    // so a comparison remains a reversible listening session rather than twenty edits.
    savePerformance();
    emitState();
}

std::function<void (const std::string&)> InstrumentHostService::beginLibraryLoad (
    const LibraryRecord& record, const std::string& partId)
{
    const auto serial = ++libraryLoadSerial;
    auto report = [this, token = alive, serial, id = record.recordId, name = record.name, partId]
        (const std::string& phase, const std::string& message)
    {
        if (! token->load() || serial != libraryLoadSerial || options.emit == nullptr) return;
        cv::Object value;
        value.set ("recordId", id);
        value.set ("name", name);
        value.set ("partId", partId);
        value.set ("phase", phase);
        value.set ("message", message);
        options.emit ("instrumentHostLibraryLoad", cv::Value (value));
    };
    report ("loading", "Loading " + record.name + "…");
    return [report, name = record.name] (const std::string& error)
    { report (error.empty() ? "loaded" : "failed", error.empty() ? "Loaded " + name : error); };
}

void InstrumentHostService::loadEffectPresetRecord (const LibraryRecord& record,
    const std::string& partId, bool addNew, std::function<void()> afterLoaded)
{
    const auto report = beginLibraryLoad (record, partId);
    const auto* part = rack->getPerformance().findPart (partId);
    if (part == nullptr)
    {
        const std::string error = "Focus a rack part to load this effect preset into its insert chain.";
        report (error); emitError (error);
        return;
    }
    if (soundComparison.active) finishSoundComparison (false);
    stopPresetAudition();
    std::string effectId;
    if (! addNew)
        for (const auto& slot : part->effects)
            if (slot.pluginCeId == record.targetCeId)
            { effectId = slot.effectId; break; }
    const bool newSlot = effectId.empty();
    if (newSlot) effectId = rack->addEffectSlot (partId);
    auto apply = [this, record, effectId, report, afterLoaded = std::move (afterLoaded)]
    {
        auto* processor = rack->getEffect (effectId);
        if (processor == nullptr) { report ("The target insert is no longer available."); return false; }
        if (const auto error = applyRecordState (*processor, record); ! error.empty())
        { report (error); emitError (error); return false; }
        report ({});
        if (afterLoaded != nullptr) afterLoaded();
        savePerformance();
        emitState();
        return true;
    };
    if (rack->getEffect (effectId) != nullptr)
    {
        const auto before = effectHistorySnapshot (effectId, false);
        if (apply()) recordPartHistory (before, "Load effect preset · " + record.name);
    }
    else requestEffect (effectId, record.targetCeId,
        [apply = std::move (apply), report] (bool loaded, const std::string& error)
        { if (loaded) apply(); else report (! error.empty() ? error : "The effect could not be loaded."); },
        false, "Load effect preset · " + record.name, newSlot);
}

void InstrumentHostService::loadPresetRecord (const LibraryRecord& record,
                                               const std::string& partId,
                                               std::function<void()> afterLoaded, bool newPart)
{
    bool effectPreset = false;
    {
        const std::scoped_lock lock (catalogLock);
        if (const auto* plugin = findClass (record.targetCeId)) effectPreset = ! plugin->isInstrument;
    }
    if (effectPreset)
    {
        loadEffectPresetRecord (record, partId, false, std::move (afterLoaded));
        return;
    }
    const auto report = beginLibraryLoad (record, partId);
    afterLoaded = [report, callback = std::move (afterLoaded)]
    { report ({}); if (callback != nullptr) callback(); };
    const auto failed = [this, report] (const std::string& error)
    { report (error); emitError (error); };
    const auto completion = [report] (bool loaded, const std::string& error)
    { if (! loaded) report (! error.empty() ? error : "The instrument could not be loaded."); };
    if (soundComparison.active)
        finishSoundComparison (false);
    // Any explicit preset change cancels the old phrase immediately. Its future notes live
    // in this scheduler rather than in the global collector precisely so there is nothing
    // left to arrive while a slower replacement plug-in is being constructed.
    stopPresetAudition();
    const auto* part = rack->getPerformance().findPart (partId);

    if (record.sourceType == "hardwarePatch")
    {
        if (part == nullptr)
        {
            failed ("Unknown rack part.");
            return;
        }

        // A part with a plug-in on it is not silently turned into a hardware part: that would
        // unload somebody's instrument to make room for bytes it could never play. An EMPTY
        // part, though, is exactly what "add as new part" hands over, and becoming a
        // hardware part with no port yet is the honest shape for it — the patch is on it,
        // the port picker is one click away, and the send reports that nothing was there
        // to deliver to.
        if (! part->hardware)
        {
            if (part->liveInput || rack->getInstrument (partId) != nullptr || ! part->pluginCeId.empty())
            {
                failed (record.name + " is a hardware patch — load it onto a hardware part.");
                return;
            }
            rack->setHardwareConfig (partId, {});
            openHardwareMidi (partId);
            restartAudioIfNeeded();
        }

        rack->setHardwarePatch (partId, record.stateBlobBase64, record.name);
        rack->setPartLastPreset (partId, record.recordId, record.name);
        queueHardwarePatchSend (partId);
        if (afterLoaded != nullptr)
            afterLoaded();
        savePerformance();
        emitState();
        return;
    }

    // Not while another load is on its way to this part: the live instrument is the one about
    // to be replaced, and applying a preset to it would be undone by that commit.
    const auto sameClassLoaded = part != nullptr
                              && rack->getInstrument (partId) != nullptr
                              && part->pluginCeId == record.targetCeId
                              && ! instrumentLoadsInFlight.contains (partId);

    const auto applyVendorPreset = [this, record, failed] (cr::Processor& instrument) -> bool
    {
        if (const auto error = applyRecordState (instrument, record); ! error.empty())
        {
            failed (error);
            return false;
        }
        return true;
    };

    if (sameClassLoaded)
    {
        // §18.6.7's cheap path: the right processor is already live, so the state applies
        // in place and nothing is torn down.
        auto* instrument = rack->getInstrument (partId);
        const bool wasVisited=editorVisits.contains(partId);
        finishEditorVisit(partId);
        const ScopeGuard resumeVisit{[&,this]{if(wasVisited) beginEditorVisit(partId);}};
        const auto before=partHistorySnapshot(partId,newPart);
        if (const auto refusal = applyRecordState (*instrument, record); ! refusal.empty())
        {
            failed (refusal);
            return;
        }

        // The part's place in the walk moves only once the preset actually applied.
        rack->setPartLastPreset (partId, record.recordId, record.name);
        recordPartHistory(before,"Load preset · "+record.name);
        if (afterLoaded != nullptr)
            afterLoaded();
        savePerformance();
        emitState();
        return;
    }

    // The full path: the one load transaction, carrying the preset's state (for captured
    // presets; none for the rest, which start from the plug-in's defaults) to the commit, and a
    // vendor preset or program applied right after it through afterCommit.
    //
    // Nothing is written into the part before that commit. The part's document says what is
    // playing, and until the commit that is still the old instrument: a load that fails — a
    // worker that dies in construction, a handshake timeout, safe mode — must leave the part
    // named, and saved, as the plug-in that is actually there.
    {
        const std::scoped_lock lock (catalogLock);
        const ModuleRecord* module = nullptr;
        if (findClass (record.targetCeId, &module) == nullptr || module == nullptr)
        {
            failed ("Instrument not in the catalogue: " + record.targetCeId);
            return;
        }
    }

    const auto primedState = record.sourceType == "userState" ? record.stateBlobBase64
                                                              : std::string();

    if (isVendorPresetSource (record.sourceType) || record.sourceType == "programList")
        requestInstrument (partId, record.targetCeId,
                           [this, partId, record, applyVendorPreset, afterLoaded = std::move (afterLoaded)]
                           (cr::Processor& instrument)
                           {
                               // The part's place in the walk moves only once the preset
                               // actually applied; a refused one leaves the new plug-in on its
                               // defaults, which is no preset at all.
                               if (applyVendorPreset (instrument))
                               {
                                   rack->setPartLastPreset (partId, record.recordId, record.name);
                                   if (afterLoaded != nullptr) afterLoaded();
                               }
                               else
                               {
                                   rack->setPartLastPreset (partId, {}, {});
                               }
                           }, completion, false, primedState, {"Load preset · "+record.name,newPart});
    else
        requestInstrument (partId, record.targetCeId,
                           [this, partId, record, afterLoaded = std::move (afterLoaded)] (cr::Processor&)
                           {
                               rack->setPartLastPreset (partId, record.recordId, record.name);
                               if (afterLoaded != nullptr)
                                   afterLoaded();
                           }, completion, false, primedState, {"Load preset · "+record.name,newPart});
}

void InstrumentHostService::loadChainRecord (const LibraryRecord& record, const std::string& partId,bool newPart)
{
    Performance captured;
    if (! Performance::fromVar (fromJson (record.rackManifestJson), captured)
        || captured.parts.empty())
    {
        emitError ("The captured chain for " + record.name + " is damaged.");
        return;
    }

    const auto& source = captured.parts[0];

    if (rack->getPerformance().findPart (partId) == nullptr)
    {
        emitError ("Unknown rack part.");
        return;
    }

    if (source.pluginCeId.empty())
    {
        applyChainInserts(source,partId,record.name);
        savePerformance();
        emitState();
        return;
    }
    // Defer destructive insert and zone changes until the instrument has committed. A
    // failed or superseded load leaves the entire old chain playable.
    requestInstrument(partId,source.pluginCeId,
        [this,partId,source,name=record.name](cr::Processor&)
        {
            applyChainInserts(source,partId,name);
            rack->setPartLastPreset(partId,source.lastPresetRecordId,source.lastPresetName);
            rack->setPartMorph(partId,source.morphRecordIdA,source.morphNameA,source.morphRecordIdB,source.morphNameB);
            rack->setPartMorphAmount(partId,source.morphAmount);
        },{},false,source.stateBlobBase64,{"Load chain · "+record.name,newPart,true});
}

void InstrumentHostService::applyChainInserts(const RackPart& source,const std::string& partId,const std::string& name)
{
    // The part's own identity, place and mix stay: dropping a chain onto part 3 must not
    // move it, rename it, or take its fader with it. Everything that describes the VOICE
    // travels — the zone rules included, because where a sound sits on the keyboard is part
    // of how the chain plays.
    //
    // Old inserts go first, through the same removal every other path uses (their editors
    // and nodes die with them); then the captured ones are minted and loaded.
    if (const auto* target = rack->getPerformance().findPart (partId))
        for (const auto& slot : std::vector<EffectSlot> (target->effects))
            rack->removeEffectSlot (slot.effectId);

    rack->setPartMidiChain (partId, source.midiChain);
    rack->setMidiRules (partId, source.midi);

    rack->setInsertBlend (partId, source.insertBlend);
    for (const auto& slot : source.effects)
    {
        ClassInfoForCommit info;
        {
            const std::scoped_lock lock (catalogLock);
            const ModuleRecord* module = nullptr;
            const auto* classRecord = findClass (slot.pluginCeId, &module);
            if (classRecord == nullptr || module == nullptr)
            {
                // Degraded, not silent: an effect the machine does not have is named, and the
                // rest of the chain still loads — the same honesty a restored session has.
                emitError ("Missing effect in " + name + ": "
                           + (! slot.pluginName.empty() ? slot.pluginName : slot.pluginCeId));
                continue;
            }
            info = { classRecord->ceId, module->path, classRecord->name, classRecord->vendor };
        }

        const auto effectId = rack->addEffectSlot (partId);
        if (effectId.empty())
        {
            // Only reachable if the part went away underneath us, which the check above makes
            // very unlikely — but "loaded without its effects" must never pass silently.
            emitError ("The rack part went away while " + name + " was loading.");
            break;
        }

        rack->primeEffectSlot (effectId, { info.ceId, info.modulePath, info.name, info.vendor },
                              slot.stateBlobBase64);
        rack->setEffectBypassed(effectId,slot.bypassed);
        rack->setEffectFailSilent(effectId,slot.failSilent);
        rack->setInsertLane(effectId,slot.laneB);
        rack->setEffectMix(effectId,slot.mix);
        requestEffect (effectId, slot.pluginCeId, {}, false, {}, false, true);
    }


}

void InstrumentHostService::loadRackRecord (const LibraryRecord& record)
{
    Performance restored;
    if (! Performance::fromVar (fromJson (record.rackManifestJson), restored))
    {
        emitError ("The captured rack manifest for " + record.name + " is damaged.");
        return;
    }

    // Degraded-but-loud (baseline §18.6.7): missing classes are named, the parts still load
    // as unresolved-and-repairable — the same honesty the session restore already has.
    if (const auto reason = recordUnavailableReason (record); ! reason.empty())
        emitError ("Degraded restore of " + record.name + " — " + reason);

    restored.name = record.name;
    restored.rackRecordId = record.recordId;
    replaceRack (std::move (restored), "Open rack · " + record.name);
}

std::string InstrumentHostService::soundcheckCurrentItem() const
{
    const auto& setlist = rack->getPerformance().setlist;
    return isPositiveAndBelow (setlist.currentIndex, setlist.items.size())
        ? setlist.items[setlist.currentIndex].itemId : std::string();
}

std::string InstrumentHostService::soundcheckBlockedReason() const
{
    if (stageLocked) return "Return to Build to measure.";
    if (soundcheckCurrentItem().empty()) return "Select a song first.";
    if (pendingSetlistRecall.active || historyPendingLoads > 0 || ! rackProcessorsReady())
        return "Wait for the song's instruments and effects to load.";
    if (! pendingScenes.empty() || sceneMorph.active) return "Wait for the scene change to finish.";
    return {};
}

void InstrumentHostService::checkSetlistSoundcheck()
{
    ensureLibrary();
    const auto outputs = listMidiOutputsNow();
    const auto interfaceKey = midiInterfaceKey();
    auto rig = rack->getPerformance();
    const auto items = rig.setlist.items; // following Current rig items inherit the preceding capture
    bool basisValid = true;
    std::string basis = "Current rig at check time";
    const auto now = cb::nowMs();
    const std::scoped_lock lock (catalogLock);
    const auto pluginIssue = [this] (const std::string& ceId) -> std::string {
        const ModuleRecord* module = nullptr;
        if (findClass (ceId, &module) == nullptr || module == nullptr) return "not in the plug-in catalogue";
        if (const auto why = module->unavailableReason(); ! why.empty()) return why;
        if (module == &builtin::effectsModule()) return {};
        if (! pathExists (cb::pathFromUtf8 (module->path))) return "plug-in file is missing";
        return safeModeRefusal (module->path);
    };
    for (const auto& item : items)
    {
        auto& result = soundcheckEntries[item.itemId];
        result.issues.clear();
        result.checkedAt = now;
        if (! item.rackRecordId.empty())
        {
            const auto* record = library->find (item.rackRecordId);
            basisValid = record != nullptr && record->type == "rack";
            if (! basisValid)
            {
                basis = "Missing rack capture: " + item.rackRecordId;
                result.issues.push_back ("Rack capture is missing from the Library.");
            }
            else
            {
                basis = record->name;
                Performance parsed;
                basisValid = Performance::fromVar (fromJson (record->rackManifestJson), parsed);
                if (basisValid) rig = std::move (parsed);
                else result.issues.push_back ("Rack capture could not be read.");
            }
        }
        else if (! basisValid) result.issues.push_back ("The preceding rig could not be checked; select a rig for this song.");
        result.basis = basis;
        checkCuePorts (result.issues, item.midiCues, outputs);
        for (const auto& stem : item.backing)
            if (! fileExists (backingFile (stem.asset)))
                txt::addIfNotAlreadyThere (result.issues, "Missing backing file: "
                                                    + (! stem.name.empty() ? stem.name : stem.asset));
        if (basisValid)
            appendAll (result.issues, soundcheckReferences (rig, item, pluginIssue, outputs, midiConnections, interfaceKey));
    }
}

void InstrumentHostService::startSoundcheck (const std::string& itemId)
{
    if (itemId.empty() || itemId != soundcheckCurrentItem()) { emitError ("Select this song before measuring."); return; }
    if (const auto why = soundcheckBlockedReason(); ! why.empty()) { emitError (why); return; }
    if (! soundcheckItemId.empty()) { emitError ("Stop the current measurement first."); return; }
    soundcheckItemId = itemId;
    soundcheckReading = {};
    soundcheckStartedMs = cb::counterMs();
    soundcheckEmittedMs = soundcheckStartedMs;
    soundcheckEntries[itemId].measurementError.clear();
    rack->soundcheckMeter.start (++soundcheckToken);
}

void InstrumentHostService::finishSoundcheck()
{
    if (soundcheckItemId.empty()) return;
    rack->soundcheckMeter.stop();
    SoundcheckMeter::Reading latest;
    if (readRackSoundcheck (rack->soundcheckMeter, latest) && latest.token == soundcheckToken) soundcheckReading = latest;
    auto& result = soundcheckEntries[soundcheckItemId];
    if (soundcheckReading.samples == 0 || soundcheckReading.invalid)
    {
        result.measurementError = soundcheckReading.invalid ? "Invalid audio received; measurement discarded."
            : "No audio buffers received; start the audio device or host playback and measure again.";
        // A failed attempt does not destroy a previous usable measurement.
    }
    else
    {
        result.level = soundcheckReading;
        result.measuredAt = cb::nowMs();
        result.measurementError.clear();
    }
    soundcheckItemId.clear();
}

void InstrumentHostService::tickSoundcheck()
{
    if (soundcheckItemId.empty()) return;
    const auto now = cb::counterMs();
    if (soundcheckItemId != soundcheckCurrentItem() || now - soundcheckStartedMs >= 120000.0)
    {
        finishSoundcheck();
        emitState();
        return;
    }
    if (now - soundcheckEmittedMs < 200.0) return;
    soundcheckEmittedMs = now;
    SoundcheckMeter::Reading latest;
    if (readRackSoundcheck (rack->soundcheckMeter, latest) && latest.token == soundcheckToken) soundcheckReading = latest;
    emitState();
}

std::vector<InstrumentHostService::ChangesTarget>
InstrumentHostService::changesTargets (const LibraryRecord& record) const
{
    // Newest save first, then the sound it was branched from: the order E4 walks back in.
    std::vector<ChangesTarget> targets;
    for (int i = (int) record.versions.size() - 1; i >= 0; --i)
    {
        const auto& version = record.versions[i];
        ChangesTarget target;
        target.key = record.recordId + "/" + version.versionId;
        target.name = ! version.label.empty() ? version.label
                    : version.origin ? std::string ("the original")
                    : i == (int) record.versions.size() - 1 ? std::string ("your last save")
                                                      : std::string ("an earlier save");
        target.savedAtMs = version.savedAtMs;
        target.version = i;
        targets.push_back (target);
    }
    if (const auto* origin = library->find (record.branchedFromRecordId); origin != nullptr)
        targets.push_back ({ origin->recordId + "/origin", origin->name + " (factory)", 0, -1, origin->stateBlobBase64 });
    else if (record.versions.empty() && ! record.stateBlobBase64.empty())
        targets.push_back ({ record.recordId + "/loaded", "the sound as loaded", 0, -1, record.stateBlobBase64 });
    return targets;
}

const std::vector<InstrumentHostService::ParameterReading>*
InstrumentHostService::changesSaved (const std::string& partId, cr::Processor& instrument,
                                     const LibraryRecord& record, const ChangesTarget& target)
{
    // Keyed by the instrument as well: a plug-in loaded again reads its saves afresh.
    const auto key = partId + "|" + txt::toHexString ((long long) (std::intptr_t) &instrument) + "|" + target.key;
    if (const auto found = changesSavedReadings.find (key); found != changesSavedReadings.end())
        return &found->second;
    if (changesListen.active)
        return nullptr;

    const auto blob = target.version >= 0 && target.version < record.versions.size()
                        ? libraryStore->versionState (record, record.versions[target.version])
                        : target.blob;
    if (blob.empty())
        return nullptr;

    // As diffVersions reads a save: put it on the plug-in, read it, put back what was there.
    std::vector<std::uint8_t> before;
    before = instrument.getState();
    const auto refusal = applyStateBlob (instrument, blob);
    auto readings = refusal.empty() ? readParameters (instrument) : std::vector<ParameterReading>();
    instrument.setState (before.data(), before.size());
    if (! refusal.empty())
        return nullptr;

    if (changesSavedReadings.size() > 32)
        changesSavedReadings.clear();
    return &changesSavedReadings.insert_or_assign (key, std::move (readings)).first->second;
}

void InstrumentHostService::releaseSoundMark()
{
    if (! heldSoundPart.empty())
    {
        rack->holdPartSoundMark(heldSoundPart, false);
        // The restore can notify every parameter. These are not user touches for
        // learning, modulation base values, gesture recording or preset tracking.
        if (auto it = partParameters.find(heldSoundPart); it != partParameters.end())
        {
            std::set<int> restored;
            std::vector<PartParameterSync::Gesture> gestures;
            it->second.sync->drain(restored, gestures);
        }
    }
    heldSoundPart.clear();
    heldSoundDifferences.clear();
}

void InstrumentHostService::handleSoundMark(const std::string& cmd, const cv::Value& payload)
{
    const auto id = versionTargetPart(payload);
    if (cmd == "holdPartSound" && !boolOf (propOr (payload, "held", false)))
    {
        if (heldSoundPart == id) releaseSoundMark();
        emitState();
        return;
    }
    auto* instrument = rack->getInstrument(id);
    if (!instrument || stageLocked || id != rack->getPerformance().focusedPartId)
    {
        emitError("Select a loaded instrument in Build to compare its sound.");
        emitState();
        return;
    }
    if (cmd == "holdPartSound" && heldSoundPart == id) { emitState(); return; }
    releaseSoundMark();
    stopChangesListen();
    if (cmd == "markPartSound")
    {
        if (!rack->markPartSound(id)) emitError("This instrument could not provide a sound to mark.");
    }
    else
    {
        const auto working = readParameters(*instrument);
        if (!rack->holdPartSoundMark(id, true)) emitError("Mark this instrument's sound first.");
        else
        {
            heldSoundPart = id;
            std::map<std::string, ParameterReading> byId;
            for (const auto& row : working) byId.emplace(row.definitionId, row);
            for (const auto& before : readParameters(*instrument))
            {
                const auto found = byId.find(before.definitionId);
                if (found == byId.end() || approximatelyEqual(found->second.value, before.value)) continue;
                cv::Object change;
                change.set ("id", before.definitionId);
                change.set ("name", before.name);
                change.set ("marked", before.text);
                change.set ("working", found->second.text);
                heldSoundDifferences.push_back (cv::Value(change));
            }
        }
    }
    emitState();
}

void InstrumentHostService::stopChangesListen()
{
    if (! changesListen.active)
        return;
    if (auto* instrument = rack->getInstrument (changesListen.partId))
        instrument->setState (changesListen.nowState.data(), (int) changesListen.nowState.size());
    changesListen = {};
}

InstrumentHostService::SurfaceChanges InstrumentHostService::surfaceChanges (int back)
{
    SurfaceChanges out;
    const auto partId = rack->getPerformance().focusedPartId;
    const auto* part = rack->getPerformance().findPart (partId);
    if (part == nullptr)
    {
        out.problem = "Focus a part to see what changed in its sound.";
        return out;
    }
    if (changesListen.active && changesListen.partId != partId)
        stopChangesListen();
    out.partId = partId;
    if (part->hardware)
    {
        out.problem = "A hardware part's patch is compared in the app, byte by byte.";
        return out;
    }
    auto* instrument = rack->getInstrument (partId);
    if (instrument == nullptr)
    {
        out.problem = "This part has no instrument loaded.";
        return out;
    }
    ensureLibrary();
    const auto* record = library->find (part->lastPresetRecordId);
    out.sound = record != nullptr ? record->name
              : ! part->lastPresetName.empty() ? part->lastPresetName : part->pluginName;
    if (record == nullptr)
    {
        out.problem = "Load a sound from the library: its saves are what this compares against.";
        return out;
    }
    const auto targets = changesTargets (*record);
    if (targets.empty())
    {
        out.problem = "This sound has nothing saved to compare against yet.";
        return out;
    }
    out.saves = hostCount (targets.size());
    out.back = clampTo (0, out.saves - 1, back);
    const auto& target = targets[out.back];
    out.against = target.name;
    out.savedAtMs = target.savedAtMs;
    const auto* saved = changesSaved (partId, *instrument, *record, target);
    if (saved == nullptr)
    {
        out.problem = changesListen.active ? "Stop listening (E1 to NOW) to read another save."
                                           : "The plug-in could not read that save back.";
        return out;
    }

    // Now, or what was there before listening began: the blend would read as changes otherwise.
    const auto now = changesListen.active ? changesListen.now : readParameters (*instrument);
    std::map<std::string, const ParameterReading*> byId;
    for (const auto& reading : now)
        byId[reading.definitionId] = &reading;
    for (const auto& was : *saved)
    {
        const auto found = byId.find (was.definitionId);
        if (found == byId.end())
            continue;
        ++out.total;
        if (! approximatelyEqual (was.value, found->second->value))
            out.changed.push_back ({ was.definitionId, was.name, was.text, found->second->text, was.value, found->second->value });
    }
    out.listen = changesListen.active ? changesListen.amount : 1.0f;
    return out;
}

void InstrumentHostService::surfaceChangesListen (int back, float amount)
{
    amount = clampTo (0.0f, 1.0f, amount);
    if (amount >= 1.0f)
    {
        stopChangesListen();
        return;
    }
    const auto partId = rack->getPerformance().focusedPartId;
    const auto* part = rack->getPerformance().findPart (partId);
    auto* instrument = rack->getInstrument (partId);
    const auto* record = part != nullptr ? library->find (part->lastPresetRecordId) : nullptr;
    if (instrument == nullptr || record == nullptr || (changesListen.active && changesListen.partId != partId))
        return;
    const auto targets = changesTargets (*record);
    if (targets.empty())
        return;
    const auto* saved = changesSaved (partId, *instrument, *record,
                                      targets[(std::size_t) clampTo (0, (int) targets.size() - 1, back)]);
    if (saved == nullptr)
        return;

    if (! changesListen.active)
    {
        changesListen.active = true;
        changesListen.partId = partId;
        changesListen.nowState = instrument->getState();
        changesListen.now = readParameters (*instrument);
    }

    // Between the two, on the parameters the plug-in exposes, as morphVersions blends.
    std::map<std::string, float> nowById;
    for (const auto& reading : changesListen.now)
        nowById[reading.definitionId] = reading.value;
    const auto inventory = describeParameters (*instrument);
    const auto& parameters = processorParameters (*instrument);
    for (const auto& was : *saved)
    {
        const auto found = nowById.find (was.definitionId);
        const auto* descriptor = inventory.find (was.definitionId);
        if (found != nowById.end() && descriptor != nullptr && isPositiveAndBelow (descriptor->index, parameters.size()))
            parameters[descriptor->index]->setValueNotifyingHost (was.value + amount * (found->second - was.value));
    }
    changesListen.amount = amount;
}

InstrumentHostService::SurfaceCue InstrumentHostService::surfaceCue()
{
    SurfaceCue out;
    if (! entitlements().allows (cl::Feature::scenesAndSetlists))
        return out;

    const auto& setlist = rack->getPerformance().setlist;
    const auto nameOf = [&setlist] (int i)
    {
        const auto& item = setlist.items[i];
        return ! item.name.empty() ? item.name : "Song " + std::to_string (i + 1);
    };
    out.songs = hostCount (setlist.items.size());
    for (int i = 0; i < out.songs; ++i)
        out.names.push_back (nameOf (i));
    out.current = isPositiveAndBelow (setlist.currentIndex, out.songs) ? setlist.currentIndex : -1;
    out.tempo = surfaceTransport().tempo;
    const auto now = cb::nowMs();
    if (setlistStartedAtMs > 0)
        out.setSeconds = (int) ((now - setlistStartedAtMs) / 1000);
    if (out.current < 0)
        return out;

    const auto& item = setlist.items[out.current];
    out.loading = pendingSetlistRecall.active && pendingSetlistRecall.index == out.current;
    out.song = nameOf (out.current);
    out.plannedSeconds = item.plannedSeconds;
    if (setlistSongStartedAtMs > 0)
        out.songSeconds = (int) ((now - setlistSongStartedAtMs) / 1000);
    for (const auto& line : txt::lines (item.notes))
        if (! txt::trim (line).empty())
            out.notes.push_back (txt::trim (line));

    // The section playing, counted as the state counts it (bar 1 of the section's bars).
    const auto& sections = playingArrangement();
    if (arrangementPlaying && isPositiveAndBelow (arrangementCurrentIndex, sections.items.size()))
    {
        const auto& transport = rack->getEngine().getTransport();
        const auto& section = sections.items[arrangementCurrentIndex];
        out.section = section.name;
        out.sectionBars = section.bars;
        const auto elapsed = std::max (0.0, transport.getPositionPpq() - arrangementItemStartPpq);
        out.sectionBar = clampTo (1, std::max (1, section.bars),
                                       1 + (int) std::floor (elapsed / transport.barLengthPpq()));
        if (const auto next = sectionAfterThis(); isPositiveAndBelow (next, sections.items.size()))
            out.nextSection = sections.items[next].name;
        const auto place = songPlace();
        out.chord = chordText (place.chord);
        out.nextChord = chordText (place.nextChord);
    }
    for (const auto& section : sections.items)
        out.sections.push_back (section.name);
    out.playingSection = arrangementPlaying ? arrangementCurrentIndex : -1;
    out.staying = sectionStays;
    const auto* scene = isPositiveAndBelow (out.playingSection, sections.items.size())
                          ? rack->getPerformance().findScene (sections.items[out.playingSection].sceneId) : nullptr;
    for (const auto& track : item.tracks)
    {
        const bool plays = scene == nullptr || std::any_of (scene->clipIds.begin(), scene->clipIds.end(), [&] (const auto& clipId)
        {
            const auto* clip = rack->getPerformance().findClip (clipId);
            return clip != nullptr && clip->trackId == track.trackId;
        });
        out.tracks.push_back ({ track.trackId, track.name, track.byHand, plays });
    }

    // The next song, and how much of its rig is warm when it has one to warm.
    if (out.current + 1 < out.songs)
    {
        out.nextSong = nameOf (out.current + 1);
        const auto& next = setlist.items[out.current + 1];
        if (! next.rackRecordId.empty() && setlist.preloadAhead > 0)
        {
            out.nextReady = 0;
            if (const auto warm = setlistPreloads.find (next.rackRecordId); warm != setlistPreloads.end()
                && warm->second.total > 0)
                out.nextReady = clampTo (0, 100, warm->second.ready * 100 / warm->second.total);
        }
    }
    return out;
}

void InstrumentHostService::noteSongLoaded (const std::string& itemId, double seconds, bool preloaded, bool timedOut)
{
    if (itemId.empty())
        return;
    auto& entry = soundcheckEntries[itemId];
    entry.loadSeconds = std::max (0.0, seconds);
    entry.loadPreloaded = preloaded;
    entry.loadTimedOut = timedOut;
    entry.loadedAt = cb::nowMs();

}

bool InstrumentHostService::setlistPreloadsAhead() const
{
    return rack->getPerformance().setlist.preloadAhead > 0;
}

std::vector<InstrumentHostService::SurfaceSoundcheckSong> InstrumentHostService::surfaceSoundcheck()
{
    std::vector<SurfaceSoundcheckSong> songs;
    if (! entitlements().allows (cl::Feature::scenesAndSetlists))
        return songs;
    const auto decibels = [] (double linear) { return linear > 1.0e-6 ? 20.0 * std::log10 (linear) : -120.0; };
    const auto& items = rack->getPerformance().setlist.items;
    for (int i = 0; i < items.size(); ++i)
    {
        const auto& item = items[i];
        SurfaceSoundcheckSong song;
        song.name = ! item.name.empty() ? item.name : "Song " + std::to_string (i + 1);
        if (const auto found = soundcheckEntries.find (item.itemId); found != soundcheckEntries.end())
        {
            const auto& result = found->second;
            song.loadSeconds = result.loadSeconds;
            song.loadPreloaded = result.loadPreloaded;
            song.loadTimedOut = result.loadTimedOut;
            song.checked = result.checkedAt > 0;
            song.basis = result.basis;
            song.problems = result.issues;
            if (! result.measurementError.empty()) song.problems.insert (song.problems.begin(), result.measurementError);
            // The song being measured is read live, as the app's soundcheck reads it.
            const auto& level = item.itemId == soundcheckItemId ? soundcheckReading : result.level;
            song.measured = level.samples > 0 && ! level.invalid;
            if (song.measured)
            {
                song.rmsDb = decibels (std::sqrt (level.energy / (double) level.samples));
                song.peakDb = decibels ((double) level.peak);
                song.seconds = level.seconds;
            }
        }
        songs.push_back (song);
    }
    return songs;
}

std::vector<std::pair<int, int>> InstrumentHostService::surfaceHeldNotes()
{
    std::map<int, int> notes;
    {
        const std::scoped_lock lock (midiActivityLock);
        for (const auto& [device, health] : midiInputHealth)
        {
            unused (device);
            for (const auto& [key, since] : health.heldNotes)
            {
                unused (since);
                const auto velocity = health.heldVelocities.find (key);
                auto& held = notes[key & 0xff];
                held = std::max (held, velocity != health.heldVelocities.end() ? velocity->second : 100);
            }
        }
    }
    return { notes.begin(), notes.end() };
}

InstrumentHostService::SurfaceMeters InstrumentHostService::takeSurfaceMeters()
{
    decltype(surfaceMeterPeaks) peaks;
    {
        const std::scoped_lock lock (surfaceMeterLock);
        peaks.swap (surfaceMeterPeaks);
    }
    SurfaceMeters out;
    const auto& performance = rack->getPerformance();
    const auto master = peaks.find ("@master");
    if (master != peaks.end())
    {
        out.masterLeft = master->second[0];
        out.masterRight = master->second[1];
    }
    out.masterVolume = performance.masterLevel;
    for (const auto& [id, peak] : peaks)
    {
        if (txt::startsWith (id, "@") && !txt::startsWith (id, "@send:")) continue;
        SurfaceMeterPart reading;
        reading.id = id;
        reading.left = peak[0];
        reading.right = peak[1];
        const auto input = peaks.find ("@input:" + id);
        if (input != peaks.end()) reading.reduction = input->second[2];
        out.parts.push_back (std::move (reading));
    }
    return out;
}

InstrumentHostService::SurfaceDiscover InstrumentHostService::surfaceDiscover (const std::string& kind, int count)
{
    ensureLibrary();
    SurfaceDiscover out;

    // What you load, and how much of the library you never have: the same two counts the Sounds
    // page gives, so the keyboard and the app cannot disagree about either.
    std::vector<const LibraryRecord*> loaded;
    for (const auto& record : library->allRecords())
    {
        if (record.hidden)
            continue;
        if (record.loadCount <= 0)
            ++out.neverOpened;
        else if (record.sonic.measured && ! record.sonic.silent)
            loaded.push_back (&record);
    }
    out.regularsCounted = (int) loaded.size();
    std::stable_sort (loaded.begin(), loaded.end(),
                      [] (const LibraryRecord* a, const LibraryRecord* b) { return a->loadCount > b->loadCount; });
    for (std::size_t i = 0; i < std::min (loaded.size(), (std::size_t) 48); ++i)
        out.regulars.push_back ({ loaded[i]->sonic.brightness, loaded[i]->sonic.attack });

    const auto centre = habitualProfile (*library);
    out.enough = centre.measured;
    if (! out.enough)
        return out;   // not enough to go on is the answer, and the page says so
    out.centreBrightness = centre.brightness;
    out.centreAttack = centre.attack;

    // The kinds come from a longer list than the page shows, so keeping to one still finds some.
    const auto matches = unplayedLikeHabits (*library, 200, libraryAvailability());
    std::map<std::string, int> kindCounts;
    for (const auto& match : matches)
        if (! match.record->category.empty())
            ++kindCounts[match.record->category];
    std::vector<std::pair<std::string, int>> kinds (kindCounts.begin(), kindCounts.end());
    std::stable_sort (kinds.begin(), kinds.end(), [] (const auto& a, const auto& b) { return a.second > b.second; });
    for (const auto& [name, n] : kinds)
    {
        unused (n);
        if (out.kinds.size() < 12)
            out.kinds.push_back (name);
    }

    for (const auto& match : matches)
    {
        if (out.sounds.size() >= count)
            break;
        const auto& record = *match.record;
        if (! kind.empty() && record.category != kind)
            continue;
        SurfaceDiscoverSound sound;
        sound.recordId = record.recordId;
        sound.name = record.name;
        sound.instrument = record.instrument;
        sound.category = record.category;
        sound.brightness = record.sonic.brightness;
        sound.attack = record.sonic.attack;
        sound.percent = roundToInt (100.0f * (1.0f - match.distance));
        sound.kept = record.user.favourite;
        // Which of your regulars it is like: the recommendation says what it is built on, so it
        // can be argued with.
        auto nearest = 2.0f;
        for (const auto* regular : loaded)
            if (const auto d = sonicDistance (regular->sonic, record.sonic); d < nearest)
            {
                nearest = d;
                sound.likeName = regular->name;
                sound.likeLoads = regular->loadCount;
            }
        out.sounds.push_back (sound);
    }
    return out;
}

cv::Value InstrumentHostService::soundcheckPayload()
{
    cv::Object root;
    root.set ("activeItemId", soundcheckItemId);
    root.set ("currentItemId", soundcheckCurrentItem());
    root.set ("blockedReason", soundcheckBlockedReason());
    cv::Array entries;
    std::vector<std::string> retained;
    for (const auto& item : rack->getPerformance().setlist.items)
    {
        retained.push_back (item.itemId);
        const auto found = soundcheckEntries.find (item.itemId);
        if (found == soundcheckEntries.end()) continue;
        const auto& result = found->second;
        cv::Object row;
        row.set ("itemId", item.itemId);
        row.set ("checkedAt", (double) result.checkedAt);
        row.set ("basis", result.basis);
        cv::Array issues;
        for (const auto& issue : result.issues) issues.push_back (issue);
        row.set ("issues", issues);
        const bool measuring = item.itemId == soundcheckItemId;
        const auto& level = measuring ? soundcheckReading : result.level;
        const bool measured = level.samples > 0 && ! level.invalid;
        row.set ("measured", measured);
        row.set ("measuredAt", (double) result.measuredAt);
        row.set ("peak", measured ? (double) level.peak : 0.0);
        row.set ("rms", measured ? std::sqrt (level.energy / (double) level.samples) : 0.0);
        row.set ("seconds", level.seconds);
        row.set ("error", result.measurementError);
        row.set ("loadSeconds", result.loadSeconds);
        row.set ("loadPreloaded", result.loadPreloaded);
        row.set ("loadTimedOut", result.loadTimedOut);
        row.set ("loadedAt", (double) result.loadedAt);
        entries.push_back (cv::Value (row));
    }
    for (auto it = soundcheckEntries.begin(); it != soundcheckEntries.end();)
        if (! txt::contains (retained, it->first)) it = soundcheckEntries.erase (it); else ++it;
    root.set ("entries", entries);
    return cv::Value (root);
}

void InstrumentHostService::refreshSetlistPreloads()
{
    // A saved Pro show may be opened later under the working Free edition. Its document is
    // retained, but the hidden warm pool must obey the same entitlement as Setlist itself.
    if (! entitlements().allows (cl::Feature::scenesAndSetlists))
    {
        setlistPreloads.clear();
        setlistPreloadQueue.clear();
        return;
    }

    const auto& setlist = rack->getPerformance().setlist;
    std::vector<std::string> wanted;
    if (! pendingSetlistRecall.preparingRecord.empty())
        wanted.push_back (pendingSetlistRecall.preparingRecord);
    const auto first = setlist.currentIndex + 1;
    for (int offset = 0; offset < setlist.preloadAhead; ++offset)
    {
        const auto index = first + offset;
        if (isPositiveAndBelow (index, setlist.items.size()))
        {
            const auto& id = setlist.items[index].rackRecordId;
            if (! id.empty())
                txt::addIfNotAlreadyThere (wanted, id);
        }
    }

    for (auto it = setlistPreloads.begin(); it != setlistPreloads.end();)
        if (! txt::contains (wanted, it->first))
            it = setlistPreloads.erase (it);
        else
            ++it;

    for (auto it = setlistPreloadQueue.begin(); it != setlistPreloadQueue.end();)
        if (! txt::contains (wanted, it->recordId))
            it = setlistPreloadQueue.erase (it);
        else
            ++it;

    if (wanted.empty())
        return;

    ensureLibrary();
    for (const auto& recordId : wanted)
    {
        if (setlistPreloads.find (recordId) != setlistPreloads.end())
            continue;

        SetlistPreloadRig warm;
        warm.recordId = recordId;
        warm.generation = ++preloadGeneration;
        const auto* record = library->find (recordId);
        if (record == nullptr || record->type != "rack")
        {
            warm.error = "Rack capture is no longer in the Library.";
            warm.failed = 1;
            setlistPreloads.emplace (recordId, std::move (warm));
            continue;
        }
        warm.name = record->name;
        warm.manifestJson = record->rackManifestJson;

        Performance manifest;
        if (! Performance::fromVar (fromJson (record->rackManifestJson), manifest))
        {
            warm.error = "Rack capture manifest is damaged.";
            warm.failed = 1;
            setlistPreloads.emplace (recordId, std::move (warm));
            continue;
        }

        struct Spec { std::string targetId, ceId, state; bool effect = false; };
        std::vector<Spec> specs;
        for (const auto& part : manifest.parts)
        {
            if (! part.hardware && ! part.pluginCeId.empty())
                specs.push_back ({ part.partId, part.pluginCeId, part.stateBlobBase64, false });
            for (const auto& slot : part.effects)
                if (! slot.pluginCeId.empty())
                    specs.push_back ({ slot.effectId, slot.pluginCeId, slot.stateBlobBase64, true });
        }
        const auto appendEffects = [&specs] (const auto& chains)
        {
            for (const auto& chain : chains)
                for (const auto& slot : chain.effects)
                    if (! slot.pluginCeId.empty())
                        specs.push_back ({ slot.effectId, slot.pluginCeId, slot.stateBlobBase64, true });
        };
        appendEffects (manifest.returns);
        appendEffects (manifest.buses);
        for (const auto& slot : manifest.masterEffects)
            if (! slot.pluginCeId.empty())
                specs.push_back ({ slot.effectId, slot.pluginCeId, slot.stateBlobBase64, true });

        warm.total = hostCount (specs.size());
        setlistPreloads.emplace (recordId, std::move (warm));
        auto& inserted = setlistPreloads.at (recordId);
        for (const auto& spec : specs)
        {
            SetlistPreloadJob job;
            if (spec.ceId == OneShotSampler::classId && ! spec.effect)
            {
                auto sampler = std::make_unique<OneShotSampler> (options.dataDirectory / ("Backing files"));
                std::vector<std::uint8_t> bytes;
                if (! spec.state.empty()
                    && (! bytesFromBase64 (bytes, spec.state)
                        || sampler->recallKit (fromJson (bytesAsText (bytes)), false).failed()))
                {
                    ++inserted.failed;
                    inserted.error = "Could not prepare the sample kit.";
                    continue;
                }
                inserted.processors[spec.targetId] = { spec.ceId, false, std::move (sampler) };
                ++inserted.ready;
                continue;
            }
            job.generation = inserted.generation;
            job.recordId = recordId;
            job.targetId = spec.targetId;
            job.ceId = spec.ceId;
            job.stateBlobBase64 = spec.state;
            job.effect = spec.effect;

            std::string refusal;
            {
                const std::scoped_lock lock (catalogLock);
                const ModuleRecord* module = nullptr;
                const auto* plugin = findClass (spec.ceId, &module);
                if (plugin == nullptr || module == nullptr)
                    refusal = "Plug-in is not in the catalogue: " + spec.ceId;
                else if (const auto why = module->unavailableReason(); ! why.empty())
                    refusal = "Module is " + why + ": " + module->path;
                else if (const auto blocked = safeModeRefusal (module->path); ! blocked.empty())
                    refusal = plugin->name + " was " + blocked;
                else
                {
                    job.descriptionXml = plugin->descriptionXml;
                    job.modulePath = module->path;
                    job.name = plugin->name;
                }
            }

            if (! refusal.empty() || options.instantiate == nullptr)
            {
                ++inserted.failed;
                if (inserted.error.empty())
                    inserted.error = ! refusal.empty() ? refusal
                                                           : "No plug-in instantiator is configured.";
                continue;
            }
            setlistPreloadQueue.push_back (std::move (job));
        }
    }

    pumpSetlistPreloadQueue();
}

void InstrumentHostService::pumpSetlistPreloadQueue()
{
    // A test instantiator may complete inline. Its callback asks for the next job just like
    // an asynchronous factory does; this guard lets the outer loop advance instead of
    // recursively nesting once per plug-in in a large rack.
    if (setlistPreloadPumpActive)
        return;
    const ScopedValueSetter<bool> pumping (setlistPreloadPumpActive, true);

    while (! setlistPreloadBusy && ! setlistPreloadQueue.empty())
    {
        auto job = std::move (setlistPreloadQueue.front());
        setlistPreloadQueue.pop_front();
        if (const auto it = setlistPreloads.find (job.recordId); it == setlistPreloads.end()
            || it->second.failed || it->second.generation != job.generation)
            continue;

        setlistPreloadBusy = true;
        const auto activeLoad = activeMarker ? activeMarker->markActive (job.modulePath, job.name) : 0;
        const auto operation = recovery ? recovery->beginOperation ("preloadPlugin", job.name) : 0;

        options.instantiate (job.descriptionXml, options.sampleRate, options.blockSize,
            [this, aliveToken = alive, job, operation, activeLoad]
            (std::unique_ptr<cr::Processor> processor, const std::string& instantiateError)
            {
                if (! aliveToken->load())
                    return;

                std::string error = instantiateError;
                try
                {
                    if (processor != nullptr)
                    {
                        if (! job.stateBlobBase64.empty())
                        {
                            std::vector<std::uint8_t> decoded;
                            if (! bytesFromBase64 (decoded, job.stateBlobBase64))
                                error = "Stored state is damaged.";
                            else
                                processor->setState (decoded.data(),
                                                                (int) decoded.size());
                        }
                        if (error.empty())
                        {
                            // Construction is usually the expensive half, but preparing here
                            // also pays lazy allocation before the song change. The graph may
                            // prepare it again when attached; the old framework's processors
                            // had to support that (ported: a cr::Processor must too).
                            // ported: there is no separate rate-and-size call and no suspend
                            // flag on a cr::Processor; prepare() takes both, and a processor
                            // not yet in the graph is never run.
                            processor->prepare (options.sampleRate, options.blockSize);
                            prewarmWorkerEditorIfIdle (processor.get(), 0);
                        }
                    }
                }
                catch (const std::exception& e)
                {
                    processor.reset();
                    error = e.what();
                }
                catch (...)
                {
                    processor.reset();
                    error = "Plug-in threw while its preloaded state was prepared.";
                }

                if (activeMarker != nullptr)
                    activeMarker->clear (activeLoad);
                if (recovery != nullptr)
                    recovery->endOperation (operation);

                if (auto it = setlistPreloads.find (job.recordId); it != setlistPreloads.end() && it->second.generation == job.generation)
                {
                    if (processor != nullptr && error.empty())
                    {
                        WarmSetlistProcessor warm;
                        warm.ceId = job.ceId;
                        warm.effect = job.effect;
                        warm.processor = std::move (processor);
                        it->second.processors[job.targetId] = std::move (warm);
                        ++it->second.ready;
                    }
                    else
                    {
                        ++it->second.failed;
                        if (it->second.error.empty())
                            it->second.error = ! error.empty() ? error
                                                                 : "Plug-in construction failed.";
                    }
                }

                setlistPreloadBusy = false;
                emitState();
                pumpSetlistPreloadQueue();
            });

        // A production instantiator returns with the callback pending. Test factories may
        // complete inline; in that case the loop immediately advances to the next job.
        if (setlistPreloadBusy)
            return;
    }
}

std::unique_ptr<cr::Processor> InstrumentHostService::takePreloadedProcessor (
    const std::string& targetId, const std::string& ceId, bool effect)
{
    if (consumingSetlistPreloadRecordId.empty())
        return {};
    const auto rig = setlistPreloads.find (consumingSetlistPreloadRecordId);
    if (rig == setlistPreloads.end())
        return {};
    const auto found = rig->second.processors.find (targetId);
    if (found == rig->second.processors.end()
        || found->second.ceId != ceId || found->second.effect != effect)
        return {};
    auto processor = std::move (found->second.processor);
    rig->second.processors.erase (found);
    // ported: the old processor was un-suspended here; a cr::Processor has no suspend flag.
    return processor;
}

bool InstrumentHostService::rackProcessorsReady() const
{
    const auto& model = rack->getPerformance();
    for (const auto& part : model.parts)
    {
        if (! part.hardware && ! part.pluginCeId.empty() && ! rack->partHasInstrument (part.partId))
            return false;
        for (const auto& slot : part.effects)
            if (! slot.pluginCeId.empty() && rack->getEffect (slot.effectId) == nullptr)
                return false;
    }
    const auto effectsReady = [this] (const auto& chains)
    {
        for (const auto& chain : chains)
            for (const auto& slot : chain.effects)
                if (! slot.pluginCeId.empty() && rack->getEffect (slot.effectId) == nullptr)
                    return false;
        return true;
    };
    if (! effectsReady (model.returns) || ! effectsReady (model.buses))
        return false;
    for (const auto& slot : model.masterEffects)
        if (! slot.pluginCeId.empty() && rack->getEffect (slot.effectId) == nullptr)
            return false;
    return true;
}

void InstrumentHostService::tickPendingSetlistRecall()
{
    if (! pendingSetlistRecall.active)
        return;
    const auto timedOut = cb::counterMs()
                        - pendingSetlistRecall.startedMs > 15000.0;
    if (! pendingSetlistRecall.preparingRecord.empty())
    {
        const auto recall = pendingSetlistRecall;
        const auto warm = setlistPreloads.find (recall.preparingRecord);
        const auto& items = rack->getPerformance().setlist.items;
        if (! isPositiveAndBelow (recall.index, items.size())
            || items[recall.index].itemId != recall.itemId || items[recall.index].rackRecordId != recall.preparingRecord)
        {
            pendingSetlistRecall = {};
            return;
        }
        if (timedOut || warm == setlistPreloads.end() || warm->second.failed)
        {
            const auto why = warm == setlistPreloads.end() || timedOut ? std::string ("Preparation timed out.") : warm->second.error;
            pendingSetlistRecall = {};
            setlistPreloads.erase (recall.preparingRecord);
            emitError ("Song switch cancelled. " + why);
            emitState();
            return;
        }
        if (warm->second.ready == warm->second.total)
            goToSetlistItem (recall.index);
        return;
    }
    if (! rackProcessorsReady())
    {
        if (timedOut)
        {
            pendingSetlistRecall = {};
            emitError ("Rack attachment timed out. Song cues were withheld.");
            emitState();
        }
        return;
    }

    const auto recall = pendingSetlistRecall;
    pendingSetlistRecall = {};
    noteSongLoaded (recall.itemId, (cb::counterMs() - recall.loadStartedMs) / 1000.0,
                    recall.preloaded, timedOut && ! rackProcessorsReady());
    const auto& set = rack->getPerformance().setlist;
    if (! recall.sceneId.empty() && ! launchScene (recall.sceneId))
        emitError ("The song loaded, but its requested scene is no longer available.");
    else if (rackProcessorsReady() && isPositiveAndBelow (set.currentIndex, set.items.size()))
    {
        const auto& song = set.items[set.currentIndex];
        if (song.itemId == recall.itemId)
        {
            queueCommandSequence (song.commandSteps, song.itemId);
            sendShowMidiCues (song.midiCues);
            selectSongBacking (song.backing);
            sendShowOscCues (song.oscCues);
        }
    }
    if (! recall.pageId.empty())
    {
        currentSurfacePageId = recall.pageId;
        requestedSurfacePageId = recall.pageId;
    }
    requestedSurfacePageForSong = ! requestedSurfacePageId.empty();   // its scene's page too
    emitState();
}

void InstrumentHostService::drainProcessorFailures()
{
    // Disabled nodes are no longer available through getInstrument/getEffect.
    // Reap the child now, keeping the node alive for readers of the old graph.
    const auto failures = rack->takeProcessorFailures ([] (cr::Processor& processor) noexcept
    {
        if (auto* worker = dynamic_cast<PluginWorkerBoundary*> (&processor))
            worker->terminateWorker();
    });
    if (failures.empty())
        return;

    const auto& settings = rack->getPerformance().automaticFailover;
    const auto now = cb::counterMs();
    for (const auto& failure : failures)
    {
        // Stop every direct UI path into the failed vendor object before scheduling a new
        // one. The graph guard has already made audio safe, but an open editor or parameter
        // listener could otherwise keep calling the object during the retry delay.
        std::map<std::string, float> lastKnownValues;
        if (const auto found = partParameters.find (failure.targetId);
            found != partParameters.end())
            lastKnownValues = found->second.lastKnownValues;
        partParameters.erase (failure.targetId);
        touchedParametersByTarget.erase (failure.targetId);
        const auto editorPlace = openEditorPlace (failure.targetId);
        if (txt::contains (editorTargetIds, failure.targetId))
            hideEditor (failure.targetId);
        if (txt::contains (floatingEditorIds, failure.targetId))
        {
            txt::removeString (floatingEditorIds, failure.targetId);
            if (options.editorWindows.close != nullptr)
                options.editorWindows.close (failure.targetId);
        }

        auto& retry = failovers[failure.targetId];
        const auto failedCeId = targetClassCeId (failure.targetId);
        constexpr double recoveryStabilityWindowMs = 10000.0;
        const auto repeatedImmediateFailure = retry.targetId == failure.targetId
            && retry.ceId == failedCeId && retry.state == "recovered"
            && retry.recoveredAtMs > 0.0
            && now - retry.recoveredAtMs < recoveryStabilityWindowMs;
        const auto precedingAttempts = retry.attempts;
        retry.targetId = failure.targetId;
        retry.ceId = failedCeId;
        retry.name = ! failure.name.empty() ? failure.name : failure.targetId;
        retry.effect = failure.effect;
        retry.error = "The processor failed, disconnected or missed its audio deadline and was taken out of the audio path.";
        retry.attempts = repeatedImmediateFailure ? precedingAttempts : 0;
        retry.recoveredAtMs = 0.0;
        retry.state = ! settings.enabled ? "bypassed"
                    : retry.attempts >= settings.maxAttempts ? "failed"
                                                             : "waiting";
        retry.nextAttemptMs = retry.state == "waiting" ? now + settings.retryDelayMs : 0.0;
        retry.parameterValues = std::move (lastKnownValues);
        retry.editor = editorPlace;

        cv::Object event;
        event.set ("targetId", retry.targetId);
        event.set ("name", retry.name);
        event.set ("effect", retry.effect);
        event.set ("automatic", settings.enabled);
        emitScriptEvent ("pluginFailover", cv::Value (event));
    }
    emitState();
}

void InstrumentHostService::tickAutomaticFailover()
{
    const auto& settings = rack->getPerformance().automaticFailover;
    if (! settings.enabled)
        return;
    const auto now = cb::counterMs();

    std::vector<std::string> due;
    for (const auto& [targetId, retry] : failovers)
        if (retry.state == "waiting" && retry.nextAttemptMs <= now)
            due.push_back (targetId);

    for (const auto& targetId : due)
        beginFailoverAttempt (targetId);
}

void InstrumentHostService::beginFailoverAttempt (const std::string& targetId)
{
    const auto found = failovers.find (targetId);
    if (found == failovers.end() || found->second.state != "waiting")
        return;

    auto& retry = found->second;
    const auto ceId = targetClassCeId (targetId);
    if (retry.ceId.empty() || ceId != retry.ceId)
    {
        // The target was removed or deliberately replaced while its retry was queued. That user
        // action is the resolution; an old incident must never reload over the new choice.
        failovers.erase (found);
        emitState();
        return;
    }

    retry.state = "loading";
    ++retry.attempts;
    emitState();
    const auto completion = [this, targetId] (bool ok, const std::string& error)
    {
        const auto current = failovers.find (targetId);
        if (current == failovers.end())
            return;
        auto& state = current->second;
        if (targetClassCeId (targetId) != state.ceId)
        {
            failovers.erase (current);
            emitState();
            return;
        }
        if (ok)
        {
            // commitLoad restored the last opaque state and attachParameters rebuilt the stable
            // registry before this callback. Overlay the freshest observed values by ID. Active
            // modulation destinations are excluded because attachParameters has already rebuilt
            // their current value from the persisted base and live source.
            for (const auto& [parameterId, value] : state.parameterValues)
            {
                bool modulated = false;
                for (const auto& route : rack->getPerformance().modulationRoutes)
                    modulated = modulated || (route.targetId == targetId
                                           && route.parameterId == parameterId);
                if (! modulated)
                    writeTargetValueRaw (targetId, parameterId, value);
            }
            state.state = "recovered";
            state.error.clear();
            state.recoveredAtMs = cb::counterMs();
            // The editor that went with the failed worker comes back where it was.
            reopenEditor (targetId, std::exchange (state.editor, EditorPlace::none));
        }
        else
        {
            const auto& policy = rack->getPerformance().automaticFailover;
            state.error = error;
            if (! policy.enabled)
            {
                state.state = "bypassed";
                state.nextAttemptMs = 0.0;
            }
            else if (state.attempts >= policy.maxAttempts)
                state.state = "failed";
            else
            {
                state.state = "waiting";
                const auto multiplier = 1 << std::min (4, state.attempts - 1);
                state.nextAttemptMs = cb::counterMs()
                                    + policy.retryDelayMs * multiplier;
            }
        }
        emitState();
    };

    if (retry.effect)
        requestEffect (targetId, ceId, completion, true);
    else
        requestInstrument (targetId, ceId, {}, completion, true);
}

void InstrumentHostService::retryFailedProcessor (const std::string& targetId)
{
    const auto found = failovers.find (targetId);
    if (found == failovers.end())
    {
        emitError ("That failed plug-in is no longer in the recovery list.");
        return;
    }
    found->second.state = "waiting";
    found->second.attempts = 0;
    found->second.recoveredAtMs = 0.0;
    found->second.nextAttemptMs = cb::counterMs();
    // A manual retry remains available when automatic attempts are disabled. Turning the
    // policy off means "do not keep trying on your own", not "disable the repair button".
    beginFailoverAttempt (targetId);
}

std::string InstrumentHostService::slotDisplayName (const ControlBinding& binding, bool resolved) const
{
    if (! binding.label.empty())
        return binding.label;

    if (isVirtualParameterId (binding.parameterId))
        return virtualParameterName (binding.partId, binding.parameterId);

    if (resolved)
        if (const auto it = partParameters.find (binding.partId); it != partParameters.end())
            if (const auto* d = it->second.inventory->find (binding.parameterId))
                return d->name;

    return binding.parameterId;
}

float InstrumentHostService::slotPositionFor (const ControlBinding& binding, float parameterValue)
{
    const auto span = binding.rangeMax - binding.rangeMin;
    const auto positioned = span != 0.0f
                              ? clampTo (0.0f, 1.0f, (parameterValue - binding.rangeMin) / span)
                              : 0.0f;
    return binding.inverted ? 1.0f - positioned : positioned;
}

std::vector<InstrumentHostService::SurfaceSlot> InstrumentHostService::surfaceSlots (const std::string& pageId) const
{
    std::vector<SurfaceSlot> out;
    const auto* page = rack->getPerformance().findPage (pageId);
    if (page == nullptr)
        return out;

    auto* self = const_cast<InstrumentHostService*> (this);
    // Encoders and faders are named in eight characters, each kind told apart among itself: a
    // fader may well carry what an encoder does, and is not "Cutoff2" for it.
    std::vector<std::string> usedEncoderLabels, usedFaderLabels;
    for (const auto& slot : page->slots)
        if ((slot.kind=="encoder" || slot.kind=="fader") && ! slot.binding.label.empty())
            (slot.kind=="fader" ? usedFaderLabels : usedEncoderLabels).push_back (firstCharacters (slot.binding.label, 8));
    for (const auto& slot : page->slots)
    {
        const auto& b = slot.binding;
        SurfaceSlot view;
        view.slotId = slot.slotId;
        view.assigned = ! b.isEmpty();
        view.resolved = bindingResolves (b);
        view.displayName = view.assigned ? slotDisplayName (b, view.resolved) : std::string();

        view.shortLabel=firstCharacters (view.displayName, 8);
        if ((slot.kind=="encoder" || (slot.kind=="fader" && page->isLive (slot))) && view.assigned && b.label.empty())
        {
            auto& usedLabels = slot.kind=="fader" ? usedFaderLabels : usedEncoderLabels;
            auto name=txt::trim (view.displayName);
            if(const auto it=partParameters.find(b.partId); it!=partParameters.end())
                if(const auto* d=it->second.inventory->find(b.parameterId);d && ! d->group.empty()
                   && txt::startsWithIgnoreCase (name, d->group+" "))
                    name=txt::substring (name, d->group.length()+1);
            for(const auto& [word,shorter]:{std::pair{"Envelope","ENV"}, {"Amount","AMT"},
                                             {"Resonance","RESO"},{"Frequency","FREQ"}})
                name=replaceIgnoringCase (name, word, shorter);
            view.shortLabel=firstCharacters (name, 8);
            for(int n=2; txt::indexOfIgnoreCase (usedLabels, view.shortLabel) >= 0; ++n)
            {
                const std::string suffix=std::to_string(n);
                view.shortLabel=firstCharacters (name, 8-(int)suffix.length())+suffix;
            }
            usedLabels.push_back (view.shortLabel);
        }
        if (view.resolved)
        {
            if (isVirtualParameterId (b.parameterId))
            {
                view.valueText = virtualParameterText (b.partId, b.parameterId);
                view.position = slotPositionFor (b, virtualParameterValue (b.partId, b.parameterId));
            }
            else if (auto* parameter = self->resolveParameter (b.partId, b.parameterId))
            {
                view.valueText = parameter->getCurrentValueAsText();
                view.position = slotPositionFor (b, parameter->getValue());
            }
        }

        out.push_back (std::move (view));
    }

    return out;
}

std::vector<ctrl49::LayoutWidgetView> InstrumentHostService::surfaceLayoutViews (const std::string& pageId, int activeEncoder,
                                                                              const LayoutLevels& levelOf) const
{
    std::vector<ctrl49::LayoutWidgetView> out;
    const auto* page = rack->getPerformance().findPage (pageId);
    if (page == nullptr)
        return out;
    const auto screenLayout = screenLayoutWidgets (page->screenLayout);
    if (screenLayout.empty())
        return out;

    const auto slots = surfaceSlots (pageId);      // one a slot, in the page's own order
    // The slot a control is playing now: a fader's is on its bank's layer, a pad's on its own.
    const auto slotOf = [page] (const std::string& kind, int index) -> const ControlSlot*
    {
        int layer = 0;
        if (kind == "fader")
            layer = page->faderLayers.active;
        else if (kind == "pad")
            if (const auto it = page->padLayers.find (index); it != page->padLayers.end())
                layer = it->second.active;
        return page->findSurfaceSlot (kind, index, layer);
    };
    // What that slot shows, when something is assigned to it.
    const auto liveOf = [page, &slots] (const ControlSlot* slot) -> const SurfaceSlot*
    {
        if (slot == nullptr)
            return nullptr;
        const auto index = (int) (slot - page->slots.data());
        return index >= 0 && index < (int) slots.size() && slots[(std::size_t) index].assigned ? &slots[(std::size_t) index] : nullptr;
    };
    const auto byteOf = [] (float position) { return clampTo (0, 127, (int) std::lround (position * 127.0f)); };

    // A switch above a pad, drawn as a pad's tile with what a short press of it does: the page it
    // goes to (lit while that page is this one), any other step by its title, or a parameter
    // named and lit as a pad's. screenLayout.js (switchFace) has the same rule.
    const auto switchTile = [&] (int x, int y, int w, int h, int index, const std::string& text)
    {
        ctrl49::LayoutWidgetView view;
        view.kind = ctrl49::WidgetKind::pad;
        view.x = x; view.y = y; view.w = w; view.h = h;
        const auto* slot = page->findSurfaceSlot ("switch", index, 0);
        std::string name;
        bool assigned = false, resolved = true, on = false;
        if (slot != nullptr && stepCount (slot->commandSteps) > 0)
        {
            const auto& first = itemOf (slot->commandSteps, 0);
            assigned = true;
            if (textOf (prop (first, "action")) == "page")
            {
                const auto* target = rack->getPerformance().findPage (textOf (prop (first, "target")));
                resolved = target != nullptr;
                name = target != nullptr ? target->name : textOf (prop (first, "targetName"));
                if (name.empty()) name = "Page";
                on = target != nullptr && target->pageId == page->pageId;
            }
            else
            {
                name = textOf (prop (sequenceDefinition (first), "title"));
                if (name.empty()) name = "Sequence";
            }
        }
        else if (const auto* live = liveOf (slot))
        {
            assigned = true;
            resolved = live->resolved;
            name = ! live->displayName.empty() ? live->displayName : live->shortLabel;
            on = slot->latched || live->position >= 0.5f;
        }
        view.flags = (assigned ? 2 : 0) | (assigned && ! resolved ? 4 : 0);
        view.position = on ? 127 : 0;
        view.label = text.empty() ? ctrl49::fitWidgetLabel (name, w) : text;
        return view;
    };

    const auto& parts = rack->getPerformance().parts;
    for (const auto& widget : screenLayout)
    {
        if (widget.kind == ctrl49::WidgetKind::strip)
        {
            for (const auto& tile : ctrl49::stripTiles (widget))
                out.push_back (switchTile (tile.x, tile.y, tile.w, tile.h, tile.index, {}));
            continue;
        }
        if (widget.kind == ctrl49::WidgetKind::pad && widget.controlKind == "switch")
        {
            out.push_back (switchTile (widget.x, widget.y, widget.w, widget.h, widget.controlIndex, widget.text));
            continue;
        }
        ctrl49::LayoutWidgetView view;
        view.kind = widget.kind;
        view.x = widget.x;
        view.y = widget.y;
        view.w = widget.w;
        view.h = widget.h;
        view.label = widget.text;
        if (widget.kind == ctrl49::WidgetKind::label)
        {
            if (view.label.empty()) view.label = page->name;
        }
        else if (widget.kind == ctrl49::WidgetKind::divider)
        {
            view.label.clear();
        }
        else if (widget.kind == ctrl49::WidgetKind::envelope)
        {
            // Its four stages, each the slot behind its control: drawn once any is assigned.
            for (const auto& stage : widget.stages)
            {
                const auto* live = stage.empty() ? nullptr : liveOf (slotOf (std::string (stage.kind), stage.index));
                if (live != nullptr)
                    view.flags |= 2 | (live->resolved ? 0 : 4);
                view.valueText += (char) (live != nullptr ? byteOf (live->position) : 0);
            }
        }
        else if (widget.kind == ctrl49::WidgetKind::meter)
        {
            // The master, or the rack's nth part: a part that is gone is drawn empty.
            const bool master = widget.meterPart < 0;
            const auto* part = ! master && widget.meterPart < parts.size() ? &parts[widget.meterPart] : nullptr;
            const bool there = master || part != nullptr;
            const auto levels = there && levelOf ? levelOf (master ? std::string ("@master") : part->partId)
                                                 : std::array<int, 2> { 0, 0 };
            if (view.label.empty())
            {
                // A part is called what it plays (screenLayout.js, meterPartName, has the same rule).
                std::string name ("Master");
                if (part != nullptr)
                    name = ! part->pluginName.empty() ? part->pluginName
                         : ! part->panelProfileName.empty() ? part->panelProfileName
                         : ! part->midiOutputName.empty() ? part->midiOutputName
                         : "Part " + std::to_string (widget.meterPart + 1);
                else if (! master)
                    name = {};
                view.label = ctrl49::fitWidgetLabel (name, std::max (widget.w, 36));
            }
            view.flags = there ? 2 : 0;
            view.position = clampTo (0, 127, levels[0]);
            view.valueText = std::string (1, (char) clampTo (0, 127, levels[1]));
        }
        else if (! widget.controlKind.empty())
        {
            const std::string kind (widget.controlKind);
            const auto* slot = slotOf (kind, widget.controlIndex);
            if (const auto* live = liveOf (slot))
            {
                view.flags = 2 | (live->resolved ? 0 : 4);
                // A pad is on while it is latched, or held.
                view.position = widget.kind == ctrl49::WidgetKind::pad ? (slot->latched || live->position >= 0.5f ? 127 : 0)
                                                                       : byteOf (live->position);
                view.valueText = live->valueText;
                if (view.label.empty())
                    view.label = ctrl49::fitWidgetLabel ((! live->displayName.empty() ? live->displayName : live->shortLabel), widget.w);
            }
            if (kind == "encoder" && widget.controlIndex == activeEncoder)
                view.flags |= 1;
        }
        out.push_back (std::move (view));
    }
    return out;
}

bool InstrumentHostService::pageShowsMeters (const std::string& pageId) const
{
    const auto* page = rack->getPerformance().findPage (pageId);
    if (page == nullptr)
        return false;
    const auto screenLayout = screenLayoutWidgets (page->screenLayout);
    return std::any_of (screenLayout.begin(), screenLayout.end(),
                        [] (const auto& widget) { return widget.kind == ctrl49::WidgetKind::meter; });
}

bool InstrumentHostService::moveSurfaceFader (const std::string& pageId, int faderIndex, float position,
                                              float minimum, float maximum, const std::string& sourceId)
{
    if (! isPositiveAndBelow (faderIndex, (int) faderPickups.size()))
        return false;
    auto& runtime = faderPickups[(size_t) faderIndex];
    const auto* page = rack->getPerformance().findPage (pageId);
    const auto* slot = page != nullptr ? page->findSurfaceSlot ("fader", faderIndex, page->faderLayers.active) : nullptr;
    if (slot == nullptr || slot->binding.isEmpty() || ! bindingResolves (slot->binding))
    {
        runtime = {};
        return false;
    }

    const auto binding = slot->binding;
    const auto slotId = slot->slotId;
    if (runtime.sourceId != sourceId || runtime.pageId != pageId || runtime.slotId != slotId
        || ! runtime.binding->sameFaderMapping (binding))
        runtime = { sourceId, pageId, slotId, Box<ControlBinding> (binding), {} };
    auto& pickup = runtime.pickup;
    if (binding.rangeMin != binding.rangeMax && ! pickup.accept (position, controlBindingPosition (binding), minimum, maximum))
        return false;

    const auto mapped = writeMappedBinding (binding, position);
    pickup.written (controlBindingPosition (binding));
    cv::Object action;
    action.set ("cmd", "setControlSlotValue");
    action.set ("pageId", pageId);
    action.set ("slotId", slotId);
    action.set ("value", position);
    recordPerformanceAction (cv::Value (action));
    recordGestureValue (binding.partId, binding.parameterId, mapped);
    return true;
}

int InstrumentHostService::stepFaderLayer (const std::string& pageId, int delta)
{
    const auto layer = rack->stepFaderLayer (pageId, delta);
    if (layer >= 0)
        surfaceLayerChanged (pageId);
    return layer;
}

std::string InstrumentHostService::hardwarePageId() const
{
    const auto& pages = rack->getPerformance().pages;
    if (! currentSurfacePageId.empty() && rack->getPerformance().findPage (currentSurfacePageId) != nullptr)
        return currentSurfacePageId;
    return pages.empty() ? std::string() : pages[0].pageId;
}

void InstrumentHostService::loadMackieSection()
{
    const auto stored = fromJson (loadFileAsString (mackieSectionFile()));
    mackieSection.store (stored.isObject() ? boolOf (propOr (stored, "enabled", true)) : true);
}

bool InstrumentHostService::saveMackieSection() const
{
    cv::Object root;
    root.set ("enabled", mackieSection.load());
    return writeTextAtomically (mackieSectionFile(), toJson (cv::Value (root)));
}

// The keys are the ones the app's state already uses for the same flags ("surfacePages").
void InstrumentHostService::loadSurfacePages()
{
    const auto stored = fromJson (loadFileAsString (surfacePagesFile()));
    if (! stored.isObject())
        return;   // never saved: every page off, as before
    applySurfacePagesVar (stored);
}

void InstrumentHostService::applySurfacePagesVar (const cv::Value& stored)
{
    const auto on = [&stored] (const char* key) { return boolOf (propOr (stored, key, false)); };
    const int skin = intOf (propOr (stored, "skin", 0));
    surfaceSkin = isPositiveAndBelow (skin, numControlSkins) ? skin : 0;
    knobsFollow = boolOf (propOr (stored, "knobsFollow", true));
    surfaceSoundcheckPage = on ("soundcheck");
    surfaceLayersPage     = on ("layers");
    surfaceDiscoverPage   = on ("discover");
    surfaceCuePage        = on ("cue");
    surfaceChangesPage    = on ("changes");
    surfaceMetersPage     = on ("meters");
    surfaceLivePage       = on ("live");
}

bool InstrumentHostService::saveSurfacePages() const
{
    return writeTextAtomically (surfacePagesFile(), toJson (surfacePagesVar()));
}

cv::Value InstrumentHostService::surfacePagesVar() const
{
    cv::Object root;
    root.set ("skin", surfaceSkin);
    root.set ("knobsFollow", knobsFollow);
    root.set ("soundcheck", surfaceSoundcheckPage);
    root.set ("layers",     surfaceLayersPage);
    root.set ("discover",   surfaceDiscoverPage);
    root.set ("cue",        surfaceCuePage);
    root.set ("changes",    surfaceChangesPage);
    root.set ("meters",     surfaceMetersPage);
    root.set ("live",       surfaceLivePage);
    return cv::Value (root);
}

void InstrumentHostService::drainMackieEvents()
{
    std::vector<PendingMackie> events;
    {
        const std::scoped_lock lock (midiActivityLock);
        events.swap (pendingMackie);
    }
    if (events.empty())
        return;

    bool moved = false;
    for (const auto& queued : events)
    {
        const auto& event = queued.event;
        const auto pageId = hardwarePageId();
        switch (event.kind)
        {
            case mackie::Event::Kind::fader:
                if (event.fromCtrl49 && onCtrl49Fader && onCtrl49Fader (event.index, event.value, queued.minimum, queued.maximum))
                {
                    faderPickups[(size_t) event.index] = {};
                    break;
                }
                moved = moveSurfaceFader (pageId, event.index, event.value, queued.minimum, queued.maximum, queued.sourceId) || moved;
                break;
            case mackie::Event::Kind::button:
                if (event.ctrl49Red && onCtrl49RedButton && onCtrl49RedButton(event.index,event.down)) break;
                if (event.ctrl49Green && onCtrl49GreenButton && onCtrl49GreenButton(event.index,event.down)) break;
                if (event.ctrl49Yellow && onCtrl49YellowButton && onCtrl49YellowButton(event.index,event.down)) break;
                if (event.ctrl49Blue && onCtrl49BlueButton && onCtrl49BlueButton (event.index, event.down))
                    break;
                pressSurfaceControl (pageId, "button", event.index, event.down);
                break;
            case mackie::Event::Kind::bank:
                if (event.down && !(event.fromCtrl49 && onCtrl49Bank && onCtrl49Bank(event.step)))
                    stepFaderLayer (pageId, event.step);
                break;
            case mackie::Event::Kind::transport:
            {
                // Play, stop and back to the start: what HoSTage's transport can do. Forward
                // and record have nothing to drive yet and are left alone.
                if (! event.down)
                    break;
                cv::Object command;
                const cv::Value owned (command);
                if (event.index == mackie::play)
                    command.set ("cmd", "transportPlay");
                else if (event.index == mackie::stop)
                    command.set ("cmd", "transportStop");
                else if (event.index == mackie::rewind)
                {
                    command.set ("cmd", "setTransportPosition");
                    command.set ("ppq", 0.0);
                }
                else
                    break;
                handleCommand (owned);
                break;
            }
            case mackie::Event::Kind::none:
                break;
        }
    }

    // A fader that wrote a virtual parameter (a part's level, a send) changed the manifest,
    // and every move changes what the drawing shows: one announce per drain, as for knobs.
    if (moved)
    {
        savePerformance();
        emitState();
    }
}

int InstrumentHostService::cyclePadLayer (const std::string& pageId, int padIndex)
{
    const auto layer = rack->cyclePadLayer (pageId, padIndex);
    if (layer >= 0)
        surfaceLayerChanged (pageId);
    return layer;
}

void InstrumentHostService::surfaceLayerChanged (const std::string& pageId)
{
    // The pad now answers to another slot's binding, so the listening set and any pickup
    // waiting on the old one are both stale.
    for (auto it = midiPickups.begin(); it != midiPickups.end();)
        it = it->first.first == pageId ? midiPickups.erase (it) : std::next (it);
    for (auto& runtime : faderPickups)
        if (runtime.pageId == pageId)
            runtime = {};
    refreshSlotNoteListening();
    savePerformance();
    emitState();
}

std::string InstrumentHostService::surfaceChordsPart() const
{
    const auto padsOn = [this] (const std::string& partId)
    {
        const auto live = chordsLiveOf (rack->chordsLive (partId));
        if (! live.present)
            return false;
        for (const auto chord : live.padChords)
            if (chord >= 0)
                return true;
        return false;
    };
    const auto& performance = rack->getPerformance();
    if (! performance.focusedPartId.empty() && padsOn (performance.focusedPartId))
        return performance.focusedPartId;
    for (const auto& part : performance.parts)
        if (padsOn (part.partId))
            return part.partId;
    return {};
}

bool InstrumentHostService::padIsFree (const std::string& pageId, int padIndex) const
{
    const auto* page = rack->getPerformance().findPage (pageId);
    if (page == nullptr)
        return false;
    const auto* slot = page->findSurfaceSlot ("pad", padIndex, page->activePadLayer (padIndex));
    return slot == nullptr || (slot->binding.isEmpty() && stepCount (slot->commandSteps) == 0 && slot->midiCc < 0 && slot->midiNote < 0);
}

bool InstrumentHostService::pressSurfacePad (const std::string& pageId, int padIndex, bool down,
                                             int velocity, int bank)
{
    if (pressSurfaceControl (pageId, "pad", padIndex, down))
        return true;
    if (! padIsFree (pageId, padIndex) || ! isPositiveAndBelow (padIndex - 1, 8))
        return false;
    auto& held = surfaceChordPadsHeld[(size_t) (padIndex - 1)];
    if (! down)
    {
        if (held.first.empty())
            return false;
        const auto released = rack->triggerChordPad (held.first, {}, held.second, 0);
        held = {};
        return released;
    }
    const auto partId = surfaceChordsPart();
    if (partId.empty())
        return false;
    held = { partId, clampTo (0, 3, bank) * 8 + padIndex - 1 };
    return rack->triggerChordPad (partId, {}, held.second, clampTo (1, 127, velocity));
}

int InstrumentHostService::padLight (const std::string& pageId, int padIndex, int bank) const
{
    if (padIsFree (pageId, padIndex) && isPositiveAndBelow (padIndex - 1, 8))
        if (const auto partId = surfaceChordsPart(); ! partId.empty())
        {
            const auto live = chordsLiveOf (rack->chordsLive (partId));
            const auto pad = clampTo (0, 3, bank) * 8 + padIndex - 1;
            const auto chord = live.padChords[(std::size_t) pad];
            if (chord < 0)
                return 0;
            // A chord's colour is its root around the circle of fifths, so neighbouring keys
            // get neighbouring colours and the same chord is the same colour on every pad.
            auto root = 0;
            if (const auto* part = rack->getPerformance().findPart (partId))
                for (const auto& slot : part->midiChain)
                    if (slot.type == "chord" && isPositiveAndBelow (chord, slot.fx.chordSet.size()))
                    {
                        const auto& set = slot.fx.chordSet[chord];
                        root = set.root >= 0 ? set.root : set.notes.empty() ? 0 : set.notes[0];
                        break;
                    }
            const auto hue = (float) (((root % 12) * 7) % 12) / 12.0f;
            const auto sounding = (live.pads & (1u << pad)) != 0;
            return rgbFromHsv (hue, 0.9f, sounding ? 1.0f : 0.3f);
        }
    return padLight (pageId, padIndex);
}

std::string InstrumentHostService::surfaceChordTitle (int bank) const
{
    const auto partId = surfaceChordsPart();
    if (partId.empty())
        return {};
    const auto live = chordsLiveOf (rack->chordsLive (partId));
    const auto* part = rack->getPerformance().findPart (partId);
    std::string name;
    if (part != nullptr && live.lastChord >= 0)
        for (const auto& slot : part->midiChain)
            if (slot.type == "chord")
            {
                name = slot.fx.setChordName (live.lastChord);
                break;
            }
    return std::string (" | ") + txt::charToString ((std::uint32_t) ('A' + clampTo (0, 3, bank)))
         + (! name.empty() ? " " + name : std::string());
}

int InstrumentHostService::switchLight (const std::string& pageId, int index)
{
    const auto* page = rack->getPerformance().findPage (pageId);
    const auto* slot = page != nullptr ? page->findSurfaceSlot ("switch", index, 0) : nullptr;
    if (slot == nullptr)
        return ctrl49::kSwitchLightNone;
    if (stepCount (slot->commandSteps) > 0)
    {
        const auto& first = itemOf (slot->commandSteps, 0);
        return textOf (prop (first, "action")) == "page" && textOf (prop (first, "target")) == pageId
                 ? ctrl49::kSwitchLightHere : ctrl49::kSwitchLightSet;
    }
    if (slot->binding.isEmpty())
        return ctrl49::kSwitchLightNone;
    const auto binding = slot->binding;
    const bool on = slot->latched || (bindingResolves (binding) && controlBindingPosition (binding) >= 0.5f);
    return on ? ctrl49::kSwitchLightHere : ctrl49::kSwitchLightSet;
}

int InstrumentHostService::padLight (const std::string& pageId, int padIndex) const
{
    const auto* page = rack->getPerformance().findPage (pageId);
    if (page == nullptr)
        return 0;

    const auto scaled = [] (int rgb, float amount)
    {
        const auto channel = [&] (int shift) { return roundToInt ((float) ((rgb >> shift) & 0xFF) * amount); };
        return (channel (16) << 16) | (channel (8) << 8) | channel (0);
    };

    const auto layer = page->activePadLayer (padIndex);
    const auto* slot = page->findSurfaceSlot ("pad", padIndex, layer);
    const auto colour = slot != nullptr && slot->colour >= 0 ? slot->colour : cr::padLayerColour (layer);

    if (slot && stepCount (slot->commandSteps) > 0) return colour;
    if (slot == nullptr || slot->binding.isEmpty())
        return page->padLayerCount (padIndex) > 1 ? scaled (colour, 0.1f) : 0;
    if (! bindingResolves (slot->binding))
        return scaled (0xFF0000, 0.3f);
    if (slot->binding.toggle && ! slot->latched)
        return scaled (colour, 0.3f);
    return colour;
}

bool InstrumentHostService::pressSurfaceControl (const std::string& pageId, const std::string& kind,
                                                 int index, bool down)
{
    const auto* page = rack->getPerformance().findPage (pageId);
    if (page == nullptr || (kind != "pad" && kind != "button" && kind != "switch"))
        return false;
    const auto* slot = page->findSurfaceSlot (kind, index, kind == "pad" ? page->activePadLayer (index) : 0);
    // A pad and a switch above one can run a sequence; "Show page" is the switch's usual one.
    if ((kind == "pad" || kind == "switch") && slot && stepCount (slot->commandSteps) > 0)
    {
        if (down) queueCommandSequence (slot->commandSteps, pageId + "/" + slot->slotId);
        if (slot->binding.isEmpty()) return true;
    }
    if (slot == nullptr || slot->binding.isEmpty() || ! bindingResolves (slot->binding)
        || slot->midiCc >= 0 || slot->midiNote >= 0)
        return false;

    const auto binding = slot->binding;
    const auto slotId = slot->slotId;
    float normalised = down ? 1.0f : 0.0f;
    if (binding.toggle)
    {
        if (! down)
            return false;
        const auto latched = txt::startsWith (binding.parameterId, "@bypass:")
                               ? controlBindingPosition (binding) < 0.5f : !slot->latched;
        rack->setSlotLatched (pageId, slotId, latched);
        normalised = latched ? 1.0f : 0.0f;
    }

    const auto mapped = writeMappedBinding (binding, normalised);
    cv::Object action;
    action.set ("cmd", "setControlSlotValue");
    action.set ("pageId", pageId);
    action.set ("slotId", slotId);
    action.set ("value", normalised);
    recordPerformanceAction (cv::Value (action));
    recordGestureValue (binding.partId, binding.parameterId, mapped);
    if (binding.toggle || isVirtualParameterId (binding.parameterId))
        savePerformance();
    emitState();
    return true;
}

bool InstrumentHostService::nudgeControlSlot (const std::string& pageId, const std::string& slotId,
                                              int delta)
{
    const auto* page = rack->getPerformance().findPage (pageId);
    const auto* slot = page != nullptr ? page->findSlot (slotId) : nullptr;
    if (slot == nullptr || slot->binding.isEmpty() || ! bindingResolves (slot->binding))
        return false;

    const auto& b = slot->binding;

    float current = 0.0f;
    if (isVirtualParameterId (b.parameterId))
    {
        current = virtualParameterValue (b.partId, b.parameterId);
    }
    else if (auto* parameter = resolveParameter (b.partId, b.parameterId))
    {
        current = parameter->getValue();
    }
    else
    {
        return false;
    }

    const auto position = b.stepped()
        ? b.stepBy (slotPositionFor (b, current), delta)
        : clampTo (0.0f, 1.0f, slotPositionFor (b, current) + (float) delta / 127.0f);
    const auto mapped = writeMappedBinding (b, position);
    if (! handlingCommand)
    {
        cv::Object action;
        action.set ("cmd", "setControlSlotValue");
        action.set ("pageId", pageId);
        action.set ("slotId", slotId);
        action.set ("value", position);
        recordPerformanceAction (cv::Value (action));
    }
    recordGestureValue (b.partId, b.parameterId, mapped);

    // A virtual nudge changed the manifest (fader, send, macro): persist it and let the UI
    // follow the hardware — plug-in nudges reach the UI through the drain instead.
    if (isVirtualParameterId (b.parameterId))
    {
        schedulePerformanceSave();
        emitStateSoon();
    }
    return true;
}

bool InstrumentHostService::bindingResolves (const ControlBinding& binding) const
{
    if (binding.isEmpty())
        return false;

    // A virtual address belongs to the rack itself, not a plug-in class: it resolves as
    // long as its part/return/macro still exists, whatever the part now hosts.
    if (isVirtualParameterId (binding.parameterId))
        return virtualParameterExists (binding.partId, binding.parameterId);

    // The target may be a rack part or an effect slot; either way the class it CURRENTLY
    // carries must still be the one the binding was assigned against.
    const auto currentClass = targetClassCeId (binding.partId);
    if (currentClass.empty() || currentClass != binding.pluginCeId)
        return false;

    const auto it = partParameters.find (binding.partId);
    return it != partParameters.end()
        && it->second.inventory->find (binding.parameterId) != nullptr;
}

void InstrumentHostService::releaseSampleAudition(int pad)
{
    if(auto held=sampleAuditions.extract(pad);!held.empty())
    {
        cm::MidiBuffer midi;midi.addEvent(cm::MidiMessage::noteOff(1,held.mapped().second),0);
        rack->sendPartMidi(held.mapped().first,rackEvents (midi));
    }
}

std::vector<std::string> InstrumentHostService::buildToolPage(const std::string& kind,int encoder,int delta,int pad)
{
    const auto& rig=rack->getPerformance();
    cv::Value command{cv::Object()};auto& edit=*objectOf (command);
    std::vector<std::string> labels;
    auto field=[&](const char* key,cv::Value value){edit.set (key,value);};
    auto label=[&](std::string name,std::string value){labels.push_back (name+"|"+value);};
    if(kind=="samples" || kind=="keys")
    {
        auto* source=dynamic_cast<OneShotSampler*>(rack->getInstrument(buildSamplePart));
        if(!source)return {"Instrument|Choose sample part"};
        if(encoder==0)toolSample=clampTo(0,63,toolSample+delta);
        if(pad>=0)toolSample=(toolSample/8)*8+pad;
        const auto row=source->padSettings(toolSample,true);
        if(pad>=0)
        {
            releaseSampleAudition(pad);
            const int note=intOf (prop (row, "root"));cm::MidiBuffer midi;
            midi.addEvent(cm::MidiMessage::noteOn(1,note,(std::uint8_t)100),0);
            if(rack->sendPartMidi(buildSamplePart,rackEvents (midi)))sampleAuditions[pad]={buildSamplePart,note};
        }
        label("Pad "+std::to_string (toolSample+1),textOf (prop (row, "name")));
        const bool keys=kind=="keys";
        const std::vector<std::string> fields=keys?std::vector<std::string>{"root","low","high","transpose","held","choke","level"}:std::vector<std::string>{"start","end","fadeIn","fadeOut","level","transpose","dynamics"};
        for(int i=0;i<(int)fields.size();++i)
        {
            const auto key=fields[(std::size_t)i];const auto value=prop (row, key);
            label(key,textOf (value));
            if(encoder!=i+1)continue;
            const double step=key=="start"||key=="end"?.005:key=="level"||key=="dynamics"?.01:1.0;
            edit.set (key,key=="held"?cv::Value(delta>0):cv::Value(doubleOf (value)+delta*step));
            field("cmd","configureSamplePad");field("partId",buildSamplePart);field("pad",toolSample);
        }
    }
    else
    {
        const auto* pattern=rig.findPattern(buildPatternId);
        if(!pattern)return {"Pattern|Choose in Build"};
        std::vector<const perf::Lane*> lanes;
        const auto type=kind=="steps"?perf::LaneType::parameter:perf::LaneType::drum;
        for(const auto& lane:pattern->lanes)if(lane.type==type)lanes.push_back (&lane);
        if(lanes.empty())return {kind=="steps"?"Steps|Add parameter lane":"Kit|Add drum lanes"};
        toolLane=clampTo(0,(int)lanes.size()-1,toolLane+(encoder==0?delta:0));
        const auto& lane=*lanes[(std::size_t)toolLane];
        field("patternId",pattern->patternId);field("laneId",lane.laneId);
        label("Lane",lane.name);
        if(kind=="beatbox")
        {
            std::vector<decltype(rig.findPart(std::string()))> microphones;
            for(const auto& part:rig.parts)if(part.liveInput)microphones.push_back (&part);
            if(microphones.empty())return {"Microphone|Add live input"};
            toolMic=clampTo(0,(int)microphones.size()-1,toolMic+(encoder==1?delta:0));
            const auto* mic=microphones[(std::size_t)toolMic];
            field("input",mic->partId);
            label("Microphone",mic->pluginName);
            if (encoder == 2) beatboxBars = clampTo (1, 4, beatboxBars + delta);
            label ("Bars", std::to_string (beatboxBars));
            label("Take",beatbox.mode);
            label("Pad 1","Teach");label("Pad 2","Record");label("Pad 3","Keep");label("Pad 4","Cancel");
            if(pad>=0 && pad<4)field("cmd",std::vector<std::string>{"beatboxTrain","beatboxRecord","keepBeatboxTake","beatboxCancel"}[(std::size_t)pad]);
            field ("bars", beatboxBars);
        }
        else if(kind=="groove")
        {
            if(encoder==1)toolBars=delta>0?std::min(16,toolBars*2):std::max(4,toolBars/2);
            label("Bars",std::to_string (toolBars));label("Pad 8","Keep groove");label("Status",grooveReport);
            if(pad==7){field("cmd","takeKitGroove");field("bars",toolBars);}
            else if(pad>=0){field("cmd","kitPad");field("pad",pad);}
        }
        else if(kind=="energy")
        {
            label("Energy",std::to_string (pattern->energy));label("Lines",pattern->energyLines?"Thin":"Written");
            label("Pad 8","Keep pattern");
            if(encoder==1){field("cmd","setPatternEnergy");field("energy",pattern->energy+delta);}
            if(encoder==2){field("cmd","setPatternOptions");field("energyLines",delta>0);}
            if(encoder==4)buildEnergyLinked=delta>0;
            label("Linked",buildEnergyLinked?"Playing patterns":"This pattern");
            if(pad==7)field("cmd","keepPatternEnergy");
        }
        else if(kind=="duck")
        {
            const auto* target=rig.findPart(lane.duckPartId);
            label("Target",target?target->pluginName:"Off");
            if(encoder==1)
            {
                int index=-1;
                for(int i=0;i<(int)rig.parts.size();++i)if(rig.parts[(std::size_t)i].partId==lane.duckPartId)index=i;
                index=clampTo(-1,(int)rig.parts.size()-1,index+delta);
                field("cmd","setLaneOptions");field("duckPartId",index<0?std::string():rig.parts[(std::size_t)index].partId);
            }
            const std::vector<std::string> keys{"duckDepthDb","duckAttackMs","duckHoldMs","duckReleaseSteps"};
            const std::vector<std::string> titles{"Depth dB","Attack ms","Hold ms","Release 16ths"};
            const int vals[]{lane.duckDepthDb,lane.duckAttackMs,lane.duckHoldMs,lane.duckReleaseSteps};
            for(int i=0;i<4;++i)
            {
                label(titles[i],std::to_string (vals[i]));
                if(encoder==i+2){field("cmd","setLaneOptions");edit.set (keys[(std::size_t)i],vals[i]+delta);}
            }
        }
        else if(kind=="steps")
        {
            toolStep=clampTo(0,lane.stepCount-1,toolStep+(encoder==1?delta:0));
            if(pad>=0)toolStep=std::min(lane.stepCount-1,(toolStep/8)*8+pad);
            const auto& step=lane.steps[(std::size_t)toolStep];
            label("Step",std::to_string (toolStep+1));label("Value",txt::fromDouble(step.value,2));
            label("Shape",lane.glide?"Glide":"Jump");label("Range",txt::fromDouble(lane.fxRange,2));
            if(pad>=0){field("cmd","toggleStep");field("index",toolStep);}
            if(encoder==2){field("cmd","setStep");field("index",toolStep);field("value",clampTo(0.,1.,step.value+delta*.01));}
            if(encoder==3){field("cmd","setLaneOptions");field("glide",delta>0);}
            if(encoder==4){field("cmd","setLaneOptions");field("fxRange",lane.fxRange+delta*.01);}
        }
    }
    if(kind=="samples" && !hasProp (command, "cmd"))
        if(auto* source=dynamic_cast<OneShotSampler*>(rack->getInstrument(buildSamplePart)))
        {
            const auto row=source->padSettings(toolSample,true);std::string trace;
            if(auto* peaks=arrayOf (prop (row, "peaks"));peaks && !peaks->empty())
                for(std::size_t i=0;i<32;++i)
                {
                    const float level=(float)doubleOf ((*peaks)[i*peaks->size()/32]);
                    trace+=txt::charToString((std::uint32_t)('A'+clampTo(0,25,roundToInt(level*25))));
                }
            labels.push_back (trace);
        }
    if(hasProp (command, "cmd"))handleCommand(command);
    return labels;
}

void InstrumentHostService::buildPressure(int pad,int pressure)
{
    auto it=heldBuildPads.find("ctrl-kit-"+std::to_string (pad));
    if(it==heldBuildPads.end() || it->second.repeatSlot<0)return;
    auto* pattern=rack->getPerformance().findPattern(it->second.pattern);
    if(pattern && !pattern->kitFull)rack->getEngine().setRepeatPressure(it->second.repeatSlot,pressure);
    if(!padPressureSeen){padPressureSeen=true;emitState();}
}

perf::SongRole songRoleOf (const Performance& performance, const std::string& trackId)
{
    perf::SongRole role;
    for (size_t i = 0; i < performance.setlist.items.size(); ++i)
    {
        bool led = false;
        for (const auto& track : performance.setlist.items[i].tracks)
        {
            const bool leads = ! led && track.kind == "chords";
            led = led || leads;
            if (track.trackId != trackId) continue;
            role.song = (int) i;
            role.leads = leads;
            role.silent = track.kind == "chords" && track.silent;
            role.byHand = std::make_shared<std::atomic<bool>> (track.byHand);
            if (track.kind == "notes")
                role.follow = track.follow == "nearest" ? perf::SongRole::Follow::nearest
                            : track.follow == "root" ? perf::SongRole::Follow::root : perf::SongRole::Follow::off;
            return role;
        }
    }
    return role;
}

void followPartKeys (perf::CompiledSong& song, const Performance& performance)
{
    for(auto& compiled:song.patterns)if(auto* source=performance.findPattern(compiled.patternId))
        for(int i=0;i<source->lanes.size();++i)
        {
            const auto& row=source->lanes[i];auto& lane=compiled.lanes[(size_t)i];
            if(lane.follow || lane.duckNotes)if(auto* part=performance.findPart(row.lineSource.empty()?row.targetPartId:row.lineSource))
            {lane.scaleRoot=part->keyRoot;lane.minorScale=txt::containsIgnoreCase (part->keyScale, "minor");lane.sourceLow=part->midi.keyLow;lane.sourceHigh=part->midi.keyHigh;lane.sourceChannel=part->midi.channel;}
        }
}

void InstrumentHostService::recompilePerformance()
{
    releaseStepFx(-1);
    const auto& performance = rack->getPerformance();

    perf::CompileContext context;
    context.partIndexFor = [this] (const std::string& partId)
    {
        return rack->partIndexFor (partId);
    };
    context.parameterResolves = [this] (const std::string& targetId, const std::string& parameterId,
                                        const std::string& expectedCeId)
    {
        // The Stage 2 honesty rule, applied to automation: the address must exist AND the
        // target must still carry the class the lane was authored against. A lane that fails
        // this compiles to silence and shows unresolved — it is never retargeted by name.
        if (! targetParameterExists (targetId, parameterId))
            return false;
        if (isVirtualParameterId (parameterId) || expectedCeId.empty())
            return true;
        return targetClassCeId (targetId) == expectedCeId;
    };

    // A song's first chords track leads; its notes tracks follow as they were told to.
    context.songRoleFor = [&performance] (const std::string& trackId) { return songRoleOf (performance, trackId); };

    auto song=perf::compileSong(performance.patterns,performance.clips,context);
    followPartKeys (*song, performance);
    const auto measured=measuredRoundTrips.find(audioTimingKey());
    if(measured!=measuredRoundTrips.end())
        for(auto& pattern:song->patterns)for(auto& lane:pattern.lanes)
            if(lane.type==perf::LaneType::drum && isPositiveAndBelow(lane.partIndex,performance.parts.size()) && performance.parts[lane.partIndex].hardware)
                lane.advanceMs=measured->second;
    std::map<std::pair<std::string,std::string>,std::shared_ptr<std::atomic<float>>> bases;
    for(auto& target:song->parameterTargets)
        if(auto* proxy=dynamic_cast<PluginWorkerBoundary*>(targetProcessor(target.targetId)))
            if(auto* parameter=resolveParameter(target.targetId,target.parameterId))
            {
                target.timed=proxy->automationBlock();target.parameter=parameter->getParameterIndex();target.base=parameter->getValue();
                if(target.restore || target.relative)
                {
                    auto& base=bases[{target.targetId,target.parameterId}];if(!base)base=std::make_shared<std::atomic<float>>(-1.f);
                    target.playBase=base;target.mirror=proxy->parameterMirror(target.parameter);
                }
            }
    for(const auto& [id,laneId]:liveKitMutes)
        if(const auto* pattern=performance.findPattern(id))
            if(const auto* lane=pattern->findLane(laneId))
            {
                int index=song->indexOfPattern(id);
                if(index>=0)if(auto mute=song->patterns[(size_t)index].lanes[(size_t)(lane-pattern->lanes.data())].liveMuted)mute->store(true);
            }
    rack->getEngine().setSong(std::move(song),++songGeneration);
}

namespace
{
    struct CapturedMidiNote
    {
        std::int64_t startSample = 0;
        std::int64_t endSample = 0;
        int note = 60;
        int velocity = 100;
        int channel = 1;
    };

    std::vector<CapturedMidiNote> extractCapturedNotes (
        const perf::MidiCaptureJournal::Snapshot& history,
        std::int64_t firstSample, std::int64_t lastSample)
    {
        struct HeldNote
        {
            bool active = false;
            std::int64_t startSample = 0;
            int velocity = 100;
        };

        std::array<std::array<HeldNote, 128>, 16> held {};
        std::vector<CapturedMidiNote> notes;
        notes.reserve (history.events.size() / 2 + 1);

        const auto finishHeld = [&notes] (HeldNote& active, int note, int channel,
                                          std::int64_t endSample)
        {
            if (! active.active)
                return;
            notes.push_back ({ active.startSample, std::max (active.startSample + 1, endSample),
                               note, active.velocity, channel });
            active = {};
        };

        for (const auto& event : history.events)
        {
            if (event.samplePosition < firstSample || event.samplePosition > lastSample)
                continue;
            const auto message = event.message();
            const auto channel = clampTo (1, 16, message.getChannel());
            if (message.isAllNotesOff() || message.isAllSoundOff())
            {
                for (int note = 0; note < 128; ++note)
                    finishHeld (held[(size_t)channel-1][(size_t)note], note, channel, event.samplePosition);
                continue;
            }
            if (! message.isNoteOnOrOff())
                continue;

            const auto note = clampTo (0, 127, message.getNoteNumber());
            auto& active = held[(size_t) (channel - 1)][(size_t) note];
            if (message.isNoteOn())
            {
                finishHeld (active, note, channel, event.samplePosition);
                active = { true, event.samplePosition,
                           clampTo (1, 127, (int) message.getVelocity()) };
            }
            else
            {
                finishHeld (active, note, channel, event.samplePosition);
            }
        }

        // A key still held when capture closes ends at the loop/take boundary.
        for (int channel = 1; channel <= 16; ++channel)
            for (int note = 0; note < 128; ++note)
                finishHeld (held[(size_t) (channel - 1)][(size_t) note], note, channel,
                            lastSample);

        std::stable_sort (notes.begin(), notes.end(), [] (const auto& a, const auto& b)
        {
            return a.startSample < b.startSample;
        });
        return notes;
    }

    struct CaptureGrid { int stepCount = 16; int stepsPerBeat = 4; };

    CaptureGrid captureGridFor (double phrasePpq)
    {
        constexpr int candidateRates[] { 16, 12, 8, 6, 4, 3, 2, 1 };
        for (const auto rate : candidateRates)
        {
            const auto steps = std::max (1, (int) std::ceil (phrasePpq * (double) rate));
            if (steps <= 128)
                return { steps, rate };
        }
        return { 128, 1 };
    }

    CaptureGrid freezeGridFor (double phrasePpq)
    {
        // Pattern lengths are rational because every source lane is steps / stepsPerBeat.
        // Prefer a rate that represents the bounced span exactly so the new loop cannot
        // acquire a rounding seam after repeated playback.
        for (int rate = 16; rate >= 1; --rate)
        {
            const auto exactSteps = phrasePpq * (double) rate;
            const auto rounded = (int) std::llround (exactSteps);
            if (rounded >= 1 && rounded <= 128
                && std::abs (exactSteps - (double) rounded) < 1.0e-7)
                return { rounded, rate };
        }
        return captureGridFor (phrasePpq);
    }

    bool channelIsPresent (const std::vector<CapturedMidiNote>& notes, int channel)
    {
        return std::any_of (notes.begin(), notes.end(), [channel] (const auto& note)
        {
            return note.channel == channel;
        });
    }

    perf::Lane makeCaptureLane (int channel, const CaptureGrid& grid,
                                const std::string& targetPartId, bool multipleChannels)
    {
        perf::Lane lane;
        lane.laneId = cb::uuid();
        lane.type = perf::LaneType::chord;
        lane.name = multipleChannels ? "Captured notes — Ch " + std::to_string (channel)
                                     : "Captured notes";
        lane.targetPartId = targetPartId;
        lane.channel = channel;
        lane.stepCount = grid.stepCount;
        lane.stepsPerBeat = grid.stepsPerBeat;
        lane.resizeSteps();
        return lane;
    }

    void placeCapturedNote (perf::Lane& lane, const CapturedMidiNote& note,
                            std::int64_t captureOrigin, double ppqPerSample,
                            double phaseOffsetPpq = 0.0, double loopLengthPpq = 0.0)
    {
        auto eventPpq = phaseOffsetPpq
                      + (double) (note.startSample - captureOrigin) * ppqPerSample;
        if (loopLengthPpq > 0.0)
        {
            eventPpq = std::fmod (eventPpq, loopLengthPpq);
            if (eventPpq < 0.0)
                eventPpq += loopLengthPpq;
        }

        const auto exactStep = eventPpq * (double) lane.stepsPerBeat;
        const auto roundedStep = (int) std::llround (exactStep);
        const auto stepIndex = loopLengthPpq > 0.0
            ? ((roundedStep % lane.stepCount) + lane.stepCount) % lane.stepCount
            : clampTo (0, lane.stepCount - 1, roundedStep);
        auto& step = lane.steps[stepIndex];
        const auto durationSteps = (double) (note.endSample - note.startSample)
                                   * ppqPerSample * (double) lane.stepsPerBeat;

        if (! step.active)
        {
            step.note = note.note;
            step.velocity = note.velocity;
            step.microtiming = clampTo (-0.5f, 0.5f,
                                              (float) (exactStep - roundedStep));
            step.gate = clampTo (0.05f, 4.0f, (float) durationSteps);
        }
        else
        {
            if (std::find (step.chordNotes.begin(), step.chordNotes.end(), step.note) == step.chordNotes.end())
                step.chordNotes.push_back (step.note);
            if (std::find (step.chordNotes.begin(), step.chordNotes.end(), note.note) == step.chordNotes.end())
                step.chordNotes.push_back (note.note);
            step.velocity = std::max (step.velocity, note.velocity);
            step.gate = std::max (step.gate,
                                    clampTo (0.05f, 4.0f, (float) durationSteps));
        }
        step.active = true;
    }

    void appendCapturedEvent (perf::MidiCaptureJournal::Snapshot& capture,
                              const perf::MidiMessage& message,   // ported: the render's own message type
                              std::int64_t samplePosition)
    {
        const auto* bytes = message.getRawData();
        const auto size = message.getRawDataSize();
        if (bytes == nullptr || size < 1 || size > 3)
            return;

        const auto statusClass = bytes[0] & 0xf0;
        if (statusClass < 0x80 || statusClass > 0xe0)
            return;

        perf::MidiCaptureJournal::Event event;
        event.samplePosition = samplePosition;
        event.packedMessage = (std::uint32_t) size << 24;
        for (int i = 0; i < size; ++i)
            event.packedMessage |= (std::uint32_t) bytes[i] << (8 * i);
        capture.events.push_back (event);
    }
}

void InstrumentHostService::createRetrospectiveClip (double seconds)
{
    auto& performance = const_cast<Performance&> (rack->getPerformance());
    auto& engine = rack->getEngine();
    const auto history = engine.recentMidi (
        clampTo (1.0, perf::MidiCaptureJournal::maxHistorySeconds, seconds));
    auto notes = extractCapturedNotes (history, history.startSample, history.endSample);

    if (notes.empty())
    {
        emitError ("No notes were played in that part of the MIDI history.");
        return;
    }

    auto captureStart = notes.front().startSample;
    auto captureEnd = captureStart + 1;
    for (const auto& note : notes)
        captureEnd = std::max (captureEnd, note.endSample);

    const auto tempo = clampTo (20.0, 300.0, engine.getTransport().getTempo());
    const auto ppqPerSample = tempo / (60.0 * std::max (1.0, history.sampleRate));
    const auto maxPhraseSamples = (std::int64_t) std::floor (128.0 / ppqPerSample);
    const bool trimmed = captureEnd - captureStart > maxPhraseSamples;
    if (trimmed)
        captureStart = captureEnd - maxPhraseSamples;

    notes.erase (std::remove_if (notes.begin(), notes.end(), [captureStart] (const auto& note)
    {
        return note.endSample <= captureStart;
    }), notes.end());
    for (auto& note : notes)
        note.startSample = std::max (note.startSample, captureStart);

    const auto phrasePpq = std::max (1.0 / 16.0,
                                      (double) (captureEnd - captureStart) * ppqPerSample);
    const auto grid = captureGridFor (phrasePpq);
    int channels = 0;
    for (int channel = 1; channel <= 16; ++channel)
        channels += channelIsPresent (notes, channel) ? 1 : 0;

    const auto capturedName = "Retrospective " + cb::formatted (cb::nowMs(), "%H:%M:%S");
    auto pattern = perf::Pattern::create (capturedName);
    for (int channel = 1; channel <= 16; ++channel)
    {
        if (! channelIsPresent (notes, channel))
            continue;
        auto lane = makeCaptureLane (channel, grid, performance.focusedPartId, channels > 1);
        for (const auto& note : notes)
            if (note.channel == channel)
                placeCapturedNote (lane, note, captureStart, ppqPerSample);
        pattern.lanes.push_back (std::move (lane));
    }

    perf::Clip clip;
    clip.clipId = cb::uuid();
    clip.patternId = pattern.patternId;
    clip.name = capturedName;
    clip.launchQuantize = performance.transport.defaultQuantize;

    lastRetrospectivePatternId = pattern.patternId;
    lastRetrospectiveClipId = clip.clipId;
    lastRetrospectiveNoteCount = (int) notes.size();
    lastRetrospectiveStepCount = grid.stepCount;
    lastRetrospectiveSeconds = (double) (captureEnd - captureStart) / history.sampleRate;
    lastRetrospectiveTrimmed = trimmed || history.eventCapacityReached;

    performance.patterns.push_back (std::move (pattern));
    performance.clips.push_back (std::move (clip));
    recompilePerformance();
    savePerformance();
    emitState();
}

void InstrumentHostService::freezeMidiClip (const std::string& clipId, int requestedCycles)
{
    auto& performance = const_cast<Performance&> (rack->getPerformance());
    const auto* sourceClip = performance.findClip (clipId);
    const auto* sourcePattern = sourceClip != nullptr
                                  ? performance.findPattern (sourceClip->patternId) : nullptr;
    if (sourceClip == nullptr || sourcePattern == nullptr)
    {
        emitError ("Unknown clip or source pattern.");
        return;
    }
    if (sourceClip->frozenMidi)
    {
        emitError ("That clip is already frozen MIDI.");
        return;
    }

    const auto cycles = clampTo (1, 8, requestedCycles);
    const auto sourceLengthPpq = std::max (0.0625, sourcePattern->lengthPpq());
    const auto resultLengthPpq = sourceLengthPpq * (double) cycles;
    if (resultLengthPpq > 128.0)
    {
        emitError ("That many cycles exceed the editable 128-beat MIDI freeze limit.");
        return;
    }

    std::set<int> targetParts;
    for (const auto& lane : sourcePattern->lanes)
    {
        if (lane.type == perf::LaneType::parameter)
            continue;
        const auto index = performance.indexOfPart (lane.targetPartId);
        if (isPositiveAndBelow (index, perf::PerformanceEngine::maxParts))
            targetParts.insert (index);
    }
    if (targetParts.empty())
    {
        emitError ("This clip has no playable MIDI lanes to freeze.");
        return;
    }

    // Render in isolation: the live graph, transport and plug-ins are untouched. One warm-up
    // cycle establishes arp/echo/chorder state; the following requested cycles become the
    // steady, loopable result. Seeded probability remains deterministic in the source engine.
    constexpr double renderSampleRate = 48000.0;
    constexpr int renderBlockSize = 256;
    const auto tempo = clampTo (20.0, 300.0, rack->getEngine().getTransport().getTempo());
    const auto ppqPerSample = tempo / (60.0 * renderSampleRate);
    const auto captureStartPpq = sourceLengthPpq;
    const auto captureEndPpq = captureStartPpq + resultLengthPpq;
    const auto captureSamples = (std::int64_t) std::ceil (resultLengthPpq / ppqPerSample);

    std::vector<perf::Pattern> renderPatterns;
    renderPatterns.push_back (*sourcePattern);
    auto renderClip = *sourceClip;
    renderClip.clipId = "@midi-freeze";
    renderClip.launchQuantize = perf::Quantize::immediate;
    renderClip.loop = true;
    renderClip.followClipId.clear();
    renderClip.followAfterLoops = 0;
    renderClip.followAction = "none";
    renderClip.fillPatternId.clear();
    renderClip.frozenMidi = false;
    std::vector<perf::Clip> renderClips;
    renderClips.push_back (renderClip);

    perf::CompileContext context;
    context.partIndexFor = [&performance] (const std::string& partId)
    {
        return performance.indexOfPart (partId);
    };
    context.parameterResolves = [] (const std::string&, const std::string&,
                                    const std::string&) { return false; };

    // On the heap: an engine is half a megabyte, and a Windows thread's whole stack is one.
    const auto rendererOwner = std::make_unique<perf::PerformanceEngine>();
    auto& renderer = *rendererOwner;
    renderer.prepare (renderSampleRate, renderBlockSize,
                      std::min ((int) performance.parts.size(), (int) perf::PerformanceEngine::maxParts));
    renderer.setSong (perf::compileSong (renderPatterns, renderClips, context), 1);
    renderer.getTransport().setTempo (tempo);
    renderer.getTransport().setTimeSignature (
        rack->getEngine().getTransport().getTimeSignatureNumerator(),
        rack->getEngine().getTransport().getTimeSignatureDenominator());
    renderer.getTransport().start();
    renderer.launchClip (0, perf::Quantize::immediate);

    struct PartRender
    {
        int partIndex = -1;
        std::unique_ptr<perf::MidiInsertRack> inserts;
        perf::MidiCaptureJournal::Snapshot capture;
        perf::MidiBuffer output;
    };
    std::vector<PartRender> partRenders;
    partRenders.reserve (targetParts.size());
    for (const auto partIndex : targetParts)
    {
        PartRender part;
        part.partIndex = partIndex;
        part.inserts = std::make_unique<perf::MidiInsertRack>();
        part.inserts->setSlots (performance.parts[(std::size_t) partIndex].midiChain);
        part.inserts->prepare (renderBlockSize);
        part.capture.sampleRate = renderSampleRate;
        part.capture.startSample = 0;
        part.capture.endSample = captureSamples;
        part.capture.requestedSeconds = (double) captureSamples / renderSampleRate;
        partRenders.push_back (std::move (part));
    }

    perf::MidiBuffer noLiveInput;
    const auto maximumBlocks = 4 + (int) std::ceil (
        captureEndPpq / ppqPerSample / (double) renderBlockSize);
    for (int blockIndex = 0; blockIndex < maximumBlocks
                              && renderer.getTransport().getPositionPpq() < captureEndPpq;
         ++blockIndex)
    {
        renderer.processBlock (renderBlockSize, noLiveInput);
        const auto block = renderer.lastBlockTime();
        for (auto& part : partRenders)
        {
            part.inserts->process (renderer.stagingFor (part.partIndex), part.output,
                                   block, renderBlockSize);
            for (const auto metadata : part.output)
            {
                const auto eventPpq = block.startPpq
                                      + block.ppqPerSample * (double) metadata.samplePosition;
                if (eventPpq + 1.0e-9 < captureStartPpq
                    || eventPpq >= captureEndPpq - 1.0e-9)
                    continue;
                const auto relativeSample = (std::int64_t) std::llround (
                    (eventPpq - captureStartPpq) / ppqPerSample);
                appendCapturedEvent (part.capture, metadata.getMessage(), relativeSample);
            }
        }
    }

    const auto grid = freezeGridFor (resultLengthPpq);
    auto frozenPattern = perf::Pattern::create (sourceClip->name + " (Frozen MIDI)");
    int totalNotes = 0;
    for (const auto& part : partRenders)
    {
        auto notes = extractCapturedNotes (part.capture, 0, captureSamples);
        if (notes.empty())
            continue;
        totalNotes += (int) notes.size();

        int channelCount = 0;
        for (int channel = 1; channel <= 16; ++channel)
            channelCount += channelIsPresent (notes, channel) ? 1 : 0;

        const auto& target = performance.parts[part.partIndex];
        const auto targetName = ! target.pluginName.empty()
                                  ? target.pluginName : "Part " + std::to_string (part.partIndex + 1);
        for (int channel = 1; channel <= 16; ++channel)
        {
            if (! channelIsPresent (notes, channel))
                continue;
            auto lane = makeCaptureLane (channel, grid, target.partId, channelCount > 1);
            lane.name = "Frozen — " + targetName
                        + (channelCount > 1 ? " · Ch " + std::to_string (channel) : std::string());
            for (const auto& note : notes)
                if (note.channel == channel)
                    placeCapturedNote (lane, note, 0, ppqPerSample);
            frozenPattern.lanes.push_back (std::move (lane));
        }
    }

    if (totalNotes == 0)
    {
        emitError ("The selected clip produced no notes to freeze.");
        return;
    }

    perf::Clip frozenClip;
    frozenClip.clipId = cb::uuid();
    frozenClip.patternId = frozenPattern.patternId;
    frozenClip.name = sourceClip->name + " (Frozen MIDI)";
    frozenClip.launchQuantize = sourceClip->launchQuantize;
    frozenClip.loop = true;
    frozenClip.frozenMidi = true;
    frozenClip.frozenFromClipId = sourceClip->clipId;
    frozenClip.frozenCycles = cycles;
    frozenClip.frozenNoteCount = totalNotes;

    performance.patterns.push_back (std::move (frozenPattern));
    performance.clips.push_back (std::move (frozenClip));
    recompilePerformance();
    savePerformance();
    emitState();
}

void InstrumentHostService::startMidiLoop (const std::string& clipId)
{
    if (midiLoopRecording)
    {
        emitError ("A MIDI loop pass is already recording.");
        return;
    }

    auto& engine = rack->getEngine();
    midiLoopOverdub = ! clipId.empty();
    midiLoopTargetClipId = clipId;
    midiLoopStartPhasePpq = 0.0;

    if (midiLoopOverdub)
    {
        const auto& performance = rack->getPerformance();
        const auto index = performance.indexOfClip (clipId);
        const auto* clip = performance.findClip (clipId);
        const auto* pattern = clip != nullptr ? performance.findPattern (clip->patternId) : nullptr;
        if (index < 0 || clip == nullptr || pattern == nullptr || ! clip->looperLayer)
        {
            midiLoopOverdub = false;
            midiLoopTargetClipId = {};
            emitError ("That clip is not a MIDI looper layer.");
            return;
        }

        midiLoopStartPhasePpq = (double) engine.clipPhase (index) * pattern->lengthPpq();
        if (! engine.isClipActive (index))
            engine.launchClip (index, perf::Quantize::immediate);
    }

    midiLoopStartSample = engine.midiHistorySamplePosition();
    midiLoopRecording = true;

    // Closing the first pass must immediately have a clock to play against. Starting here is
    // also what makes a looper useful without first visiting the transport controls.
    if (! engine.getTransport().isPlaying())
        engine.getTransport().start();

    emitState();
}

void InstrumentHostService::finishMidiLoop()
{
    if (! midiLoopRecording)
    {
        emitError ("No MIDI loop pass is recording.");
        return;
    }

    auto& performance = const_cast<Performance&> (rack->getPerformance());
    auto& engine = rack->getEngine();
    const auto wasOverdub = midiLoopOverdub;
    const auto targetClipId = midiLoopTargetClipId;
    const auto startSample = midiLoopStartSample;
    const auto startPhasePpq = midiLoopStartPhasePpq;
    const auto endSample = engine.midiHistorySamplePosition();
    const auto sampleRate = std::max (1.0, engine.midiHistorySampleRate());

    midiLoopRecording = false;
    midiLoopOverdub = false;
    midiLoopTargetClipId = {};
    midiLoopStartSample = 0;
    midiLoopStartPhasePpq = 0.0;

    if (endSample <= startSample)
    {
        emitError ("The loop pass was too short to record.");
        emitState();
        return;
    }

    const auto elapsedSeconds = (double) (endSample - startSample) / sampleRate;
    const auto history = engine.recentMidi (std::min (
        perf::MidiCaptureJournal::maxHistorySeconds, elapsedSeconds + 0.1));
    auto notes = extractCapturedNotes (history,
                                      std::max ((std::int64_t) startSample,
                                                  (std::int64_t) history.startSample),
                                      endSample);
    if (notes.empty())
    {
        emitError ("No notes were played during that loop pass.");
        emitState();
        return;
    }

    const auto tempo = clampTo (20.0, 300.0, engine.getTransport().getTempo());
    const auto ppqPerSample = tempo / (60.0 * sampleRate);

    if (wasOverdub)
    {
        auto* clip = performance.findClip (targetClipId);
        auto* pattern = clip != nullptr ? performance.findPattern (clip->patternId) : nullptr;
        if (clip == nullptr || pattern == nullptr || ! clip->looperLayer)
        {
            emitError ("The looper layer disappeared before the overdub finished.");
            emitState();
            return;
        }

        const auto loopPpq = pattern->lengthPpq();
        const auto grid = captureGridFor (loopPpq);
        int channels = 0;
        for (int channel = 1; channel <= 16; ++channel)
            channels += channelIsPresent (notes, channel) ? 1 : 0;

        for (int channel = 1; channel <= 16; ++channel)
        {
            if (! channelIsPresent (notes, channel))
                continue;

            perf::Lane* lane = nullptr;
            for (auto& candidate : pattern->lanes)
                if (candidate.type == perf::LaneType::chord && candidate.channel == channel)
                {
                    lane = &candidate;
                    break;
                }

            if (lane == nullptr)
            {
                auto added = makeCaptureLane (channel, grid, performance.focusedPartId,
                                              channels > 1 || ! pattern->lanes.empty());
                pattern->lanes.push_back (std::move (added));
                lane = &pattern->lanes.back();
            }

            for (const auto& note : notes)
                if (note.channel == channel)
                    placeCapturedNote (*lane, note, startSample, ppqPerSample,
                                       startPhasePpq, loopPpq);
        }

        ++clip->overdubPasses;
        recompilePerformance();
        savePerformance();
        emitState();
        return;
    }

    // The first pass defines the layer. Whole-beat closure absorbs button-release latency and
    // produces a rehearsable loop; sub-step timing inside the pass remains in microtiming.
    const auto rawLoopPpq = (double) (endSample - startSample) * ppqPerSample;
    const auto loopPpq = clampTo (1.0, 128.0, std::round (rawLoopPpq));
    const auto grid = captureGridFor (loopPpq);
    int channels = 0;
    for (int channel = 1; channel <= 16; ++channel)
        channels += channelIsPresent (notes, channel) ? 1 : 0;

    const auto layerNumber = std::count_if (performance.clips.begin(), performance.clips.end(),
                                             [] (const perf::Clip& clip) { return clip.looperLayer; }) + 1;
    const auto layerName = "Loop layer " + std::to_string ((int) layerNumber);
    auto pattern = perf::Pattern::create (layerName);
    for (int channel = 1; channel <= 16; ++channel)
    {
        if (! channelIsPresent (notes, channel))
            continue;
        auto lane = makeCaptureLane (channel, grid, performance.focusedPartId, channels > 1);
        for (const auto& note : notes)
            if (note.channel == channel)
                placeCapturedNote (lane, note, startSample, ppqPerSample, 0.0, loopPpq);
        pattern.lanes.push_back (std::move (lane));
    }

    perf::Clip clip;
    clip.clipId = cb::uuid();
    clip.patternId = pattern.patternId;
    clip.name = layerName;
    clip.launchQuantize = perf::Quantize::immediate;
    clip.loop = true;
    clip.looperLayer = true;

    if (performance.clips.size() >= static_cast<std::size_t> ((std::numeric_limits<int>::max)()))
    {
        emitError ("Too many clips to launch another clip.");
        return;
    }
    const auto newClipIndex = static_cast<int> (performance.clips.size());
    performance.patterns.push_back (std::move (pattern));
    performance.clips.push_back (std::move (clip));
    recompilePerformance();
    engine.launchClip (newClipIndex, perf::Quantize::immediate);
    savePerformance();
    emitState();
}

void InstrumentHostService::cancelMidiLoop()
{
    if (! midiLoopRecording)
        return;

    midiLoopRecording = false;
    midiLoopOverdub = false;
    midiLoopTargetClipId = {};
    midiLoopStartSample = 0;
    midiLoopStartPhasePpq = 0.0;
    emitState();
}

void InstrumentHostService::erasePerformanceClip (Performance& performance, int index)
{
    const auto clipId = performance.clips[(std::size_t) index].clipId;
    rack->getEngine().stopClip (index, perf::Quantize::immediate);
    for (auto& scene : performance.scenes)
        txt::removeString (scene.clipIds, clipId);
    fillPedalStates.erase (clipId);
    performance.clips.erase (performance.clips.begin() + index);
    for (auto& remaining : performance.clips)
        if (remaining.followClipId == clipId)
        {
            remaining.followClipId.clear();
            if (remaining.followAction == "clip")
            {
                remaining.followAction = "none";
                remaining.followAfterLoops = 0;
            }
        }
}

void InstrumentHostService::removeMidiLoop (const std::string& clipId)
{
    auto& performance = const_cast<Performance&> (rack->getPerformance());
    const auto clipIndex = performance.indexOfClip (clipId);
    const auto* clip = performance.findClip (clipId);
    if (clipIndex < 0 || clip == nullptr || ! clip->looperLayer)
    {
        emitError ("That clip is not a MIDI looper layer.");
        return;
    }
    if (midiLoopRecording && midiLoopTargetClipId == clipId)
    {
        emitError ("Finish or cancel the overdub before removing its layer.");
        return;
    }
    if (gestureRecording && gestureTargetClipId == clipId)
    {
        emitError ("Finish or cancel the gesture take before removing its layer.");
        return;
    }

    const auto patternId = clip->patternId;
    erasePerformanceClip (performance, clipIndex);

    removeUnusedClipPattern (performance, patternId);

    recompilePerformance();
    savePerformance();
    emitState();
}

const ControlBinding* InstrumentHostService::rangeBinding(const BindingRangeCapture& capture) const
{
    if (! capture.macroId.empty())
    {
        if (const auto* macro = rack->getPerformance().findMacro(capture.macroId))
            for (const auto& target : macro->targets)
                if (target.partId == capture.binding->partId && target.parameterId == capture.binding->parameterId)
                    return &target;
    }
    else if (const auto* page = rack->getPerformance().findPage(capture.pageId))
        if (const auto* slot = page->findSlot(capture.slotId)) return &slot->binding;
    return nullptr;
}

void InstrumentHostService::handleRangeCapture(const std::string& cmd, const cv::Value& payload)
{
    const ScopeGuard publish{[this]{emitState();}};
    if (cmd == "cancelRangeCapture") { rangeCapture = {}; return; }
    if (cmd == "startRangeCapture")
    {
        BindingRangeCapture capture;
        capture.pageId = textOf (prop (payload, "pageId"));
        capture.slotId = textOf (prop (payload, "slotId"));
        capture.macroId = textOf (prop (payload, "macroId"));
        capture.binding->partId = textOf (prop (payload, "targetId"));
        capture.binding->parameterId = textOf (prop (payload, "parameterId"));
        if (const auto* binding = rangeBinding(capture); binding && bindingResolves(*binding))
        {
            *capture.binding = *binding;
            capture.name = slotDisplayName(*binding,true);
            rangeCapture = std::move(capture);
        }
        else emitError("Choose a resolved control to show its range.");
        return;
    }
    const auto* binding = rangeBinding(rangeCapture);
    if (!binding || !bindingResolves(*binding) || binding->partId != rangeCapture.binding->partId
        || binding->parameterId != rangeCapture.binding->parameterId || binding->pluginCeId != rangeCapture.binding->pluginCeId)
    {
        rangeCapture = {};
        emitError("This assignment changed. Select its control again to show a range.");
        return;
    }
    const bool virtualTarget = isVirtualParameterId(binding->parameterId);
    auto* captured = virtualTarget ? nullptr : resolveParameter(binding->partId,binding->parameterId);
    if (!virtualTarget && !captured)
    {
        // The binding resolves by name, but the plug-in holding the parameter is not loaded.
        rangeCapture = {};
        emitError("This assignment's parameter is not available right now.");
        return;
    }
    const auto value = virtualTarget
        ? virtualParameterValue(binding->partId,binding->parameterId)
        : captured->getValue();
    if (cmd == "nextRangeCapture") { rangeCapture.bottom = value; return; }
    if (!rangeCapture.bottom.has_value()) { emitError("Show the bottom of the range first."); return; }
    cv::Object targetOptions;
    targetOptions.set ("rangeMin",std::min(*rangeCapture.bottom,value));
    targetOptions.set ("rangeMax",std::max(*rangeCapture.bottom,value));
    targetOptions.set ("inverted",value < *rangeCapture.bottom);
    if (! rangeCapture.macroId.empty())
    {
        targetOptions.set ("cmd","setMacroTargetOptions");
        targetOptions.set ("macroId",rangeCapture.macroId);
        targetOptions.set ("targetId",binding->partId);
        targetOptions.set ("parameterId",binding->parameterId);
    }
    else
    {
        targetOptions.set ("cmd","setControlSlotOptions");
        targetOptions.set ("pageId",rangeCapture.pageId);
        targetOptions.set ("slotId",rangeCapture.slotId);
    }
    rangeCapture = {};
    handleCommand(cv::Value(targetOptions));
}

void InstrumentHostService::rememberMacroStart(const std::string& targetId)
{
    const auto remember = [&](const std::string& parameter, float value) {
        macroLearnValues.try_emplace({targetId,parameter}, MacroMovement{value,value});
    };
    if (auto it = partParameters.find(targetId); it != partParameters.end())
        if (auto* processor = targetProcessor(targetId))
        {
            const auto parameters = processorParameters (*processor);
            for (const auto& d : it->second.inventory->descriptors)
                if (d.automatable && isPositiveAndBelow(d.index, parameters.size()))
                    remember(d.definitionId, parameters[(std::size_t) d.index]->getValue());
        }
    if (auto* part = rack->getPerformance().findPart(targetId))
    {
        const auto mixer = [&](const std::string& id){remember(id, virtualParameterValue(targetId,id));};
        mixer("@gain"); mixer("@pan");
        if (part->hasMorph()) mixer("@morph");
        for (const auto& ret : rack->getPerformance().returns) mixer("@send:" + ret.returnId);
        for (const auto& slot : part->midiChain)
            if (perf::MidiSlot::hasAmount(slot.type)) mixer("@amount:" + slot.slotId);
    }
    for (const auto& route : rack->getPerformance().modulationRoutes)
        if (route.targetId == targetId)
            if (auto it = macroLearnValues.find({targetId,route.parameterId}); it != macroLearnValues.end())
                it->second = {route.baseValue,route.baseValue};
}

void InstrumentHostService::finishMacroLearn(bool keep, const std::string& name)
{
    macroLearning = false;
    Macro* macro = nullptr;
    for (const auto& address : macroLearnMoved)
    {
        const auto& [target,parameter] = address;
        if (!targetParameterExists(target, parameter)) continue;
        const auto movement = macroLearnValues.at(address);
        if (!keep) { writeTargetBaseValue(target, parameter, movement.start); continue; }
        if (!macro)
        {
            const auto id = rack->addMacro(name.empty() ? "Macro " + std::to_string (rack->getPerformance().macros.size()+1) : name);
            macro = rack->findMutableMacro(id);
            if (!macro) break;
            macro->value = 1;
        }
        ControlBinding binding;
        binding.partId = target;
        binding.pluginCeId = targetClassCeId(target);
        binding.parameterId = parameter;
        binding.rangeMin = std::min(movement.start,movement.last);
        binding.rangeMax = std::max(movement.start,movement.last);
        binding.inverted = movement.last < movement.start;
        macro->targets.push_back (binding);
    }
    if (!macroLearnMoved.empty()) savePerformance();
    macroLearnValues.clear();
    macroLearnMoved.clear();
    macroLearnDirty = false;
}

void InstrumentHostService::touchedPageCommand(const std::string& command,const cv::Value& payload)
{
    if (command == "getTouchedPageCandidates")
    {
        drainParameterEvents();
        std::vector<std::pair<ParameterAddress, PageTouch>> ranked(pageTouches.begin(),pageTouches.end());
        std::sort(ranked.begin(), ranked.end(), [](const auto& a,const auto& b){
            return std::tie(a.second.count,a.second.last) > std::tie(b.second.count,b.second.last);
        });
        cv::Array candidates;
        for (const auto& [address,touch] : ranked)
        {
            const auto& [target,parameter] = address;
            if (!targetParameterExists(target,parameter)) continue;
            ControlBinding binding;
            binding.partId = target;
            binding.pluginCeId = targetClassCeId(target);
            binding.parameterId = parameter;
            cv::Object row;
            row.set ("targetId",target);
            row.set ("parameterId",parameter);
            row.set ("classId",binding.pluginCeId);
            row.set ("label",slotDisplayName(binding,true));
            row.set ("targetName",targetDisplayName(target));
            row.set ("count",touch.count);
            candidates.push_back (cv::Value(row));
        }
        if (options.emit) options.emit("instrumentHostTouchedPage",cv::Value(candidates));
        return;
    }
    const auto selected = prop (payload, "rows");
    const auto name = txt::trim (textOf (prop (payload, "name")));
    if (!selected.isArray() || sizeOf (selected)<1 || sizeOf (selected)>8 || name.empty())
    {
        emitError("Name the page and select one to eight controls.");
        return;
    }
    auto page = ControlPage::create(name);
    page.fromTouches=true;
    std::set<ParameterAddress> used;
    for (int i=0;i<sizeOf (selected);++i)
    {
        auto& binding = page.slots[(std::size_t) i].binding;
        binding.partId = textOf (prop (itemOf (selected, i), "targetId"));
        binding.parameterId = textOf (prop (itemOf (selected, i), "parameterId"));
        binding.pluginCeId = textOf (prop (itemOf (selected, i), "classId"));
        const ParameterAddress address{binding.partId,binding.parameterId};
        if (!pageTouches.contains(address) || !used.insert(address).second || !bindingResolves(binding))
        {
            emitError("A selected control changed or disappeared. Reopen the touched list.");
            return;
        }
    }
    const auto id = page.pageId;
    rack->adoptControlPage(std::move(page));
    cv::Object show;
    show.set ("cmd","showControlPage");
    show.set ("pageId",id);
    handleCommand(cv::Value(show));
    savePerformance();
    emitState();
}

void InstrumentHostService::recordGestureValue (const std::string& targetId,
                                                const std::string& parameterId, float value, bool moved, std::optional<bool> hold)
{
    if (moved && !stageLocked && !isPlayer() && ! targetId.empty() && ! parameterId.empty())
    {
        auto& touch = pageTouches[{targetId,parameterId}];
        if (touch.count == 0 || !approximatelyEqual(touch.value,value))
        {
            touch.value = value;
            ++touch.count;
            touch.last = ++touchSequence;
        }
    }
    if (! hold && macroLearning)
    {
        const ParameterAddress address{targetId,parameterId};
        if (auto it = macroLearnValues.find(address); it != macroLearnValues.end())
        {
            auto learnedValue = value;
            for (const auto& route : rack->getPerformance().modulationRoutes)
                if (route.targetId == targetId && route.parameterId == parameterId)
                {
                    learnedValue = route.baseValue;
                    break;
                }
            if (!approximatelyEqual(it->second.last,learnedValue))
            {
                it->second.last = learnedValue;
                if (approximatelyEqual(it->second.start,learnedValue)) macroLearnMoved.erase(address);
                else macroLearnMoved.insert(address);
                macroLearnDirty = true;
            }
        }
    }
    if (! gestureRecording || targetId.empty() || parameterId.empty()
        || ! targetParameterExists (targetId, parameterId))
        return;

    const auto samplePosition = rack->getEngine().midiHistorySamplePosition();
    if (samplePosition < gestureStartSample)
        return;

    const auto normalized = clampTo (0.0f, 1.0f, value);
    bool held = hold.value_or (false);
    for (auto point = gesturePoints.rbegin(); point != gesturePoints.rend(); ++point)
    {
        if (point->targetId != targetId || point->parameterId != parameterId)
            continue;

        // Several UI/controller values can arrive inside one audio block. Only the last one
        // can own that musical instant; replacing it also keeps a stationary noisy encoder
        // from consuming the bounded take buffer.
        held = hold.value_or (point->held);
        if (point->samplePosition == samplePosition)
        {
            point->value = normalized;
            point->held = held;
            return;
        }
        if (point->held == held && std::abs (point->value - normalized) < 0.001f)
            return;
        break;
    }

    if (gesturePoints.size() >= maxGesturePoints)
    {
        gestureTruncated = true;
        return;
    }

    std::string name;
    if (isVirtualParameterId (parameterId))
    {
        name = virtualParameterName (targetId, parameterId);
    }
    else if (const auto found = partParameters.find (targetId); found != partParameters.end())
    {
        if (const auto* descriptor = found->second.inventory->find (parameterId))
            name = descriptor->name;
    }
    if (name.empty())
        name = parameterId;

    gesturePoints.push_back ({ samplePosition, targetId, parameterId,
                               targetClassCeId (targetId), name, normalized, held });
}

void InstrumentHostService::startGestureRecording (const std::string& clipId, bool replace)
{
    if (gestureRecording)
    {
        emitError ("A gesture take is already recording.");
        return;
    }

    auto& engine = rack->getEngine();
    gestureTargetClipId = clipId;
    gestureReplace = replace && ! clipId.empty();
    gestureStartPhasePpq = 0.0;

    if (! clipId.empty())
    {
        const auto& performance = rack->getPerformance();
        const auto clipIndex = performance.indexOfClip (clipId);
        const auto* clip = performance.findClip (clipId);
        const auto* pattern = clip != nullptr ? performance.findPattern (clip->patternId) : nullptr;
        if (clipIndex < 0 || clip == nullptr || pattern == nullptr
            || (! clip->looperLayer && ! clip->gestureClip))
        {
            gestureTargetClipId = {};
            gestureReplace = false;
            emitError ("Gestures can be added to a MIDI loop or an existing gesture clip.");
            return;
        }

        gestureStartPhasePpq = (double) engine.clipPhase (clipIndex) * pattern->lengthPpq();
        if (! engine.isClipActive (clipIndex))
            engine.launchClip (clipIndex, perf::Quantize::immediate);
    }

    gesturePoints.clear();
    if (gesturePoints.capacity() < maxGesturePoints)
        gesturePoints.reserve (maxGesturePoints);
    gestureTruncated = false;
    gestureStartSample = engine.midiHistorySamplePosition();
    gestureRecording = true;

    if (! engine.getTransport().isPlaying())
        engine.getTransport().start();

    emitState();
}

void InstrumentHostService::finishGestureRecording()
{
    if (! gestureRecording)
    {
        emitError ("No gesture take is recording.");
        return;
    }

    auto& performance = const_cast<Performance&> (rack->getPerformance());
    auto& engine = rack->getEngine();
    const auto targetClipId = gestureTargetClipId;
    const auto replace = gestureReplace;
    const auto startSample = gestureStartSample;
    const auto startPhasePpq = gestureStartPhasePpq;
    const auto endSample = engine.midiHistorySamplePosition();
    const auto sampleRate = std::max (1.0, engine.midiHistorySampleRate());
    auto points = std::move (gesturePoints);

    gestureRecording = false;
    gestureReplace = false;
    gestureTargetClipId = {};
    gestureStartSample = 0;
    gestureStartPhasePpq = 0.0;
    gesturePoints.clear();

    if (endSample <= startSample)
    {
        emitError ("The gesture take was too short to record.");
        emitState();
        return;
    }
    if (points.empty())
    {
        emitError ("No knobs, faders or parameters moved during that gesture take.");
        emitState();
        return;
    }

    const auto tempo = clampTo (20.0, 300.0, engine.getTransport().getTempo());
    const auto ppqPerSample = tempo / (60.0 * sampleRate);

    struct GestureTake
    {
        GesturePoint first;
        std::vector<const GesturePoint*> points;
    };
    std::vector<GestureTake> takes;
    for (const auto& point : points)
    {
        auto found = std::find_if (takes.begin(), takes.end(), [&point] (const auto& take)
        {
            return take.first.targetId == point.targetId
                && take.first.parameterId == point.parameterId;
        });
        if (found == takes.end())
        {
            takes.push_back ({ point, {} });
            found = std::prev (takes.end());
        }
        found->points.push_back (&point);
    }

    const auto writeTake = [startSample, startPhasePpq, ppqPerSample, replace, endSample]
                           (perf::Pattern& pattern, const CaptureGrid& grid,
                            const GestureTake& take)
    {
        perf::Lane* lane = nullptr;
        for (auto& candidate : pattern.lanes)
            if (candidate.type == perf::LaneType::parameter
                && candidate.lockSourceLaneId.empty()
                && candidate.targetId == take.first.targetId
                && candidate.parameterId == take.first.parameterId)
            {
                lane = &candidate;
                break;
            }

        if (lane == nullptr)
        {
            perf::Lane added;
            added.laneId = cb::uuid();
            added.type = perf::LaneType::parameter;
            added.name = take.first.name;
            added.targetId = take.first.targetId;
            added.parameterId = take.first.parameterId;
            added.targetCeId = take.first.targetCeId;
            added.stepCount = grid.stepCount;
            added.stepsPerBeat = grid.stepsPerBeat;
            added.glide = true;
            added.resizeSteps();
            pattern.lanes.push_back (std::move (added));
            lane = &pattern.lanes.back();
        }
        else
        {
            lane->glide = true;
            if (replace)
                for (auto& step : lane->steps)
                    step = {};
        }

        const auto laneLengthPpq = std::max (1.0 / 16.0, lane->lengthPpq());
        for (size_t i = 0; i < take.points.size(); ++i)
        {
            const auto* point = take.points[i];
            auto eventPpq = startPhasePpq
                          + (double) (point->samplePosition - startSample) * ppqPerSample;
            if (point->held && ! replace)
            {
                const auto until = i + 1 < take.points.size() ? take.points[i + 1]->samplePosition : endSample;
                const auto endPpq = startPhasePpq + (double) (until - startSample) * ppqPerSample;
                fillHeldSteps (eventPpq * lane->stepsPerBeat, endPpq * lane->stepsPerBeat,
                               lane->stepCount, [&] (int index)
                {
                    auto& heldStep = lane->steps[index];
                    heldStep.active = true;
                    heldStep.value = point->value;
                    heldStep.microtiming = 0;
                    heldStep.probability = 100;
                });
            }
            eventPpq = std::fmod (eventPpq, laneLengthPpq);
            if (eventPpq < 0.0)
                eventPpq += laneLengthPpq;

            const auto exactStep = eventPpq * (double) lane->stepsPerBeat;
            const auto roundedStep = (int) std::llround (exactStep);
            const auto stepIndex = ((roundedStep % lane->stepCount) + lane->stepCount)
                                   % lane->stepCount;
            auto& step = lane->steps[stepIndex];
            step.active = true;
            step.value = point->value;
            step.microtiming = clampTo (-0.5f, 0.5f,
                                              (float) (exactStep - roundedStep));
            step.probability = 100;
        }
    };

    if (! targetClipId.empty())
    {
        auto* clip = performance.findClip (targetClipId);
        auto* pattern = clip != nullptr ? performance.findPattern (clip->patternId) : nullptr;
        if (clip == nullptr || pattern == nullptr
            || (! clip->looperLayer && ! clip->gestureClip))
        {
            emitError ("The target loop disappeared before the gesture take finished.");
            emitState();
            return;
        }

        // Copy the grid of the lane that already defines the pattern's full length. This
        // keeps odd meters and polymeters exact; adding automation must never lengthen a
        // MIDI loop by rounding its denominator to a different grid.
        auto grid = captureGridFor (pattern->lengthPpq());
        double longest = -1.0;
        for (const auto& lane : pattern->lanes)
            if (lane.lengthPpq() > longest)
            {
                longest = lane.lengthPpq();
                grid = { lane.stepCount, lane.stepsPerBeat };
            }

        for (const auto& take : takes)
            writeTake (*pattern, grid, take);

        ++clip->gesturePasses;
        lastGestureClipId = clip->clipId;
        recompilePerformance();
        savePerformance();
        emitState();
        return;
    }

    // A new gesture performance is a loop in its own right. Like the MIDI looper, the
    // button release rounds the outer length to beats; every movement keeps its sub-step
    // timing and the lane glides between the captured points.
    const auto rawLengthPpq = (double) (endSample - startSample) * ppqPerSample;
    const auto loopPpq = clampTo (1.0, 128.0, std::round (rawLengthPpq));
    const auto grid = captureGridFor (loopPpq);
    const auto gestureNumber = std::count_if (performance.clips.begin(), performance.clips.end(),
                                               [] (const perf::Clip& clip)
                                               { return clip.gestureClip; }) + 1;
    const auto name = "Gesture " + std::to_string ((int) gestureNumber);
    auto pattern = perf::Pattern::create (name);
    for (const auto& take : takes)
        writeTake (pattern, grid, take);

    perf::Clip clip;
    clip.clipId = cb::uuid();
    clip.patternId = pattern.patternId;
    clip.name = name;
    clip.launchQuantize = perf::Quantize::immediate;
    clip.loop = true;
    clip.gestureClip = true;
    clip.gesturePasses = 1;

    if (performance.clips.size() >= static_cast<std::size_t> ((std::numeric_limits<int>::max)()))
    {
        emitError ("Too many clips to launch another clip.");
        return;
    }
    const auto newClipIndex = static_cast<int> (performance.clips.size());
    lastGestureClipId = clip.clipId;
    performance.patterns.push_back (std::move (pattern));
    performance.clips.push_back (std::move (clip));
    recompilePerformance();
    engine.launchClip (newClipIndex, perf::Quantize::immediate);
    savePerformance();
    emitState();
}

void InstrumentHostService::cancelGestureRecording()
{
    if (! gestureRecording)
        return;

    gestureRecording = false;
    gestureReplace = false;
    gestureTruncated = false;
    gestureTargetClipId = {};
    gestureStartSample = 0;
    gestureStartPhasePpq = 0.0;
    gesturePoints.clear();
    emitState();
}


} // namespace conspire::host
