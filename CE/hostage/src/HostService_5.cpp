// HostService_5.cpp — InstrumentHostService, part 5 of 8 (CE/hostage/PORTING.md, "The ranges"):
// the old InstrumentHostService.cpp lines 13057–17534. OSC outputs, backing files, link and
// clock, hardware ports, pages, discovery, reads, writes and panels, microtuning, stopAudio, host
// project, runtime, edit history, placement, swaps and page copies, chain parameters, virtual
// parameters, modulation routes, MIDI LFOs, envelopes, MSEGs, random modulators, mapped bindings,
// ensureLibrary, state folders, substitutions, analysis, audition, morph, recording selection,
// surface browse.

#include "HostCount.h"
#include "HostServiceAll.h"
#include "MidiClockSender.h"

#include <cassert>
#include <cmath>
#include <numbers>

namespace conspire::host
{

namespace
{
    // Ported: the old var's setProperty, removeProperty on a value that may not be an object yet
    // (the old object type's methods).
    void setProp (cv::Object& object, std::string_view key, cv::Value value) { object.set (std::string (key), std::move (value)); }
    void setProp (cv::Value& value, std::string_view key, cv::Value item)
    {
        if (! value.isObject()) value = cv::Object();
        value.asObject().set (std::string (key), std::move (item));
    }
    void setProp (cv::Object* object, std::string_view key, cv::Value value) { if (object != nullptr) setProp (*object, key, std::move (value)); }
    // A string list went into a var as an array of strings.
    void setProp (cv::Object& object, std::string_view key, const StringList& items) { setProp (object, key, list (items)); }
    void setProp (cv::Value& value, std::string_view key, const StringList& items) { setProp (value, key, list (items)); }
    void setProp (cv::Object* object, std::string_view key, const StringList& items) { setProp (object, key, list (items)); }
    void removeProp (cv::Object& object, std::string_view key) { object.remove (key); }
    void removeProp (cv::Object* object, std::string_view key) { if (object != nullptr) object->remove (key); }
    void removeProp (cv::Value& value, std::string_view key) { if (auto* o = objectOf (value)) o->remove (key); }

    /** Ported from CE/src/SharedJsonFile.h: reads, mutates and atomically replaces one shared JSON
        object under process-wide locks. Missing files start as an empty object; malformed files
        are refused and left untouched. The lock's name hashes the path with FNV-1a now. */
    bool updateSharedJsonObject (const fs::path& file, const std::function<void (cv::Object&)>& mutation)
    {
        static std::mutex inProcessMutex;
        const std::scoped_lock inProcessGuard (inProcessMutex);

        auto path = pathText (file);
       #if defined (_WIN32)
        path = txt::toLowerCase (path);
       #endif
        std::uint64_t hash = 14695981039346656037ull;
        for (const auto c : path) { hash ^= static_cast<std::uint8_t> (c); hash *= 1099511628211ull; }
        cb::ProcessLock lock ("CONspireJson-" + txt::toHexString (static_cast<long long> (hash)));
        if (! lock.enter (1000))
            return false;

        cv::Value root;
        if (fileExists (file))
        {
            const auto text = loadFileAsString (file);
            if (text.empty()) return false;
            try { root = cv::parse (text); }
            catch (const std::exception&) { return false; }
            if (! root.isObject()) return false;
        }
        else
        {
            root = cv::Object();
        }

        mutation (root.asObject());
        return writeTextAtomically (file, toJson (root));
    }

    /** The rack's hardware sinks take its event list; HoSTage's MIDI outputs take cm's buffer. */
    cm::MidiBuffer toMidiBuffer (const cr::MidiEvents& events)
    {
        cm::MidiBuffer out;
        for (const auto event : events)
            out.addEvent (cm::MidiMessage (event.data, (std::size_t) event.size), event.time);
        return out;
    }
    perf::MidiBuffer toRackEvents (const cm::MidiBuffer& buffer)
    {
        perf::MidiBuffer out;
        for (const auto& event : buffer)
            out.addEvent (event.message.getRawData(), event.message.getRawDataSize(), event.samplePosition);
        return out;
    }
    cr::MidiSend::Sink toRackSink (MidiSink sink)
    {
        if (! sink) return {};
        return [sink = std::move (sink)] (const cr::MidiEvents& events) { sink (toMidiBuffer (events)); };
    }

    /** The old file's copy, delete and folder making, as the standard library has them. */
    bool copyFileTo (const fs::path& from, const fs::path& to)
    {
        std::error_code error;
        return fs::copy_file (from, to, fs::copy_options::overwrite_existing, error) && ! error;
    }
    bool deleteFile (const fs::path& file)
    {
        std::error_code error;
        fs::remove (file, error);
        return ! error;
    }
    bool createDirectory (const fs::path& folder)
    {
        std::error_code error;
        fs::create_directories (folder, error);
        return folderExists (folder);
    }
    using MidiBackingRoutes = std::map<std::string, std::unique_ptr<perf::MidiBackingRegion>>;

    /** Was the old rack's selectBackingFiles (regions, midi): the audio regions go to the rack's
        backing player; each part's MIDI region to that part's own MIDI stage (the rack's port
        leaves MIDI backing to the part stage). Returns the error, or empty. */
    std::string selectBackingFiles (InstrumentRackHost& rack, const std::vector<InstrumentRackHost::BackingFileRegion>& regions,
                                    MidiBackingRoutes midi = {})
    {
        const auto result = rack.selectBackingFiles (regions);
        for (const auto& part : rack.getPerformance().parts)
            if (auto* stage = dynamic_cast<perf::PartStage*> (rack.partMidiStage (part.partId)))
            {
                const auto found = midi.find (part.partId);
                stage->backing.select (result.empty() && found != midi.end() ? std::move (found->second) : nullptr);
            }
        return result;
    }

    /** Bytes as the old framework's toHexString (data, size, 1) wrote them: lower-case pairs,
        one space between. */
    std::string hexBytes (const std::uint8_t* data, int size)
    {
        static const char digits[] = "0123456789abcdef";
        std::string out;
        for (int i = 0; i < size; ++i)
        {
            if (i > 0) out += ' ';
            out += digits[data[i] >> 4];
            out += digits[data[i] & 15];
        }
        return out;
    }

    /** A processor's parameters (the old processor's getParameters): those of one that has any. */
    std::vector<cr::Parameter*> parametersOf (cr::Processor* processor)
    {
        if (auto* owner = dynamic_cast<cr::ParameterOwner*> (processor)) return owner->getParameters();
        return {};
    }
    std::vector<cr::Parameter*> parametersOf (cr::Processor& processor) { return parametersOf (&processor); }

    std::uint64_t fnv1a64 (std::string_view text)
    {
        std::uint64_t hash = 14695981039346656037ull;
        for (const auto c : text) { hash ^= static_cast<std::uint8_t> (c); hash *= 1099511628211ull; }
        return hash;
    }

    /** The files under `folder`, at any depth, whose extension is `extension` (no dot; any
        case), sorted by path (the old findChildFiles (findFiles, true, "*.ext") and sort). */
    std::vector<fs::path> findFilesRecursively (const fs::path& folder, const std::string& extension)
    {
        std::vector<fs::path> files;
        std::error_code error;
        for (fs::recursive_directory_iterator it (folder, fs::directory_options::skip_permission_denied, error), end;
             ! error && it != end; it.increment (error))
            if (it->is_regular_file (error) && txt::equalsIgnoreCase (cb::lowerExtension (it->path()), extension))
                files.push_back (it->path());
        std::sort (files.begin(), files.end());
        return files;
    }

    /** The old processor's program list, which the rack's processor does not have: the live
        worker's proxy keeps it; anything else has none. */
    int programCount (cr::Processor& processor)
    {
        if (auto* proxy = dynamic_cast<IsolatedPluginProxy*> (&processor)) return proxy->getNumPrograms();
        return 0;
    }
    void selectProgram (cr::Processor& processor, int index)
    {
        if (auto* proxy = dynamic_cast<IsolatedPluginProxy*> (&processor)) proxy->setCurrentProgram (index);
    }

    /** What the auditioner drives (AuditionTarget), over a rack processor: ported, the old
        processor was both. */
    class ProcessorAuditionTarget final : public AuditionTarget
    {
    public:
        explicit ProcessorAuditionTarget (cr::Processor& processorToDrive) : processor (processorToDrive) {}

        void setNonRealtime (bool nonRealtime) override
        {
            if (auto* proxy = dynamic_cast<IsolatedPluginProxy*> (&processor)) proxy->setNonRealtime (nonRealtime);
        }
        void prepareToPlay (double sampleRate, int blockSize) override { processor.prepare (sampleRate, blockSize); }
        int getLatencySamples() const override { return processor.latency(); }
        int getTotalNumOutputChannels() const override { return processor.outputChannels(); }
        int getTotalNumInputChannels() const override { return processor.inputChannels(); }
        void processBlock (float* const* channels, int numChannels, int numSamples,
                           const std::vector<ProbeEvent>& midi) override
        {
            events.clear();
            for (const auto& event : midi)
                events.addEvent (event.message.getRawData(), event.message.getRawDataSize(), event.sample);
            cr::AudioBlock block (channels, numChannels, numSamples);
            processor.process (block, events);
        }
        void releaseResources() override { processor.release(); }
        int getNumPrograms() override { return programCount (processor); }
        void setCurrentProgram (int index) override { selectProgram (processor, index); }
        void setStateInformation (const void* data, int sizeInBytes) override
        {
            processor.setState (static_cast<const std::uint8_t*> (data), (std::size_t) std::max (0, sizeInBytes));
        }

        cr::Processor& processor;

    private:
        perf::MidiBuffer events;
    };

    std::int64_t fileSize (const fs::path& file)
    {
        std::error_code error;
        const auto size = fs::file_size (file, error);
        return error ? 0 : (std::int64_t) size;
    }
}

cv::Value InstrumentHostService::oscOutputs() const
{
    if (options.dataDirectory == fs::path()) return {};
    return fromJson (loadFileAsString (options.dataDirectory / "show-osc-outputs.json"));
}

void InstrumentHostService::configureOscOutput (const cv::Value& fields)
{
    const auto name = txt::trim (textOf (prop (fields, "name")));
    if (name.empty() || name.length() > 80 || options.dataDirectory == fs::path())
    { emitError ("Give this OSC output a name on this computer."); return; }
    const bool remove = boolOf (propOr (fields, "remove", false));
    const auto host = txt::trim (textOf (prop (fields, "host")));
    const auto portValue = prop (fields, "port");
    const double port = doubleOf (portValue);
    if (! remove && (host.empty() || host.length() > 253 || ! txt::containsOnly (host, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-") || (! portValue.isInt() && ! portValue.isInt() && ! portValue.isDouble()) || ! std::isfinite (port)
        || port < 1 || port > 65535 || port != std::floor (port)))
    { emitError ("Enter an IPv4 address or hostname and a UDP port from 1 to 65535."); return; }

    const int request = ++nextOscEdit;
    oscEdits[name] = request;
    const auto save = [this, token = alive, name, host, port, remove, request] (bool allowed)
    {
        if (! token->load()) return;
        const auto pending = oscEdits.find (name);
        if (pending == oscEdits.end() || pending->second != request) return;
        oscEdits.erase (pending);
        // Refused: the page still gets its list back, so an edit it is showing does not hang.
        if (! allowed || stageLocked) { emitAudioDevices(); return; }
        const bool ok = updateSharedJsonObject (options.dataDirectory / ("show-osc-outputs.json"),
            [&] (cv::Object& outputs)
            {
                if (remove) { removeProp (outputs, name); return; }
                cv::Object endpoint;
                setProp (endpoint, "host", host);
                setProp (endpoint, "port", (int) port);
                setProp (outputs, name, cv::Value (endpoint));
            });
        if (! ok) emitError ("Could not save OSC output mappings.");
        emitAudioDevices();
    };
    if (remove) { save (true); return; }
    if (options.askCueNetwork)
        options.askCueNetwork ("Allow cues sent to " + name + " to use " + host + ":" + std::to_string ((int) port)
            + " on this computer?", save);
    else
    {
        // Nobody to ask: the output is not saved, and that is said rather than left unanswered.
        emitError ("This program cannot ask to send cues over the network, so the OSC output was not saved.");
        save (false);
    }
}

fs::path InstrumentHostService::backingFile (const std::string& asset) const
{
    if (options.dataDirectory != fs::path())
    {
        const auto local = options.dataDirectory / ("Backing files") / (asset);
        if (fileExists (local)) return local;
    }
    if (options.builtInShowsDirectory != fs::path())
        return options.builtInShowsDirectory / ("Backing files") / (asset);
    return {};
}

cb::Result InstrumentHostService::collectBackingFiles (const cv::Value& document, std::vector<fs::path>& files) const
{
    StringList assets;
    if (! show::backingAssets (document, assets)) return cb::Result::fail ("Invalid backing file reference.");
    for (const auto& asset : assets)
    {
        auto file = backingFile (asset);
        if (! fileExists (file)) return cb::Result::fail ("Missing backing file: " + asset);
        if (std::find (files.begin(), files.end(), file) == files.end()) files.push_back (file);
    }
    return cb::Result::ok();
}

void InstrumentHostService::selectSongBacking (const std::vector<perf::BackingStem>& stems)
{
    std::vector<InstrumentRackHost::BackingFileRegion> regions;
    MidiBackingRoutes routes;
    for (const auto& stem : stems)
    {
        const auto file = backingFile (stem.asset);
        if (! fileExists (file))
        {
            selectBackingFiles (*rack, {});
            emitError ("Missing backing file: " + stem.name);
            return;
        }
        if (stem.isMidi())
        {
            perf::MidiBackingFile midi;
            const auto result = midi.read (file);
            const auto end = stem.endSeconds > 0 ? std::min (stem.endSeconds, midi.duration) : midi.duration;
            if (result.failed() || stem.trackParts.size() != midi.names.size() || end <= stem.startSeconds)
            {
                selectBackingFiles (*rack, {});
                emitError (result.failed() ? result.getErrorMessage() : "Check the MIDI file tracks and trim times.");
                return;
            }
            for (int i = 0; i < (int) midi.names.size(); ++i)
            {
                const auto& partId = stem.trackParts[(size_t) i];
                if (partId.empty() || midi.names[(size_t) i].empty()) continue;
                if (! rack->getPerformance().findPart (partId))
                { emitError ("Choose a rack part for MIDI track " + midi.names[(size_t) i] + "."); continue; }
                auto& route = routes[partId];
                if (! route) route = std::make_unique<perf::MidiBackingRegion>();
                route->seconds = end - stem.startSeconds;
                route->loop = stem.loop;
                route->appendTrack (*midi.midi.getTrack (i), stem.startSeconds, end);
            }
            for (auto& entry : routes)
                std::stable_sort (entry.second->events.begin(), entry.second->events.end(),
                    [] (const auto& a, const auto& b) { return a.getTimeStamp() < b.getTimeStamp(); });
            continue;
        }
        regions.push_back ({ pathText (file),
                             stem.startSeconds, stem.endSeconds, stem.loop });
    }
    const auto result = selectBackingFiles (*rack, regions, std::move (routes));
    if (! result.empty()) emitError (result);
}

void InstrumentHostService::importBackingFile (const std::string& songId)
{
    if (! options.pickDocumentFile || options.dataDirectory == fs::path())
    { emitError ("Open HoSTage on this computer to choose a backing file."); return; }
    auto directory = options.dataDirectory / ("Backing files");
    options.pickDocumentFile (false, "Choose an audio or MIDI backing file", "*.wav;*.aif;*.aiff;*.mid;*.midi", {},
        [this, token = alive, songId, directory] (const std::string& path)
        {
            if (! token->load() || path.empty() || stageLocked) return;
            const fs::path file (path);
            if (! backingImports) backingImports = std::make_unique<JobThread>();
            backingImports->addJob ([this, token, songId, directory, file]
            {
                // ported: the old framework's format readers; ours read WAV and AIFF (AudioFile.h).
                const auto reader = audiofile::readInfo (file);
                const auto dest = directory / (cb::uuidHex() + txt::toLowerCase (pathText (file.extension())));
                perf::MidiBackingFile midi;
                const auto extension = cb::lowerExtension (file);
                const auto valid = (extension == "mid" || extension == "midi") ? midi.read (file).wasOk() : reader && reader->frames > 0;
                const bool copied = valid && createDirectory (directory)
                                 && copyFileTo (file, dest);
                post ([this, token, songId, dest, copied, names = midi.names, name = pathText (file.filename())]
                {
                    if (token->load() && ! stageLocked && ! isPlayer())
                    {
                        if (! copied) emitError ("Could not import " + name + " as a backing file. Choose a WAV, AIFF or MIDI file.");
                        else for (const auto& item : rack->getPerformance().setlist.items)
                        {
                            if (item.itemId != songId) continue;
                            if (! names.empty() && std::any_of (item.backing.begin(), item.backing.end(), [] (const auto& stem) { return stem.isMidi(); }))
                            { emitError ("Remove the current MIDI backing file before adding another."); break; }
                            if (item.backing.size() >= 64) { emitError ("This song already has 64 backing files."); break; }
                            auto stems = item.backing;
                            perf::BackingStem imported;
                            imported.asset = pathText (dest.filename());
                            imported.name = name;
                            imported.trackNames = names;
                            for (size_t i = 0; i < names.size(); ++i) imported.trackParts.push_back ({});
                            stems.push_back (std::move (imported));
                            cv::Object edit;
                            setProp (edit, "cmd", "setSetlistItem");
                            setProp (edit, "itemId", songId);
                            setProp (edit, "backing", perf::backingStemsToVar (stems));
                            handleCommand (cv::Value (edit));
                            return;
                        }
                    }
                    deleteFile (dest);
                });
            });
        });
}

void InstrumentHostService::sendShowOscCues (const std::vector<perf::ShowOscCue>& cues)
{
    if (cues.empty() || restoringEditHistory || spareMuted->load()) return;
    const auto outputs = oscOutputs();
    std::vector<std::string> unavailable;
    for (const auto& cue : cues)
    {
        const auto endpoint = prop (outputs, cue.destination);
        if (! showOsc.sendToConfiguredOutput (textOf (prop (endpoint, "host")), intOf (prop (endpoint, "port")), cue.packet))
            txt::addIfNotAlreadyThere (unavailable, cue.destination);
    }
    if (! unavailable.empty()) emitError ("Map OSC output in Audio & MIDI: " + txt::join (unavailable, ", "));
}

void InstrumentHostService::setLinkEnabled (bool enabled)
{
    auto& transport = rack->getEngine().getTransport();
    if (! enabled)
    {
        ++linkRequest;
        linkConsentPending = false;
        transport.setLinkSession ({});
        emitState();
        return;
    }
    if (transport.linkPeers() >= 0 || linkConsentPending) return;
    if (! options.joinLink || transport.isExternalClockEnabled() || transport.isHostSyncEnabled())
    {
        emitError ("Tempo sync needs the standalone internal transport.");
        return;
    }
    const auto grant = options.dataDirectory / ("link-network-permission");
    const auto request = ++linkRequest;
    const auto join = [this, token = alive, request, grant] (bool allowed)
    {
        if (! token->load() || request != linkRequest) return;
        linkConsentPending = false;
        auto& clock = rack->getEngine().getTransport();
        if (allowed && ! stageLocked && ! clock.isExternalClockEnabled() && ! clock.isHostSyncEnabled())
        {
            if (options.dataDirectory != fs::path() && loadFileAsString (grant) != "allow"
                && ! writeTextAtomically (grant, "allow"))
                emitError ("Could not remember the Link permission on this computer.");
            try { clock.setLinkSession (options.joinLink (clock.getTempo())); }
            catch (const std::exception& e) { emitError ("Could not start tempo sync: " + std::string (e.what())); }
        }
        emitState();
    };
    if (options.dataDirectory != fs::path() && loadFileAsString (grant) == "allow") join (true);
    else if (options.askLinkNetwork)
    {
        linkConsentPending = true;
        options.askLinkNetwork (join);
    }
    else emitError ("Tempo sync needs your permission on this computer first.");
}

bool InstrumentHostService::openClockOutput (const std::string& id)
{
    if(spareMuted->load() && ! id.empty()) return false;
    if (id == activeClockOutputId) return true;
    // ported: the clock's sink is the rack's (RackHost::ClockSink, over its event list).
    InstrumentRackHost::ClockSink sink;
    std::shared_ptr<MidiClockSender> next;
    if (! id.empty())
    {
        MidiClockSender::Send sendMessage;
        if (! listMidiOutputsNow().contains (id)) return false;
        if (options.openMidiOutput)
        {
            std::string error;
            auto destination = options.openMidiOutput (id, error);
            if (! destination) return false;
            sendMessage = [send = std::move (destination)] (const std::uint8_t* bytes, std::size_t size)
            {
                cm::MidiBuffer one;
                one.addEvent (cm::MidiMessage (bytes, size), 0);
                send (one);
            };
        }
        else
        {
            auto output = sharedMidiPort (id);
            if (! output) return false;
            sendMessage = [output] (const std::uint8_t* bytes, std::size_t size)
            {
                output->send (std::span<const std::uint8_t> (bytes, size));
            };
        }
        // ported: the old output had a background thread that sent a block's messages at their
        // times. So has ours: the audio thread only queues them (MidiClockSender.h).
        next = std::make_shared<MidiClockSender> (std::move (sendMessage));
        sink = [next] (const cr::MidiEvents& messages, double rate, int samples) { next->push (messages, rate, samples); };
    }
    rack->setClockOutput (std::move (sink));
    // The rack only keeps the sink; the hook that sends the clock has to be told it changed.
    if (engineHook) engineHook->sendClockTo (*rack);
    // The audio thread has let go of the old sender by now (the hook stops its clock, which
    // queues a Stop, before it takes the new sink). End its thread, Stop sent, before the
    // sender and the port it holds can go.
    if (clockSender) clockSender->finish();
    clockSender = std::move (next);
    activeClockOutputId = id;
    return true;
}

void InstrumentHostService::refreshClockOutput()
{
    clockPortListener.reset();
    if (clockOutputId.empty()) { openClockOutput ({}); return; }
    const auto reconnect = [this]
    {
        if (listMidiOutputsNow().contains (clockOutputId)) openClockOutput (clockOutputId);
        else
        {
            openMidiPorts.erase (clockOutputId);
            openClockOutput ({});
        }
    };
    reconnect();
    // While this token is held, midiDevices()'s outputsChanged runs this again.
    clockPortListener = std::make_shared<int> (0);
    midiDevices();
}

void InstrumentHostService::refreshHardwarePorts (bool refreshClock)
{
    if (refreshClock) refreshClockOutput();
    for (const auto& part : rack->getPerformance().parts)
        if (part.hardware) openHardwareMidi (part.partId, true);
        else openPluginMidi (part.partId);
}

HardwarePageProfile* InstrumentHostService::pageProfile (const std::string& partId) const
{
    const auto* part = rack->getPerformance().findPart (partId);
    if (!part || !part->hardware || part->panelProfileDocument.empty()) return nullptr;
    auto& profile = hardwareProfiles[partId];
    if (!profile || profile->source != part->panelProfileDocument)
        profile = std::make_unique<HardwarePageProfile> (part->panelProfileDocument);
    return profile.get();
}

const HardwarePageProfile::Control* InstrumentHostService::profileControl (const std::string& partId,
                                                                          const std::string& id) const
{
    if (auto* profile = pageProfile (partId))
        if (const auto found = profile->controls.find (id); found != profile->controls.end()) return &found->second;
    return nullptr;
}

void InstrumentHostService::writeHardwareControl (const std::string& partId, const std::string& id, float value)
{
    const auto* control = profileControl (partId,id);
    auto* part = const_cast<Performance&> (rack->getPerformance()).findPart(partId);
    if (!control || !part) return;
    const auto port = resolvedHardwareOutputs.find(partId);
    if (port == resolvedHardwareOutputs.end()) { emitError ("Map the hardware part's MIDI output first."); return; }
    auto& profile = *hardwareProfiles.at(partId);
    const auto parameter = textOf (prop (control->definition, "id"));
    auto result = profile.engine.compileSetParameter ("rack",parameter,control->semantic(value),true);
    if (!result.ok) { emitError (result.error); return; }
    if (profile.output != port->second || profile.channel != part->midiOutChannel)
    { profile.writes.clear(); profile.lastWrite.clear(); }
    profile.output=port->second;
    profile.channel=part->midiOutChannel;
    if (result.transaction.coalesce)
        std::erase_if (profile.writes,[&] (const auto& entry)
        { return entry.message==0 && entry.transaction.parameterId==parameter; });
    if (profile.writes.size() >= 256) { emitError ("The hardware part's MIDI queue is full."); return; }
    if (!part->profileControlValues.isObject()) part->profileControlValues=cv::Value(cv::Object());
    setProp (part->profileControlValues, id, value);
    profile.writes.push_back({std::move(result.transaction)});
    tickHardwareWrites();
}

void InstrumentHostService::publishLayerNote()
{
    if (!options.emit) return;
    const auto note=rack->lastLayerNote();
    if (note.serial==shownLayerNote) return;
    shownLayerNote=note.serial;
    cv::Value event = cv::Object();
    setProp (event, "note", note.key);
    setProp (event, "velocity", note.velocity);
    setProp (event, "channel", note.channel);
    cv::Value routes = cv::Object();
    const auto& parts=rack->getPerformance().parts;
    for(int i=0;i<std::min((int) parts.size(),cr::LayerRouter::maxParts);++i)
    {
        const auto& part=parts[(size_t)i];
        cv::Value route = cv::Object();
        setProp (route, "velocity", note.velocityByPart[(size_t)i]);
        setProp (route, "percent", note.percentByPart[(size_t)i]);
        setProp (routes, part.partId, route);
    }
    setProp (event, "routes", routes);
    options.emit("instrumentHostLayerNote",event);
}

void InstrumentHostService::setSpareMuted(bool muted)
{
    if(spareMuted->load()==muted) return;
    if(muted)
    {
        rack->setStandbyOutputs(true);
        finishLoopbackProbe(true);
        rack->panicAll();
        // ported: the old graph's callback lock was held here; the rack's hardware send queues
        // each part's release as one block of its own.
        for(const auto& part:rack->getPerformance().parts)
            if(part.hardware)
            {
                const int channel=clampTo(1,16,part.midiOutChannel);
                perf::MidiBuffer release;
                release.addEvent(perf::MidiMessage::controllerEvent(channel,64,0),0);
                release.addEvent(perf::MidiMessage::allNotesOff(channel),0);
                rack->sendHardwareMidi(part.partId,release);
            }
        spareMuted->store(true);
        openClockOutput({});
    }
    else
    {
        spareMuted->store(false);
        refreshClockOutput();
        rack->setStandbyOutputs(false);
    }
}

void InstrumentHostService::applyBandCue(const cv::Value& cue)
{
    if(!cue.isObject()) return;
    const auto finish=[&](const std::string& status){if(bandStatus!=status){bandStatus=status;emitState();}};
    if(!boolOf (prop (cue, "connected"))){finish("Leader offline · holding the current song");return;}
    const auto song=textOf (prop (cue, "song")), songId=textOf (prop (cue, "songId"));
    if(song.empty() && songId.empty()){finish("Waiting for the leader to select a song");return;}
    const auto& set=rack->getPerformance().setlist;
    const int index=BandFollower::match(set.items,songId,song);
    if(index<0){finish((index==-2?"Several local songs match ":"No local song matches ")+song);return;}
    if(index!=set.currentIndex && !goToSetlistItem(index)){finish("Could not recall "+song);return;}
    const auto section=textOf (prop (cue, "section")), sectionId=textOf (prop (cue, "sectionId"));
    if(! sectionId.empty())
    {
        const int target=BandFollower::match(playingArrangement().items,sectionId,section);
        if(target<0){finish("Following "+song+" · local section unavailable: "+section);return;}
        if((!arrangementPlaying || (target!=arrangementCurrentIndex && target!=arrangementQueuedIndex)) && !startArrangementPlayback(target))
        {finish("Could not recall section "+section);return;}
    }
    finish("Following "+song+(sectionId.empty()?std::string():" / "+section));
}

void InstrumentHostService::tickTablet()
{
    applyBandCue(bandFollower->take());
    if (tablet->url().empty()) return;
    for (const auto& gesture : tablet->take())
    {
        const auto action=textOf (prop (gesture, "action"));
        cv::Value command = cv::Object();
        if (action=="macro")
        {
            const auto id=textOf (prop (gesture, "id"));
            const auto& value=prop (gesture, "value");
            if (!rack->getPerformance().findMacro(id) || !(value.isDouble() || value.isInt() || value.isInt())) continue;
            setProp (command, "cmd", "setMacroValue");
            setProp (command, "macroId", id);
            setProp (command, "value", clampTo(0.0,1.0,doubleOf (value)));
        }
        else setProp (command, "cmd", action=="next" ? "setlistNext" : "setlistPrev");
        handleCommand(command);
    }
    const auto now=cb::counterMs();
    if (now < nextTabletSnapshot) return;
    nextTabletSnapshot=now+200;
    const auto cue=surfaceCue();
    const auto& performance=rack->getPerformance();
    cv::Value state = cv::Object();
    auto* fields=objectOf (state);
    const auto& set=performance.setlist;
    if(isPositiveAndBelow(set.currentIndex,set.items.size()))
        setProp (*fields, "songId", set.items[(size_t) set.currentIndex].itemId);
    setProp (*fields, "song", cue.song);
    setProp (*fields, "section", cue.section);
    setProp (*fields, "notes", txt::substring (txt::join (cue.notes, "\n"), 0, 16000));
    setProp (*fields, "next", cue.nextSong);
    setProp (*fields, "tempo", rack->getEngine().getTransport().getTempo());
    setProp (*fields, "previousAvailable", cue.current>0);
    setProp (*fields, "nextAvailable", cue.current+1<cue.songs);
    const auto& arrangement=playingArrangement();
    if (arrangementPlaying && isPositiveAndBelow(arrangementCurrentIndex,arrangement.items.size()))
    {
        const auto& section=arrangement.items[(size_t) arrangementCurrentIndex];
        setProp (*fields, "sectionId", section.itemId);
        setProp (*fields, "section", section.name);
        setProp (*fields, "chart", txt::substring (section.chart, 0, 32000));
    }
    cv::Array macros;
    for (const auto& m : performance.macros)
    {
        cv::Value row = cv::Object();
        setProp (row, "id", m.macroId);
        setProp (row, "name", m.name);
        setProp (row, "value", m.value);
        macros.push_back (row);
    }
    setProp (*fields, "macros", macros);
    tablet->publish(toJson(state));
}

void InstrumentHostService::pollHardwareDiscovery()
{
    if (stageLocked || isPlayer())
    {
        discoveryInputs.clear();
        discovery->reset();
        return;
    }
    const auto now = cb::counterMs();
    if (now < nextDiscoveryPoll) return;
    nextDiscoveryPoll = now + (discovery->waiting() ? 150 : 1200);
    if (!loadedDiscoveryPreferences)
    {
        loadedDiscoveryPreferences = true;
        if (options.dataDirectory != fs::path())
            discovery->ignored = txt::lines (loadFileAsString (options.dataDirectory / "ignored-synths.txt"));
    }
    const auto programFolder = cb::programFolder();
   #if defined (__APPLE__)
    // Contents/Resources: only code may lie beside the program in a signed Mac app.
    const auto hardwareCatalog = programFolder.parent_path() / "Resources" / "Hardware instruments";
   #else
    const auto hardwareCatalog = programFolder / ("Hardware instruments");
   #endif
    if (!folderExists (hardwareCatalog)) return;
    const auto outputs = listMidiOutputsNow();
    // An input that is not enabled is opened to hear the identity reply, kept in discoveryInputs.
    const auto inputs = availableMidiInputs();
    const bool changed = discovery->poll(outputs,inputs,hardwareCatalog,[&](const auto& output,const auto& input)
    {
        const std::string inputId = input;
        if (! isMidiInputDeviceEnabled (inputId) && ! discoveryInputs.contains (inputId))
            if (auto* system = midiDevices())
                for (const auto& port : system->inputs())
                    if (port.handle == inputId)
                    {
                        std::string detail;
                        auto opened = system->openInput (port, [found = &(*discovery), inputId, token = alive] (std::vector<std::uint8_t>&& bytes)
                        {
                            if (! bytes.empty() && token->load()) found->receive (inputId, cm::MidiMessage (std::move (bytes), cb::counterMs() / 1000.0));
                        }, detail);
                        if (opened != nullptr) discoveryInputs[inputId] = std::move (opened);
                        break;
                    }
        std::string error;
        if (auto sink = openMidiOutputNow(output,error))
        {
            const std::uint8_t inquiry[] = {0xf0,0x7e,0x7f,0x06,0x01,0xf7};
            cm::MidiBuffer buffer;
            buffer.addEvent(cm::MidiMessage(inquiry,sizeof(inquiry)),0);
            sink(buffer);
        }
    });
    if (!discovery->waiting()) discoveryInputs.clear();
    if (changed) emitState();
}

void InstrumentHostService::handleHardwareOffer (const cv::Value& payload)
{
    const auto output = textOf (prop (payload, "output"));
    auto found = discovery->offers.find(output);
    if (found == discovery->offers.end()) return;
    const auto offer = found->second;
    const auto action = textOf (prop (payload, "action"));
    if (action == "never")
    {
        auto ignored = discovery->ignored;
        txt::addIfNotAlreadyThere (ignored, offer.profileId);
        if(options.dataDirectory == fs::path() || !writeTextAtomically(options.dataDirectory / ("ignored-synths.txt"),txt::join (ignored, "\n")))
        { emitError("Could not save the hardware discovery preference."); return; }
        discovery->ignored = ignored;
        std::erase_if(discovery->offers,[&](const auto& row){return row.second.profileId==offer.profileId;});
    }
    else if (action == "add")
    {
        if (!listMidiOutputsNow().contains(output)) {emitError("The synth has disconnected."); return;}
        const auto profile = loadFileAsString (offer.profile);
        if (profile.empty()) {emitError("The synth profile is unavailable."); return;}
        const auto id = rack->addPart();
        if (id.empty()) {emitError("The rack has reached its part limit."); return;}
        InstrumentRackHost::HardwareConfig config;
        config.midiOutputId=output; config.midiOutputName=offer.name; config.midiOutChannel=offer.channel;
        config.deviceProfileId=offer.profileId;
        if (!rack->setHardwareConfig(id,config)) {rack->removePart(id); emitError("Could not add the hardware part."); return;}
        auto* part = const_cast<Performance&>(rack->getPerformance()).findPart(id);
        part->panelProfileDocument=profile;
        part->panelProfileName=offer.model;
        part->panelDocument=loadFileAsString (offer.panel);
        if (! part->panelDocument.empty()) part->panelName=offer.model;
        openHardwareMidi(id);
        savePerformance();
        discovery->offers.erase(output);
    }
    else if (action == "later") discovery->offers.erase(output);
    else return;
    emitState();
}

void InstrumentHostService::clearHardwareRead()
{
    readingProfile.store (false);
    std::scoped_lock lock (profileReadLock);
    readEndpoint.clear();
    readEndpointName.clear();
    readMessages.clear();
    readBytes = 0;
    profileRead = {};
}

void InstrumentHostService::beginHardwareRead (const cv::Value& payload)
{
    const auto id = textOf (prop (payload, "partId"));
    auto* profile = pageProfile (id);
    const auto port = resolvedHardwareOutputs.find (id);
    if (!profile || port == resolvedHardwareOutputs.end())
    { emitError ("Import a device profile and map the part's MIDI output first."); return; }
    const auto input = textOf (prop (payload, "input"));
    const bool inputEnabled = options.midiInputEnabled ? options.midiInputEnabled (input) : isMidiInputDeviceEnabled (input);
    if (input.empty() || ! inputEnabled)
    { emitError ("Choose the synth's enabled MIDI return in Audio & MIDI."); return; }
    const auto dump = textOf (prop (payload, "dump"));
    if (!txt::contains (profile->engine.dumpDefinitionIds(), dump))
    { emitError ("Choose a dump defined by this device profile."); return; }
    auto request = profile->engine.compileDeviceRequest ("rack", dump);
    if (!request.ok || request.expectedResponseKind != "dump" || request.expectedDumpId != dump)
    { emitError ("The profile has no matching read request for this dump."); return; }
    perf::MidiBuffer messages;
    for (const auto& spec : request.transaction.messages)
    {
        if (spec.bytes.size() < 2 || spec.bytes[0] != 0xf0)
        { emitError ("This device request requires a different transport."); return; }
        std::vector<std::uint8_t> bytes;
        for (int b : spec.bytes) bytes.push_back ((std::uint8_t)b);
        messages.addEvent (bytes.data(), (int)bytes.size(), 0);
    }
    if (messages.empty()) { emitError ("The profile returned an empty request."); return; }
    clearHardwareRead();
    profileRead.part = id;
    profileRead.source = profile->source;
    profileRead.channel = rack->getPerformance().findPart(id)->midiOutChannel;
    profileRead.input = input;
    profileRead.output = port->second;
    profileRead.dump = dump;
    profileRead.deadline = cb::counterMs() + clampTo (100,60000,request.timeoutMs);
    profileRead.status = "Waiting for " + dump;
    {
        std::scoped_lock lock (profileReadLock);
        readEndpoint = input;
        if (const auto it = enabledInputNames.find (input); it != enabledInputNames.end())
            readEndpointName = it->second;
        readingProfile.store (true);
    }
    if (!rack->sendHardwareMidi (id, messages))
    { clearHardwareRead(); emitError ("The synth's MIDI output is unavailable."); }
    emitState();
}

void InstrumentHostService::pollHardwareRead()
{
    if (!readingProfile.load()) return;
    auto* part = const_cast<Performance&>(rack->getPerformance()).findPart (profileRead.part);
    auto* profile = pageProfile (profileRead.part);
    const auto port = resolvedHardwareOutputs.find (profileRead.part);
    const auto finish = [&] (const std::string& status)
    {
        auto id = profileRead.part;
        clearHardwareRead();
        profileRead.part = id;
        profileRead.status = status;
        emitState();
    };
    if (!part || !profile || profileRead.source != profile->source || port == resolvedHardwareOutputs.end()
        || port->second != profileRead.output || part->midiOutChannel != profileRead.channel)
    { finish ("Read cancelled because the part or its routing changed."); return; }
    std::vector<cm::MidiMessage> arrived;
    {
        std::scoped_lock lock (profileReadLock);
        readMessages.swap (arrived);
        readBytes = 0;
    }
    for (const auto& message : arrived)
    {
        const auto hex = hexBytes (message.getRawData(), message.getRawDataSize());
        const auto parsed = profile->engine.parseDumpMessage (hex);
        if (!parsed.ok || (parsed.dumpId != profileRead.dump && parsed.collectionId != profileRead.dump)) continue;
        cv::Value values = parsed.values;
        if (!parsed.complete)
        {
            profileRead.bytes += (size_t)message.getRawDataSize();
            if (profileRead.bytes > 1024*1024 || profileRead.fragments.size() >= 128)
            { finish ("The reply exceeded the device read limit."); return; }
            profileRead.fragments.push_back (hex);
            if (parsed.values.isObject())
                for (const auto& [key, value] : parsed.values.asObject()) profileRead.collected.set (key, value);
            const bool ended = parsed.endsWith.empty()
                ? (int) profileRead.fragments.size() >= parsed.expectedMessages
                : parsed.dumpId == parsed.endsWith;
            if (!ended) continue;
            values = cv::Value (profileRead.collected);
        }
        auto updated = part->profileControlValues;
        if (!updated.isObject()) updated = cv::Value (cv::Object());
        int count = 0;
        for (const auto& [id, control] : profile->controls)
        {
            const auto key = textOf (prop (control.definition, "id"));
            if (!hasProp (values, key)) continue;
            if (auto value = control.normalise (prop (values, key)))
            {
                setProp (updated, id, *value);
                ++count;
            }
        }
        if (!count) { finish ("The dump contains no mapped page controls."); return; }
        part->profileControlValues = updated;
        savePerformance();
        finish ("Read " + std::to_string(count) + " hardware controls.");
        return;
    }
    if (cb::counterMs() >= profileRead.deadline)
        finish ("Timed out waiting for a complete matching dump.");
}

void InstrumentHostService::tickHardwareWrites()
{
    const double now = cb::counterMs();
    for (auto it=hardwareProfiles.begin(); it!=hardwareProfiles.end();)
    {
        const auto* part=rack->getPerformance().findPart(it->first);
        if (!part || !part->hardware) { it=hardwareProfiles.erase(it); continue; }
        auto& profile=*it->second;
        ++it;
        if(profile.writes.empty()) continue;
        const auto port=resolvedHardwareOutputs.find(part->partId);
        if(port==resolvedHardwareOutputs.end() || port->second!=profile.output || part->midiOutChannel!=profile.channel)
        { profile.writes.clear(); continue; }
        for (int count=0; count<64 && !profile.writes.empty(); ++count)
        {
            auto& write=profile.writes.front();
            auto& tx=write.transaction;
            if(write.message==0)
                if(auto last=profile.lastWrite.find(tx.parameterId); last!=profile.lastWrite.end())
                    write.due=std::max(write.due,last->second+tx.minIntervalMs);
            if(now<write.due) break;
            if(write.message>=(int) tx.messages.size()) {profile.lastWrite[tx.parameterId]=now; profile.writes.pop_front(); continue;}
            const auto& spec=tx.messages[(size_t) write.message++];
            if (spec.bytes.empty()) continue;
            std::vector<std::uint8_t> bytes;
            for(auto byte:spec.bytes) bytes.push_back((std::uint8_t)byte);
            cm::MidiMessage msg(bytes.data(),bytes.size());
            if(msg.getChannel()>0) msg.setChannel(profile.channel);
            perf::MidiBuffer midi;
            midi.addEvent(msg.getRawData(),msg.getRawDataSize(),0);
            rack->sendHardwareMidi(part->partId,midi);
            write.due=now+spec.delayAfterMs;
        }
    }
}

void InstrumentHostService::importPanelDocument (const std::string& partId, bool profile)
{
    const auto* part = rack->getPerformance().findPart (partId);
    if (!part || !part->hardware) { emitError ("Choose a hardware part first."); return; }
    if (!options.pickDocumentFile) { emitError ("The file chooser is unavailable."); return; }
    const auto epoch = panelEpoch;
    options.pickDocumentFile (false, profile ? "Import device profile" : "Import hardware panel",
        profile ? "*.mo-device.json" : "*.conspire", {},
        [this, token = alive, epoch, partId, profile] (const std::string& path)
        {
            if (!token->load() || path.empty() || epoch != panelEpoch || stageLocked || isPlayer()) return;
            auto* target = const_cast<Performance&> (rack->getPerformance()).findPart (partId);
            if (!target || !target->hardware) return;
            const fs::path file(path);
            if (!fileExists (file) || fileSize (file) > 32 * 1024 * 1024)
            { emitError ("Choose a readable panel or profile up to 32 MB."); return; }
            const auto source = loadFileAsString (file);
            const cv::Value doc = fromJson (source);
            if (!doc.isObject()
                || (profile ? !hasProp (doc, "schemaVersion") || textOf (prop (doc, "id")).empty()
                            : !prop (doc, "controls").isArray()))
            { emitError (profile ? "This file is not a device profile." : "This file is not a CONspire panel."); return; }
            if (openedPanelPart == partId) closeHardwarePanel();
            const auto name = textOf (propOr (doc, "name", pathText (file.stem())));
            if (profile)
            {
                auto compiled = std::make_unique<HardwarePageProfile> (source);
                if (! compiled->error.empty()) { emitError (compiled->error); return; }
                target->panelProfileDocument = source;
                target->panelProfileName = name;
                hardwareProfiles[partId] = std::move(compiled);
            }
            else { target->panelDocument = source; target->panelName = name; }
            savePerformance();
            emitState();
        });
}

void InstrumentHostService::closeHardwarePanel()
{
    panelListening.store (false);
    if (options.panelWindow.close && ! openedPanelPart.empty()) options.panelWindow.close();
    openedPanelPart.clear();
    openedPanelOutput.clear();
    std::scoped_lock lock (panelMidiLock);
    panelInput.clear();
    panelInputName.clear();
    panelMidi.clear();
}

void InstrumentHostService::refreshHardwareInputs()
{
    std::map<std::string, std::string> inputs;
    for (const auto& port : availableMidiInputs()) inputs[port.identifier] = port.name;
    // A dump is one transaction. Never join fragments from different devices.
    if (readingProfile.load() && ! readEndpointName.empty()
        && (! inputs.contains (readEndpoint) || inputs.at (readEndpoint) != readEndpointName))
    {
        clearHardwareRead();
        emitError ("Read cancelled because the MIDI input changed.");
    }
    std::erase_if (enabledInputNames, [&] (const auto& entry)
    {
        if (inputs.contains (entry.first) && inputs.at (entry.first) == entry.second) return false;
        enabledMidiInputs.erase (entry.first);
        return true;
    });
    if (openedPanelOutput.empty()) return;
    std::scoped_lock lock (panelMidiLock);
    const auto next = availableMidiPort (inputs, openedPanelOutput, panelInputName);
    if (next != panelInput)
    {
        panelMidi.clear();
        panelInput = next;
        panelListening.store (! next.empty());
    }
}

void InstrumentHostService::openHardwarePanel (const std::string& partId)
{
    const auto* part = rack->getPerformance().findPart (partId);
    if (!part || !part->hardware || part->panelDocument.empty())
    { emitError ("Import a panel in the hardware part first."); return; }
    if (!options.panelWindow.open) { emitError ("This host has no hardware panel window."); return; }
    closeHardwarePanel();
    openHardwareMidi (partId, true);
    const auto resolved = resolvedHardwareOutputs.find (partId);
    cm::LivePort output, input;
    if (resolved != resolvedHardwareOutputs.end())
    {
        // ported: a port's identifier is its handle now, its name the name the person sees.
        output.handle = resolved->second;
        output.name.displayName = listMidiOutputsNow()[output.handle];
        std::vector<cm::LivePort> inputs;
        if (auto* system = midiDevices()) inputs = system->inputs();
        std::map<std::string, std::string> names;
        for (const auto& port : inputs) names[port.handle] = port.name.displayName;
        const auto match = availableMidiPort (names, output.handle, output.name.displayName);
        for (const auto& port : inputs)
            if (port.handle == match) { input = port; break; }
    }
    const auto id = output.handle;
    const auto generation = ++panelWindowGeneration;
    const auto result = options.panelWindow.open (*part, output, input,
        [this, token = alive, partId, id, generation] (const cm::MidiMessage& message)
        {
            if (!token->load() || id.empty() || openedPanelPart != partId || generation != panelWindowGeneration) return false;
            const auto active = resolvedHardwareOutputs.find (partId);
            if (active == resolvedHardwareOutputs.end() || active->second != id) return false;
            const auto* current = rack->getPerformance().findPart (partId);
            if (!current || !current->hardware) return false;
            auto routed = message;
            if (routed.getChannel() > 0) routed.setChannel (current->midiOutChannel);
            perf::MidiBuffer midi;
            midi.addEvent (routed.getRawData(), routed.getRawDataSize(), 0);
            return rack->sendHardwareMidi (partId, midi);
        });
    if (result.failed()) { emitError (result.getErrorMessage()); return; }
    openedPanelPart = partId;
    openedPanelOutput = id;
    std::scoped_lock lock (panelMidiLock);
    panelInput = input.handle;
    panelInputName = output.name.displayName;
    panelListening.store (! panelInput.empty());
}

void InstrumentHostService::pollHardwarePanel()
{
    if (openedPanelPart.empty()) return;
    const auto* part = rack->getPerformance().findPart (openedPanelPart);
    const auto it = resolvedHardwareOutputs.find (openedPanelPart);
    const auto port = it == resolvedHardwareOutputs.end() ? std::string() : it->second;
    if (!part || !part->hardware || port != openedPanelOutput || (options.panelWindow.visible && !options.panelWindow.visible()))
    { closeHardwarePanel(); return; }
    if (!panelListening.load() || !options.panelWindow.receive) return;
    std::vector<cm::MidiMessage> messages;
    {
        std::scoped_lock lock (panelMidiLock);
        messages.swap (panelMidi);
    }
    for (const auto& message : messages) options.panelWindow.receive (message);
}

namespace
{
std::string resolveOutput (const std::map<std::string, std::string>& outputs, const std::string& id,
                           const std::string& name, std::string& error)
{
    bool ambiguous = false;
    const auto port = availableMidiPort (outputs, id, name, &ambiguous);
    if (port.empty())
        error = ambiguous ? "Several MIDI outputs have this name. Choose the port again." : "MIDI output not found.";
    return port;
}
}

void InstrumentHostService::openHardwareMidi (const std::string& partId, bool refresh)
{
    const auto* part = rack->getPerformance().findPart (partId);
    if (part == nullptr || ! part->hardware || offlineRender)
        return;

    hardwareMidiErrors.erase (partId);
    const auto previousName = part->midiOutputName;
    auto name=part->midiConnection;
    const auto key=midiInterfaceKey();
    if (name.empty() && key!="MIDI only" && ! part->midiOutputId.empty())
    {
        auto base=txt::substring ((! part->midiOutputName.empty()?part->midiOutputName:part->midiOutputId), 0, 80);
        name=base;
        for (int suffix=2;;++suffix)
        {
            auto existing=midiConnections.get(key,name);
            if (!existing || existing->id==part->midiOutputId) break;
            name=base+" ("+std::to_string(suffix)+")";
        }
        auto next=midiConnections;
        next.set(key,name,{part->midiOutputId,part->midiOutputName});
        if (saveMidiConnections(next)) schedulePerformanceSave(); else name.clear();
    }
    if (! name.empty())
    {
        const auto entry=midiConnections.get(key,name);
        // On a new interface try the logical name if exactly one port reports it.
        rack->bindMidiConnection(partId,name,entry ? entry->id : std::string{},entry ? entry->name : name);
        if (entry && entry->id.empty() && entry->name.empty())
            hardwareMidiErrors[partId]="Not mapped: "+name;
    }
    const auto open = resolvedHardwareOutputs.find (partId);
    const bool refreshing = refresh && open != resolvedHardwareOutputs.end();
    const auto disconnect = refreshing ? cr::MidiSend::Handover::forget : cr::MidiSend::Handover::release;
    if (part->midiOutputId.empty() && part->midiOutputName.empty())
    {
        resolvedHardwareOutputs.erase (partId);
        rack->setHardwareMidiSink (partId, {}, disconnect);
        return;
    }

    std::string error;
    const auto resolved = resolveOutput (listMidiOutputsNow(), part->midiOutputId, part->midiOutputName, error);
    const bool sameDevice = refreshing && ! previousName.empty() && previousName == part->midiOutputName;
    if (sameDevice && open->second == resolved) return;
    resolvedHardwareOutputs.erase (partId);
    auto sink = resolved.empty() ? MidiSink{} : openMidiOutputNow (resolved, error);
    if (sink == nullptr)
    {
        rack->setHardwareMidiSink (partId, {}, disconnect);
        hardwareMidiErrors[partId] = (! error.empty() ? error : std::string ("Cannot open MIDI output."))
                                       + (! part->midiOutputName.empty()
                                            ? " (" + part->midiOutputName + ")" : std::string());
        return;
    }

    if (! name.empty() && ! resolved.empty())
    {
        const auto current=midiConnections.get(key,name);
        if (!current || current->id != resolved)
        {
            auto next=midiConnections;
            next.set(key,name,{resolved,part->midiOutputName});
            saveMidiConnections(next);
        }
    }
    resolvedHardwareOutputs[partId] = resolved;
    rack->setHardwareMidiSink (partId, toRackSink (std::move (sink)),
                               sameDevice ? cr::MidiSend::Handover::carry : disconnect);
    if (part->microtuningEnabled && rack->getPerformance().microtuning.enabled)
        sendMicrotuningToPart (partId, false);
}

void InstrumentHostService::openPluginMidi (const std::string& partId, bool reopen)
{
    const auto* part = rack->getPerformance().findPart (partId);
    if (part == nullptr) { forgetPluginMidi (partId); return; }
    if (part->hardware || part->liveInput || offlineRender
        || (part->pluginMidiOutputId.empty() && part->pluginMidiOutputName.empty()))
    {
        rack->setPluginMidiSink (partId, {});
        forgetPluginMidi (partId);
        return;
    }

    // The port the part means. An id alone is not enough: a system can hand a port's id to
    // another device once the first is gone, and this port carries a synth's SysEx. So the saved
    // id counts only while it still has the saved name; otherwise the one port with that name
    // does, and with none or several the part stays disconnected and says why.
    const auto& savedName = part->pluginMidiOutputName;
    std::string error;
    const auto wanted = resolveOutput (listMidiOutputsNow(), part->pluginMidiOutputId, savedName, error);

    // The same port stays open: reopening it would release the notes the plug-in holds. A
    // refresh that finds the port under another id carries them over to it; one that finds the
    // old id gone or someone else's forgets them, so nothing reaches another device.
    auto handover = cr::MidiSend::Handover::release;
    if (const auto open = resolvedPluginOutputs.find (partId); ! reopen && open != resolvedPluginOutputs.end())
    {
        if (open->second == wanted) return;
        handover = wanted.empty() ? cr::MidiSend::Handover::forget : cr::MidiSend::Handover::carry;
    }

    forgetPluginMidi (partId);
    auto sink = wanted.empty() ? MidiSink{} : openMidiOutputNow (wanted, error);
    if (sink == nullptr)
    {
        rack->setPluginMidiSink (partId, {}, handover == cr::MidiSend::Handover::carry ? cr::MidiSend::Handover::forget : handover);
        pluginMidiErrors[partId] = (! error.empty() ? error : std::string ("Cannot open MIDI output."))
                                     + (! savedName.empty() ? " (" + savedName + ")" : std::string());
        return;
    }
    resolvedPluginOutputs[partId] = wanted;
    rack->setPluginMidiSink (partId, toRackSink (std::move (sink)), handover);
}

bool InstrumentHostService::sendMicrotuningToPart (const std::string& partId, bool reportError, const perf::Microtuning* reset)
{
    const auto& performance = rack->getPerformance();
    const auto* part = performance.findPart (partId);
    std::string refusal;

    if (part == nullptr)
        refusal = "Unknown rack part.";
    else if (! reset && (! performance.microtuning.enabled || ! performance.microtuning.hasUsableScale()))
        refusal = "No usable microtuning is enabled.";
    else if (! reset && ! part->microtuningEnabled)
        refusal = "Microtuning is not enabled for that part.";
    else if (part->hardware && part->midiOutputId.empty() && part->midiOutputName.empty())
        refusal = "Choose a MIDI output before sending this tuning.";
    else if (part->hardware && hardwareMidiErrors.find (partId) != hardwareMidiErrors.end())
        refusal = "The part's MIDI output is not available.";
    else if (! part->hardware && ! rack->partHasInstrument (partId))
        refusal = "Load an instrument before sending this tuning.";

    if (refusal.empty())
    {
        perf::MidiBuffer buffer;
        int sampleOffset = 0;
        for (const auto& message : perf::mtsSingleNoteTuningMessages (reset ? *reset : performance.microtuning))
            buffer.addEvent (message, sampleOffset++);

        if (! rack->sendPartMidi (partId, buffer))
            refusal = "The tuning could not be delivered to that part.";
    }

    if (refusal.empty())
    {
        if (! reset)
            deliveredTunings[partId].emplace (part->hardware ? part->midiOutputId + "/" + part->midiOutputName : std::string(),
                                              performance.microtuning.mtsDeviceId, performance.microtuning.mtsProgram);
        microtuningErrors.erase (partId);
        return true;
    }

    if (reset && part) refusal = "12-TET reset for " + (! part->pluginName.empty() ? part->pluginName : partId) + ": " + refusal;
    microtuningErrors[partId] = refusal;
    if (reportError)
        emitError (refusal);
    return false;
}

void InstrumentHostService::sendMicrotuningToEnabledParts()
{
    for (const auto& part : rack->getPerformance().parts)
        if (part.microtuningEnabled)
            sendMicrotuningToPart (part.partId, false);
}

void InstrumentHostService::stopAudio()
{
   #if defined (_WIN32) || defined (__APPLE__)
    midiInputListener.reset();
   #endif
    rack->endTalkback(); talkOwner.clear();
    clockPortListener.reset();
    openClockOutput ({});
    silentClock->stop();
    waitingForInterface=false;
    endLineCheck();
    endInputLearn();
    if (beforeProbe) finishLoopbackProbe (true);
    stopPresetAudition();
    if (! audioRunning)
        return;

    // ported: the old device manager's MIDI input callbacks (midiObserver, playerGate) were
    // removed here, then the gate's audio callback, then the player's processor. With ca the
    // open device stops calling the callback (player, which runs the gate and the rack); it stays
    // open, as the old device did. The MIDI inputs stay open too; with the device stopped,
    // nothing plays what they hear.
    if (audioDevice != nullptr)
        audioDevice->stop();
    audioRunning = false;
}

void InstrumentHostService::ensureHostProject()
{
    if (hostProjectLoaded)
        return;
    hostProjectLoaded = true;

    createDirectory (options.dataDirectory);
    hostProject = fromJson (loadFileAsString (hostProjectFile()));

    auto* project = objectOf (hostProject);
    if (project == nullptr)
    {
        hostProject = cv::Value (cv::Object());
        project = objectOf (hostProject);
    }

    // Fill only what is absent, so a manifest from a newer build keeps its extra fields. The
    // appId is the one field minted rather than defaulted — a fresh GUID per project, then
    // pinned in the file forever (see setHostProject for why it is not writable).
    bool changed = false;
    const auto fillString = [&] (const char* key, const std::string& fallback)
    {
        if (! hasProp (project, key) || textOf (prop (project, key)).empty())
        {
            setProp (*project, key, fallback);
            changed = true;
        }
    };
    fillString ("productName", "My Instrument Rack");
    fillString ("version", "1.0.0");
    if (! hasProp (project, "publisher"))     { setProp (*project, "publisher", "");           changed = true; }
    if (! hasProp (project, "appId"))
    {
        setProp (*project, "appId", txt::toUpperCase (cb::uuid()));
        changed = true;
    }
    for (const auto* key : { "includeStandalone", "includeVst3" })
        if (! hasProp (project, key))         { setProp (*project, key, true);                 changed = true; }

    // A setlist item's notes are "what the player needs to read on stage" — somebody's own
    // words, and the only personal free text anywhere in a Performance. The authored rack ships
    // inside every built product, so without this they would go to whoever gets the installer.
    // Defaulted OFF, because a surprise is worse than a missing option: a build that quietly
    // published your notes cannot be taken back, and one that left them out can be rebuilt.
    if (! hasProp (project, "includeStageNotes")) { setProp (*project, "includeStageNotes", false); changed = true; }

    if (changed)
    {
        const auto defaults = hostProject;
        const auto saved = updateSharedJsonObject (hostProjectFile(), [&] (cv::Object& latest)
        {
            const auto* source = objectOf (defaults);
            if (source == nullptr) return;
            for (const auto& [propertyName, propertyValue] : *source)
                if (! hasProp (latest, propertyName)
                     || (propertyValue.isString()
                          && textOf (prop (latest, propertyName)).empty()))
                    setProp (latest, propertyName, propertyValue);
        });
        if (saved)
            hostProject = fromJson (loadFileAsString (hostProjectFile()));
        else
            emitError ("Could not initialise the Host Project manifest. The existing file was "
                       "left untouched.");
    }
}

void InstrumentHostService::emitHostProject()
{
    if (options.emit != nullptr)
        options.emit ("instrumentHostProject", hostProject);
}

void InstrumentHostService::prepareRuntime (double sampleRate, int blockSize, int numInputChannels)
{
    options.sampleRate = sampleRate;
    options.blockSize = blockSize;
    rack->prepare (sampleRate, blockSize, numInputChannels);
}

void InstrumentHostService::releaseRuntime()
{
    rack->release();
}

cv::Value InstrumentHostService::captureStateVar()
{
    // The SAME Runtime State the standalone's session file holds — §18.9.4 forbids a DAW-only
    // Performance format — with the package identity added as extra root properties that an
    // older parser simply ignores.
    auto state = rack->captureState().toVar();

    const_cast<InstrumentHostService*> (this)->ensureHostProject();
    if (auto* root = objectOf (state))
    {
        const auto identity = packageIdentity();
        for (const auto* key : { "packageId", "packageName", "packageVersion" })
            setProp (root, key, prop (identity, key));
    }

    return state;
}

std::string InstrumentHostService::historyModel() const
{
    auto model = rack->getPerformance().toVar();
    for (const auto* own : { "focusedPartId", "name", "rackRecordId", "rackBaseline", "rackTouched", "savedAs" }) removeProp (model, own);
    stripHistoryRuntime (model);
    cv::Array unloaded;
    for (const auto& part : rack->getPerformance().parts)
        if (! part.pluginCeId.empty() && ! rack->partHasInstrument (part.partId)) unloaded.push_back (part.partId);
    setProp (model, "historyUnloadedParts", unloaded);
    return toJson (model);
}

std::string InstrumentHostService::historySnapshot (bool capturePluginState)
{
    auto snapshot = (capturePluginState ? rack->captureState() : rack->getPerformance()).toVar();
    cv::Array unloaded;
    for (const auto& part : rack->getPerformance().parts)
        if (! part.pluginCeId.empty() && ! rack->partHasInstrument (part.partId)) unloaded.push_back (part.partId);
    setProp (snapshot, "historyUnloadedParts", unloaded);
    return toJson (snapshot);
}

bool InstrumentHostService::validRackPlacement (const cv::Value& plan, const std::string& targetId) const
{
    if (plan.isNull()) return true;
    if (hasProp (plan, "beforePartId"))
        return rack->getPerformance().findPart (textOf (prop (plan, "beforePartId"))) != nullptr;
    const auto validRange = [] (const cv::Value& value)
    {
        return prop (value, "low").isInt() && prop (value, "high").isInt()
            && intOf (prop (value, "low")) >= 0 && intOf (prop (value, "high")) <= 127 && intOf (prop (value, "low")) <= intOf (prop (value, "high"));
    };
    if (! validRange (plan) || ! prop (plan, "changes").isArray()) return false;
    const auto& model = rack->getPerformance();
    const auto layerId = textOf (prop (plan, "layerId"));
    if (! layerId.empty())
    {
        const auto* layer = model.findPart (layerId);
        return layer != nullptr && layer->midi.keyLow == intOf (prop (plan, "low"))
            && layer->midi.keyHigh == intOf (prop (plan, "high")) && sizeOf (prop (plan, "changes")) == 0;
    }
    std::vector<std::string> changed;
    for (const auto& row : *arrayOf (prop (plan, "changes")))
    {
        const auto id = textOf (prop (row, "id"));
        const auto* part = model.findPart (id);
        if (part == nullptr || id == targetId || txt::contains (changed, id) || ! validRange (row)
            || part->midi.keyLow != intOf (prop (row, "beforeLow")) || part->midi.keyHigh != intOf (prop (row, "beforeHigh")))
            return false;
        const bool lower = intOf (prop (plan, "low")) == 0 && intOf (prop (row, "low")) == intOf (prop (plan, "high")) + 1
            && intOf (prop (row, "high")) == part->midi.keyHigh;
        const bool upper = intOf (prop (plan, "high")) == 127 && intOf (prop (row, "high")) == intOf (prop (plan, "low")) - 1
            && intOf (prop (row, "low")) == part->midi.keyLow;
        if (! lower && ! upper) return false;
        changed.push_back (id);
    }
    for (const auto& part : model.parts)
        if (part.partId != targetId && part.midi.keyHigh >= intOf (prop (plan, "low"))
            && part.midi.keyLow <= intOf (prop (plan, "high")) && ! txt::contains (changed, part.partId))
            return false;
    return true;
}

void InstrumentHostService::applyRackPlacement (const std::string& targetId, const cv::Value& plan)
{
    if (plan.isNull()) return;
    if (hasProp (plan, "beforePartId"))
    {
        const auto index = rack->getPerformance().indexOfPart (textOf (prop (plan, "beforePartId")));
        if (index >= 0) rack->movePart (targetId, index);
        return;
    }
    if (! validRackPlacement (plan, targetId))
    {
        rack->setEnabled (targetId, false);
        emitError ("The zones changed during loading. The new part is inactive. Set its range before enabling it.");
        return;
    }
    const auto setRange = [this] (const std::string& id, const cv::Value& range)
    {
        auto rules = rack->getPerformance().findPart (id)->midi;
        rules.keyLow = intOf (prop (range, "low"));
        rules.keyHigh = intOf (prop (range, "high"));
        rack->setMidiRules (id, rules);
    };
    for (const auto& change : *arrayOf (prop (plan, "changes"))) setRange (textOf (prop (change, "id")), change);
    setRange (targetId, plan);
}

std::string InstrumentHostService::partHistorySnapshot(const std::string& partId, bool newPart,bool includeInserts)
{
    if(restoringEditHistory || historyRestorationPending || ! historyBlockedReason(false).empty()) return {};
    auto captured=rack->getPerformance();
    cv::Array unloaded;
    for(const auto& part:captured.parts)
        if(! part.pluginCeId.empty() && !rack->partHasInstrument(part.partId)) unloaded.push_back (part.partId);
    if (includeInserts && !newPart)
        if (auto* p=captured.findPart(partId))
            for (auto& slot : p->effects)
                if (rack->getEffect(slot.effectId))
                {
                    const auto blob=rack->captureTargetBlob(slot.effectId);
                    if (!blob) return {};
                    slot.stateBlobBase64=*blob;
                    slot.stateBlobHash=SessionRecovery::hashState(*blob);
                }
    if(newPart) captured.removePart(partId);
    else if(auto* part=captured.findPart(partId); part && rack->partHasInstrument(partId))
    {
        auto blob=rack->captureTargetBlob(partId);
        if(!blob) return {};
        part->stateBlobBase64=std::move(*blob);
    }
    auto state=captured.toVar();
    setProp (state, "historyUnloadedParts", unloaded);
    setProp (state, "historyRestoreTarget", partId);
    return toJson(state);
}

std::string InstrumentHostService::effectHistorySnapshot (const std::string& effectId, bool newSlot)
{
    if (restoringEditHistory || historyRestorationPending || ! historyBlockedReason (false).empty())
        return {};
    auto captured = rack->getPerformance();
    if (newSlot)
    {
        const auto removeSlot = [&] (std::vector<EffectSlot>& chain)
        {
            std::erase_if (chain, [&] (const EffectSlot& slot) { return slot.effectId == effectId; });
        };
        removeSlot (captured.masterEffects);
        for (auto& part : captured.parts) removeSlot (part.effects);
        for (auto& bus : captured.buses) removeSlot (bus.effects);
        for (auto& chain : captured.returns) removeSlot (chain.effects);
    }
    else if (auto* slot = captured.findEffect (effectId); slot != nullptr && rack->getEffect (effectId) != nullptr)
    {
        auto blob = rack->captureTargetBlob (effectId);
        if (! blob) return {};
        slot->stateBlobBase64 = std::move (*blob);
    }

    auto state = captured.toVar();
    cv::Array unloaded;
    for (const auto& part : captured.parts)
        if (! part.pluginCeId.empty() && ! rack->partHasInstrument (part.partId))
            unloaded.push_back (part.partId);
    setProp (state, "historyUnloadedParts", unloaded);
    setProp (state, "historyRestoreTarget", effectId);
    return toJson (state);
}

void InstrumentHostService::recordPartHistory(std::string snapshot,const std::string& label)
{
    if(snapshot.empty()) return;
    editHistory.record({std::move(snapshot),label,{},cb::counterMs()});
    editHistory.expectedModel=historyModel();
    emitState();
}

std::string InstrumentHostService::historyBlockedReason(bool includePendingLoads)
{
    if (stageLocked) return "Leave Stage Lock to undo Build edits.";
    if (includePendingLoads && historyPendingLoads > 0) return "Wait for plug-in loading to finish.";
    if (rack->getEngine().getTransport().isPlaying() || rack->getEngine().getTransport().isPlayingOrPending()
        || performanceRecording || midiLoopRecording || gestureRecording
        || arrangementPlaying || performanceReplay.state != PerformanceReplayRuntime::State::idle)
        return "Stop playback and recording to undo Build edits.";
    return {};
}

void InstrumentHostService::restoreEditHistory (bool redo, int steps)
{
    if (const auto reason = historyBlockedReason(); ! reason.empty()) { emitError (reason); emitState(); return; }
    if (! editHistory.expectedModel.empty() && editHistory.expectedModel != historyModel())
        editHistory.clear();
    auto& source = redo ? editHistory.redo : editHistory.undo;
    auto& destination = redo ? editHistory.undo : editHistory.redo;
    if (steps < 1 || steps > (int)source.size()) { emitState(); return; }

    // Walk the stored documents in memory and rebuild the live graph once, even for a
    // long jump. Only move the history cursor once every required snapshot has parsed.
    std::string captureError;
    Performance current = rack->captureState(&captureError);
    const auto savedAs = rack->getPerformance();
    if(! captureError.empty()) { emitError("Unable to capture the current rack for redo: "+captureError); return; }
    std::vector<std::string> unloaded;
    for (const auto& part : current.parts)
        if (! part.pluginCeId.empty() && !rack->partHasInstrument(part.partId)) unloaded.push_back (part.partId);
    std::map<std::string,std::vector<std::string>> restoredPins;
    std::vector<HostEditHistory::Entry> reverse;
    for (int i=0; i<steps; ++i)
    {
        const auto& entry=source[source.size()-1-i];
        const auto checkpoint=fromJson(entry.state);
        Performance restored;
        if (!Performance::fromVar(checkpoint,restored))
        { emitError ("The edit checkpoint could not be read; keeping the current rack."); return; }
        auto inverse=current.toVar();
        setProp (inverse, "historyUnloadedParts", unloaded);
        const auto target=textOf (prop (checkpoint, "historyRestoreTarget"));
        const bool all = boolOf (prop (checkpoint, "historyRestoreAll"));   // another rack was opened
        if (all) setProp (inverse, "historyRestoreAll", true);
        if(! target.empty()) setProp (inverse, "historyRestoreTarget", target);
        const auto pinClass=textOf (prop (checkpoint, "swapPinClass"));
        if (! pinClass.empty())
        {
            loadParameterFavourites();
            auto& pins=restoredPins.try_emplace(pinClass,parameterFavourites[pinClass]).first->second;
            setProp (inverse, "swapPinClass", pinClass);
            for (bool add : {false,true})
            {
                cv::Array changed;
                if (const auto* ids=arrayOf (prop (checkpoint, add ? "swapAddPins" : "swapRemovePins")))
                    for (const auto& value : *ids)
                    {
                        const auto id=textOf (value);
                        if (txt::contains (pins, id)==add) continue;
                        if (add) pins.push_back (id); else txt::removeString (pins, id);
                        changed.push_back (id);
                    }
                setProp (inverse, add ? "swapRemovePins" : "swapAddPins", changed);
            }
        }
        reverse.push_back({toJson(inverse),entry.label,{},0});
        // Keep surviving processors at their current sound, except the processor this
        // checkpoint explicitly restores after a load or vendor-editor visit.
        for (auto& part : restored.parts)
            if (const auto* live = current.findPart (part.partId); live != nullptr)
            {
                part.editorOpen = live->editorOpen;
                if (! all && part.partId!=target && live->pluginCeId == part.pluginCeId && ! txt::contains (unloaded, part.partId))
                {
                    part.stateBlobBase64 = live->stateBlobBase64;
                    part.stateBlobHash = SessionRecovery::hashState (part.stateBlobBase64);
                }
            }
        auto preserveEffects = [&current,&target,all] (std::vector<EffectSlot>& slots)
        {
            for (auto& slot : slots)
                if (const auto* live = current.findEffect (slot.effectId); live != nullptr && ! all && slot.effectId!=target && live->pluginCeId == slot.pluginCeId)
                {
                    slot.stateBlobBase64 = live->stateBlobBase64;
                    slot.stateBlobHash = SessionRecovery::hashState (slot.stateBlobBase64);
                }
        };
        for (auto& part : restored.parts) preserveEffects (part.effects);
        preserveEffects (restored.masterEffects);
        for (auto& chain : restored.returns) preserveEffects (chain.effects);
        for (auto& bus : restored.buses) preserveEffects (bus.effects);
        unloaded.clear();
        if (const auto* ids=arrayOf (prop (checkpoint, "historyUnloadedParts")))
            for (const auto& id:*ids) unloaded.push_back (textOf (id));
        current=std::move(restored);
    }
    if (!restoredPins.empty())
    {
        const bool saved=updateSharedJsonObject(parameterFavouritesFile(),[&](cv::Object& root)
        {
            for (const auto& [ceId,after] : restoredPins)
            {
                std::vector<std::string> ids;
                if (const auto* stored=arrayOf (prop (root, ceId)))
                    for (const auto& id : *stored) txt::addIfNotAlreadyThere (ids, textOf (id));
                for (const auto& id : parameterFavourites[ceId]) if (!txt::contains (after, id)) txt::removeString (ids, id);
                for (const auto& id : after) if (!txt::contains (parameterFavourites[ceId], id)) txt::addIfNotAlreadyThere (ids, id);
                cv::Array values;
                for (const auto& id : ids) values.push_back (id);
                if (values.empty()) removeProp (root, ceId); else setProp (root, ceId, values);
            }
        });
        if (!saved) { emitError("Could not restore parameter pins. Try undo or redo again."); return; }
        for (auto& [ceId,pins] : restoredPins) parameterFavourites[ceId]=std::move(pins);
    }
    source.resize(source.size()-steps);
    for(auto& entry:reverse) destination.push_back(std::move(entry));
    editHistory.trim();
    const ScopedValueSetter<bool> restoring (restoringEditHistory, true);
    historyUnloadedParts=std::move(unloaded);
    if (current.rackRecordId == savedAs.rackRecordId)
    {
        // Saved since: what is undone is a change to the rack as it is saved now.
        current.rackTouched = current.rackTouched || current.rackBaseline != savedAs.rackBaseline;
        current.rackBaseline = savedAs.rackBaseline;
        current.name = savedAs.name;
    }
    if (current.rackRecordId == savedAs.rackRecordId) applyPerformance (std::move (current));
    else applyOtherRack (std::move (current));
    historyRestorationPending = historyPendingLoads > 0;
    editHistory.expectedModel = historyModel();
    savePerformance();
    emitState();
}

void InstrumentHostService::restoreFromVar (const cv::Value& state)
{
    // The catalogue must be live before part ceIds can resolve to real instruments —
    // setStateInformation can arrive before any UI has asked getState. The performance half
    // is skipped: the chunk in hand is about to replace it, and booting the factory rack
    // first would fire instantiations whose commits the replacement then refuses.
    if (! sessionRestored)
        restoreSessionImpl (false);

    Performance restored;
    if (! Performance::fromVar (state, restored))
    {
        emitError ("The saved host state could not be read; keeping the current rack.");
        return;
    }

    // A state written by a newer schema than this build understands still loads — every field
    // it does not know is simply absent — but the fact is said out loud rather than hidden.
    if (intOf (propOr (state, "schemaVersion", 1)) > Performance::currentSchemaVersion)
        emitError ("This project was saved by a newer version of "
                   + textOf (propOr (state, "packageName", "the product"))
                   + "; anything it added is not in this build.");

    applyPerformance (std::move (restored));
    savePerformance();
    emitState();
}

std::vector<InstrumentHostService::SwapTarget> InstrumentHostService::swapTargets(
    const std::string& partId,const std::string& oldClass)
{
    auto& model = const_cast<Performance&>(rack->getPerformance());
    std::vector<SwapTarget> result;
    const auto key = [](const std::string& kind,const std::string& owner,const std::string& slot)
    {
        return toJson(cv::Value(cv::Array{kind,owner,slot}));
    };
    const auto add = [&](ControlBinding& binding,const std::string& id,const std::string& location)
    {
        if (binding.partId==partId && binding.pluginCeId==oldClass && !binding.isEmpty() && !isVirtualParameterId(binding.parameterId))
            result.push_back({id,location,binding.parameterId,&binding,nullptr});
    };
    for (auto& page : model.pages)
        for (auto& slot : page.slots)
            add(slot.binding,key("page",page.pageId,slot.slotId),page.name+" · "+slot.kind+" "+std::to_string(slot.index+1));
    for (auto& macro : model.macros)
        for (int i=0;i<(int) macro.targets.size();++i)
            add(macro.targets[(size_t) i],key("macro",macro.macroId,std::to_string(i)),"Macro · "+macro.name);
    for (auto& route : model.modulationRoutes)
        if (route.targetId==partId && route.targetCeId==oldClass && !isVirtualParameterId(route.parameterId))
            result.push_back({key("route",route.routeId,{}),"Modulation · "+route.sourceType,route.parameterId,nullptr,&route});
    loadParameterFavourites();
    for (const auto& pin : parameterFavourites[oldClass])
        if (!isVirtualParameterId(pin)) result.push_back({key("pin",oldClass,pin),"Pinned parameter",pin});
    return result;
}

void InstrumentHostService::reviewPageCopy (const cv::Value& payload)
{
    const auto source=textOf (prop (payload, "source")), dest=textOf (prop (payload, "destination"));
    const auto* page=rack->getPerformance().findPage(textOf (prop (payload, "pageId")));
    if (!page || source==dest || !rack->getPerformance().findPart(source) || !rack->getPerformance().findPart(dest))
    {emitError("Choose a page and two different rack parts.");return;}
    const auto inventory=[&](const std::string& part)->const ParameterInventory*
    {
        if(auto* profile=pageProfile(part)) return &profile->inventory;
        const auto found=partParameters.find(part);
        return found==partParameters.end()?nullptr:&found->second.inventory.get();
    };
    const auto* to=inventory(dest);
    const auto* from=inventory(source);
    if(!to) {emitError("The destination needs a loaded instrument or a device profile.");return;}
    cv::Array choices,rows;
    const auto label=[](const ParameterDescriptor& p)
    {return (p.group.empty()?std::string():p.group+" / ")+p.name+" ["+p.definitionId+"]";};
    for(const auto& p:to->descriptors)
    {
        cv::Value option = cv::Object();
        setProp (option, "id", p.definitionId);
        setProp (option, "name", label(p));
        choices.push_back (option);
    }
    for(const auto& slot:page->slots)
    {
        const auto& binding=slot.binding;
        if(binding.partId!=source || binding.isEmpty()) continue;
        if(isVirtualParameterId(binding.parameterId) && !txt::startsWith (binding.parameterId, "@device:")) continue;
        const auto* original=from?from->find(binding.parameterId):nullptr;
        SwapMatch match;
        if(original)
        {
            if(targetClassCeId(source)==targetClassCeId(dest) && to->find(original->definitionId))
            {match.definitionId=original->definitionId;match.kind=SwapMatchKind::exact;}
            else match=suggestSwapParameter(*original,*to);
        }
        cv::Value row = cv::Object();
        auto* fields=objectOf (row);
        setProp (*fields, "key", slot.slotId);
        setProp (*fields, "location", slot.kind+" "+std::to_string(slot.index+1)+(slot.layer?" · layer "+std::to_string(slot.layer+1):std::string()));
        setProp (*fields, "oldId", binding.parameterId);
        setProp (*fields, "oldName", original?label(*original):binding.parameterId);
        setProp (*fields, "suggested", match.definitionId);
        setProp (*fields, "quality", match.kind==SwapMatchKind::exact?"Same name":match.kind==SwapMatchKind::alias?"Known alias":match.kind==SwapMatchKind::guess?"Check guess":"No unique match");
        setProp (*fields, "checked", match.kind==SwapMatchKind::exact || match.kind==SwapMatchKind::alias);
        rows.push_back (row);
    }
    pageCopyReview=cv::Value(cv::Object());
    auto* fields=objectOf (pageCopyReview);
    setProp (*fields, "pageId", page->pageId);
    setProp (*fields, "source", source);
    setProp (*fields, "destination", dest);
    setProp (*fields, "toClass", targetClassCeId(dest));
    setProp (*fields, "fromClass", targetClassCeId(source));
    setProp (*fields, "token", cb::uuidHex());
    setProp (*fields, "from", page->name);
    setProp (*fields, "to", targetDisplayName(dest));
    setProp (*fields, "rows", rows);
    setProp (*fields, "choices", choices);
    emitState();
}

void InstrumentHostService::finishPageCopy(const cv::Value& payload)
{
    if (!pageCopyReview.isObject() || prop (payload, "token")!=prop (pageCopyReview, "token")) return;
    if(boolOf (prop (payload, "cancel"))) {pageCopyReview=cv::Value();emitState();return;}
    auto& model=const_cast<Performance&>(rack->getPerformance());
    const auto source=textOf (prop (pageCopyReview, "source")), dest=textOf (prop (pageCopyReview, "destination"));
    const auto* original=model.findPage(textOf (prop (pageCopyReview, "pageId")));
    if(!original || !model.findPart(source) || !model.findPart(dest)
       || targetClassCeId(dest)!=textOf (prop (pageCopyReview, "toClass")) || targetClassCeId(source)!=textOf (prop (pageCopyReview, "fromClass")))
    {pageCopyReview=cv::Value();emitError("A part or page changed. Review the copy again.");emitState();return;}
    auto copy=*original;
    for(auto& slot:copy.slots)
    {
        slot.commandSteps=slot.commandSteps;
        auto& binding=slot.binding;
        if(binding.partId!=source || binding.isEmpty()) continue;
        if(isVirtualParameterId(binding.parameterId) && !txt::startsWith (binding.parameterId, "@device:"))
        {binding.partId=dest;continue;}
        std::string replacement;
        if (const auto* selected=arrayOf (prop (payload, "choices")))
            for(const auto& row:*selected)
                if(textOf (prop (row, "key"))==slot.slotId && textOf (prop (row, "oldId"))==binding.parameterId)
                    replacement=textOf (prop (row, "id"));
        if(replacement.empty() || !std::any_of(arrayOf (prop (pageCopyReview, "choices"))->begin(),
                   arrayOf (prop (pageCopyReview, "choices"))->end(),[&](const auto& c){return textOf (prop (c, "id"))==replacement;}))
        {binding={};slot.latched=false;continue;}
        binding.partId=dest; binding.pluginCeId=targetClassCeId(dest); binding.parameterId=replacement;
        slot.latched=false;
    }
    copy.name=targetDisplayName(dest)+" · "+original->name;
    copy.fromTouches=false; copy.generated=false; copy.generatedForPartId.clear();copy.presetName.clear();copy.presetRecordId.clear();
    copy.pageId=cb::uuid();
    requestedSurfacePageId=copy.pageId;
    rack->adoptControlPage(std::move(copy));
    pageCopyReview=cv::Value();savePerformance();emitState();
}

void InstrumentHostService::offerSwap(const std::string& partId,const std::string& oldClass,
                                      const std::string& oldName,const ParameterInventory& oldInventory,double historyTime)
{
    const auto targets = swapTargets(partId,oldClass);
    if (targets.empty() || !partParameters.contains(partId)) return;
    const auto& replacement = *partParameters.at(partId).inventory;
    const auto token = cb::uuidHex();
    const auto display = [](const ParameterDescriptor& p)
    {
        return (p.group.empty() ? std::string() : p.group+" / ")+p.name+" ["+p.definitionId+"]";
    };
    cv::Array rows, choices;
    for (const auto& p : replacement.descriptors)
    {
        cv::Object choice;
        setProp (choice, "id", p.definitionId);
        setProp (choice, "name", display(p));
        choices.push_back (cv::Value(choice));
    }
    std::map<std::string,SwapMatch> suggestions;
    for (const auto& target : targets)
    {
        const auto* source = oldInventory.find(target.oldId);
        auto [entry,needsMatch] = suggestions.try_emplace(target.oldId);
        if (source && needsMatch) entry->second = suggestSwapParameter(*source,replacement);
        const auto& match = entry->second;
        cv::Object row;
        setProp (row, "key", target.key);
        setProp (row, "location", target.location);
        setProp (row, "oldId", target.oldId);
        setProp (row, "oldName", source ? display(*source) : target.oldId);
        setProp (row, "suggested", match.definitionId);
        setProp (row, "quality", match.kind==SwapMatchKind::exact ? "Same name" :
            match.kind==SwapMatchKind::alias ? "Known alias" : match.kind==SwapMatchKind::guess ? "Check guess" : "No unique match");
        setProp (row, "checked", match.kind==SwapMatchKind::exact || match.kind==SwapMatchKind::alias);
        rows.push_back (cv::Value(row));
    }
    cv::Object view;
    setProp (view, "token", token);
    setProp (view, "partId", partId);
    setProp (view, "from", oldName);
    setProp (view, "to", targetDisplayName(partId));
    setProp (view, "rows", rows);
    setProp (view, "choices", choices);
    swapReviews[partId] = {partId,oldClass,targetClassCeId(partId),token,cv::Value(view),historyTime};
}

void InstrumentHostService::finishSwap(const cv::Value& payload)
{
    const auto found = swapReviews.find(textOf (prop (payload, "partId")));
    if (found==swapReviews.end() || found->second.token!=textOf (prop (payload, "token"))) return;
    const auto& review = found->second;
    const auto partId = review.partId;
    if (boolOf (prop (payload, "dismiss"))) { swapReviews.erase(found); emitState(); return; }
    if (!prop (payload, "matches").isArray() || targetClassCeId(partId)!=review.newClass) return;
    auto live = swapTargets(partId,review.oldClass);
    struct Selection { SwapTarget* target; std::string id; float base; };
    std::vector<Selection> selected;
    std::set<std::string> used;
    for (const auto& row : *arrayOf (prop (payload, "matches")))
    {
        const auto key=textOf (prop (row, "key")), id=textOf (prop (row, "id"));
        const auto it=std::find_if(live.begin(),live.end(),[&](const auto& t){return t.key==key && t.oldId==textOf (prop (row, "oldId"));});
        auto* parameter=resolveParameter(partId,id);
        if (it==live.end() || !used.insert(key).second || !parameter)
        { emitError("A mapping changed during review. Leave it unchecked and try again."); return; }
        selected.push_back({&*it,id,parameter->getValue()});
    }
    if (selected.empty()) { swapReviews.erase(found); emitState(); return; }
    const bool joinLoad = !editHistory.undo.empty() && editHistory.undo.back().time==review.loadHistoryTime
        && editHistory.redo.empty() && editHistory.expectedModel==historyModel();
    const auto before = !joinLoad && historyBlockedReason().empty() ? historySnapshot(false) : std::string();
    auto& pins = parameterFavourites[review.newClass];
    const auto previousPins = pins;
    cv::Array addedPins;
    for (const auto& s : selected)
        if (!s.target->route && !s.target->binding && !txt::contains (pins, s.id))
        {
            pins.push_back (s.id);
            addedPins.push_back (s.id);
        }
    if (!addedPins.empty() && !saveParameterFavouriteClass(review.newClass))
    {
        pins=previousPins;
        emitError("The new pins could not be saved. The mappings are ready to retry.");
        return;
    }
    for (const auto& s : selected)
    {
        if (auto* b=s.target->binding) { b->pluginCeId=review.newClass; b->parameterId=s.id; }
        if (auto* r=s.target->route) { r->targetCeId=review.newClass; r->parameterId=s.id; r->baseValue=s.base; }
    }
    if (!joinLoad && ! before.empty()) recordPartHistory(before,"Keep plug-in mappings");
    if ((joinLoad || ! before.empty()) && !addedPins.empty() && !editHistory.undo.empty())
    {
        auto checkpoint=fromJson(editHistory.undo.back().state);
        setProp (checkpoint, "swapPinClass", review.newClass);
        setProp (checkpoint, "swapRemovePins", addedPins);
        editHistory.undo.back().state=toJson(checkpoint);
        editHistory.trim();
    }
    swapReviews.erase(found);
    refreshMidiPickups();
    applyAllModulationRoutes();
    editHistory.expectedModel=historyModel();
    savePerformance();
    emitState();
    cv::Object registry;
    setProp (registry, "cmd", "getParameters");
    setProp (registry, "partId", partId);
    handleCommand(cv::Value(registry));
}

std::vector<std::string> InstrumentHostService::chainBlocks (const std::string& owner) const
{
    const auto& performance = rack->getPerformance();
    std::vector<std::string> ids;
    const std::vector<EffectSlot>* effects = nullptr;
    const auto* part = performance.findPart (owner);
    if (part)
    {
        for (const auto& module : part->midiChain)
            if (module.hasControllerEditor()) ids.push_back (module.slotId);
        ids.push_back (part->liveInput ? "@input" : "@instrument");
        effects = &part->effects;
    }
    else if (const auto* bus = performance.findBus (owner)) effects = &bus->effects;
    else if (const auto* ret = performance.findReturn (owner)) effects = &ret->effects;
    else if (owner == "master") effects = &performance.masterEffects;
    if (effects) for (const auto& fx : *effects) ids.push_back (fx.effectId);
    if (part) ids.push_back ("@out");
    return ids;
}

std::optional<builtin::SettingView> InstrumentHostService::builtInSetting (const std::string& effectId,
                                                                           const std::string& settingId) const
{
    const auto* effect = rack->getEffect (effectId);
    return effect != nullptr ? builtin::settingOf (*effect, settingId) : std::nullopt;
}

InstrumentHostService::ChainParameterPage InstrumentHostService::chainParameters (
    const std::string& target, int group, bool pinned, bool follow)
{
    ChainParameterPage result;
    if (follow && !pinned)
    {
        std::vector<const ControlPage*> matches;
        for (const auto& page : rack->getPerformance().pages)
        {
            if (page.generated || ! page.presetRecordId.empty()) continue;
            bool matchesTarget = false, mixed = false;
            for (const auto& slot : page.slots)
                if (slot.kind == "encoder" && !slot.binding.isEmpty())
                {
                    if (slot.binding.partId == target && bindingResolves(slot.binding)) matchesTarget = true;
                    else mixed = true;
                }
            if (matchesTarget && !mixed) matches.push_back (&page);
        }
        if (!matches.empty())
        {
            const auto* page = matches[(size_t) clampTo(0,hostCount (matches.size())-1,group)];
            result.authoredPage = page->pageId;
            result.name = page->name;
            result.count = hostCount (matches.size());
            const auto views = surfaceSlots(page->pageId);
            for (int i=0; i<(int) views.size(); ++i)
            {
                const auto& slot = page->slots[(size_t) i];
                if (slot.kind=="encoder" && isPositiveAndBelow(slot.index,8))
                    result.controls[(size_t)slot.index] = views[i];
            }
            return result;
        }
        loadParameterFavourites();
        const auto pins = parameterFavourites.find(targetClassCeId(target));
        pinned = pins != parameterFavourites.end() && !pins->second.empty();
    }
    const auto it = partParameters.find (target);
    auto* profile = pageProfile(target);
    if (!profile && it == partParameters.end()) return result;
    std::vector<std::string> ids;
    if (pinned)
    {
        loadParameterFavourites();
        const auto found = parameterFavourites.find (targetClassCeId (target));
        if (found == parameterFavourites.end()) return result;
        result.count = (int) (found->second.size() + 7) / 8;
        if (!result.count) return result;
        const auto start = clampTo (0,result.count-1,group)*8;
        for (int i=start; i<std::min(start+8,(int) found->second.size()); ++i) ids.push_back (found->second[(size_t) i]);
        result.name = "Pinned";
    }
    else
    {
        auto& cached = profile ? profile->chainPages : it->second.chainPages;
        if (profile && !cached)
            cached = generateControlPages(target,targetClassCeId(target),"Device",profile->inventory);
        if (!cached)
        {
            auto* processor = targetProcessor(target);
            if (!processor) return result;
            cached = generateControlPages(target,targetClassCeId(target),processor->name(),*it->second.inventory);
        }
        const auto& pages = *cached;
        result.count = (int) pages.size();
        if (!result.count) return result;
        const auto& page = pages[(size_t) clampTo (0,result.count-1,group)];
        result.name = page.name;
        for (const auto& slot : page.slots) ids.push_back (slot.binding.parameterId);
    }
    for (int i=0; i<std::min(8,(int) ids.size()); ++i)
    {
        if (profile)
        {
            if (auto* d = profile->inventory.find(ids[i]))
            {
                auto& cell = result.controls[(size_t)i];
                cell.slotId = ids[i];
                cell.displayName = d->name;
                cell.position = virtualParameterValue(target,ids[i]);
                cell.valueText = virtualParameterText(target,ids[i]);
                cell.resolved = cell.assigned = true;
            }
            continue;
        }
        const ParameterDescriptor* d = nullptr;
        if (auto* param = resolveParameter (target,ids[i],&d); param && d)
        {
            auto& cell = result.controls[(size_t)i];
            cell.slotId = ids[i];
            cell.displayName = d->name;
            cell.position = param->getValue();
            const auto saved = it->second.chainText.find(ids[i]);
            if (saved == it->second.chainText.end() || saved->second.first != cell.position)
                it->second.chainText[ids[i]] = {cell.position,param->getText(cell.position,24)};
            cell.valueText = it->second.chainText[ids[i]].second;
            cell.resolved = cell.assigned = true;
        }
    }
    return result;
}

void InstrumentHostService::attachParameters (const std::string& partId)
{
    auto* processor = targetProcessor (partId);   // a part's instrument or an effect
    if (processor == nullptr)
        return;

    PartParameters entry;
    *entry.inventory = describeParameters (*processor);
    const auto processorParameters = parametersOf (processor);
    for (const auto& descriptor : entry.inventory->descriptors)
        if (isPositiveAndBelow (descriptor.index, processorParameters.size()))
            if (const auto* parameter = processorParameters[(size_t) descriptor.index])
                entry.lastKnownValues[descriptor.definitionId] = parameter->getValue();
    entry.sync = std::make_unique<PartParameterSync> (partId, *processor);
    partParameters[partId] = std::move (entry);
    if (macroLearning) rememberMacroStart(partId);

    std::vector<std::string> parameterIds;
    for (const auto& route : rack->getPerformance().modulationRoutes)
        if (route.targetId == partId && ! txt::contains (parameterIds, route.parameterId))
            parameterIds.push_back (route.parameterId);
    for (const auto& parameterId : parameterIds)
        applyModulationTarget (partId, parameterId);

    // The page asked for this target's list while the plug-in was still loading and was told
    // only its mixer rows; nothing else asks again. Answer once more, a turn later, so a
    // failover's restored values (written after this returns) are in the list too.
    if (partId == parametersShownFor)
        post ([this, aliveToken = alive, partId]
        {
            if (! aliveToken->load() || partId != parametersShownFor || ! partParameters.contains (partId))
                return;
            cv::Object again;
            again.set ("cmd", "getParameters");
            again.set ("partId", partId);
            handleCommand (cv::Value (again));
        });
}

cr::Parameter* InstrumentHostService::resolveParameter (const std::string& partId,
                                                                        const std::string& definitionId,
                                                                        const ParameterDescriptor** descriptorOut)
{
    const auto it = partParameters.find (partId);
    if (it == partParameters.end())
        return nullptr;

    const auto* descriptor = it->second.inventory->find (definitionId);
    if (descriptor == nullptr)
        return nullptr;

    if (descriptorOut != nullptr)
        *descriptorOut = descriptor;

    // ported: the old parameter array answered nullptr for an index past its end.
    const auto parameters = parametersOf (targetProcessor (partId));
    return isPositiveAndBelow (descriptor->index, parameters.size()) ? parameters[(size_t) descriptor->index] : nullptr;
}

bool InstrumentHostService::virtualParameterExists (const std::string& targetId,
                                                    const std::string& parameterId) const
{
    if (txt::startsWith (parameterId, "@device:")) return profileControl(targetId,parameterId)!=nullptr;
    const auto& performance = rack->getPerformance();
    if (parameterId == "@macro")
        return performance.findMacro (targetId) != nullptr;

    if (performance.findPart (targetId) == nullptr)
        return false;
    if (parameterId == "@gain" || parameterId == "@pan")
        return true;
    if (parameterId=="@mute" || parameterId=="@solo" || parameterId=="@listen") return true;
    if(parameterId=="@trim") return performance.findPart(targetId)->liveInput;
    if(txt::startsWith (parameterId, "@bypass:") || txt::startsWith (parameterId, "@wet:"))
    {
        std::string owner;
        return performance.findEffect(txt::fromFirstOccurrenceOf (parameterId, ":", false, false),&owner) && owner==targetId;
    }
    if (parameterId == "@morph")
        return performance.findPart (targetId)->hasMorph();
    if (txt::startsWith (parameterId, "@send:"))
        return performance.findReturn (txt::substring (parameterId, 6)) != nullptr;
    if (txt::startsWith (parameterId, "@amount:"))
        for (const auto& slot : performance.findPart (targetId)->midiChain)
            if (slot.slotId == txt::substring (parameterId, 8))
                return perf::MidiSlot::hasAmount (slot.type);
    return false;
}

float InstrumentHostService::virtualParameterValue (const std::string& targetId,
                                                    const std::string& parameterId) const
{
    if (txt::startsWith (parameterId, "@device:"))
    {
        const auto* part = rack->getPerformance().findPart(targetId);
        const auto* control = profileControl(targetId,parameterId);
        return part && control ? (float)doubleOf (propOr (part->profileControlValues, parameterId, control->initial)) : 0.0f;
    }
    const auto& performance = rack->getPerformance();
    if (parameterId == "@macro")
    {
        const auto* macro = performance.findMacro (targetId);
        return macro != nullptr ? macro->value : 0.0f;
    }

    const auto* part = performance.findPart (targetId);
    if (part == nullptr)
        return 0.0f;
    if(parameterId=="@mute") return part->mute;
    if(parameterId=="@solo") return part->solo;
    if(parameterId=="@listen") return txt::contains (rack->listenedStrips(), targetId);
    if(parameterId=="@trim") return (part->inputTrimDb+24.f)/48.f;
    if(txt::startsWith (parameterId, "@bypass:") || txt::startsWith (parameterId, "@wet:"))
        if(const auto* fx=performance.findEffect(txt::fromFirstOccurrenceOf (parameterId, ":", false, false)))
            return txt::startsWith (parameterId, "@wet:") ? fx->mix : (float)fx->bypassed;
    if (parameterId == "@gain")
        return part->volume * 0.5f;                     // 0..2 linear → 0..1
    if (parameterId == "@pan")
        return (part->pan + 1.0f) * 0.5f;               // -1..+1 → 0..1
    if (parameterId == "@morph")
        return part->morphAmount;
    if (txt::startsWith (parameterId, "@amount:"))
    {
        for (const auto& slot : part->midiChain)
            if (slot.slotId == txt::substring (parameterId, 8))
                return slot.amount;
        return 1.0f;
    }
    if (txt::startsWith (parameterId, "@send:"))
    {
        const auto returnId = txt::substring (parameterId, 6);
        for (const auto& send : part->sends)
            if (send.returnId == returnId)
                return send.level * 0.5f;
    }
    return 0.0f;
}

std::string InstrumentHostService::virtualParameterText (const std::string& targetId,
                                                          const std::string& parameterId) const
{
    if (txt::startsWith (parameterId, "@device:"))
        if (const auto* c=profileControl(targetId,parameterId)) return c->text(virtualParameterValue(targetId,parameterId));
    const auto value = virtualParameterValue (targetId, parameterId);
    if(parameterId=="@mute" || parameterId=="@solo" || parameterId=="@listen" || txt::startsWith (parameterId, "@bypass:"))
        return value>=.5f?"On":"Off";
    if(parameterId=="@trim") return txt::fromDouble(value*48.f-24.f,1)+" dB";
    if (parameterId == "@macro" || txt::startsWith (parameterId, "@wet:") || txt::startsWith (parameterId, "@amount:"))
        return std::to_string (roundToInt (value * 100.0f)) + "%";
    if (parameterId == "@morph")
    {
        // Read as "how far toward B": 0% is A whole, 100% is B whole.
        const auto* part = rack->getPerformance().findPart (targetId);
        const auto pct = roundToInt (value * 100.0f);
        if (part == nullptr || ! part->hasMorph())
            return std::to_string (pct) + "%";
        if (pct <= 0)
            return part->morphNameA;
        if (pct >= 100)
            return part->morphNameB;
        return std::to_string (pct) + "% " + part->morphNameB;
    }
    if (parameterId == "@pan")
    {
        const auto pan = value * 2.0f - 1.0f;
        if (std::abs (pan) < 0.005f)
            return "C";
        return (pan < 0 ? "L" : "R") + txt::fromDouble (std::abs (pan), 2);
    }
    return txt::fromDouble (value * 2.0f, 2);              // gains and sends read linear
}

std::string InstrumentHostService::virtualParameterName (const std::string& targetId,
                                                          const std::string& parameterId) const
{
    if (txt::startsWith (parameterId, "@device:"))
        if (const auto* c=profileControl(targetId,parameterId)) return textOf (prop (c->definition, "name"));
    if (parameterId == "@macro")
    {
        const auto* macro = rack->getPerformance().findMacro (targetId);
        return macro != nullptr && ! macro->name.empty() ? macro->name : std::string ("Macro");
    }
    if(parameterId=="@mute") return "Mute";
    if(parameterId=="@solo") return "Solo";
    if(parameterId=="@listen") return "Listen";
    if(parameterId=="@trim") return "Input trim";
    if(txt::startsWith (parameterId, "@bypass:") || txt::startsWith (parameterId, "@wet:"))
        if(const auto* fx=rack->getPerformance().findEffect(txt::fromFirstOccurrenceOf (parameterId, ":", false, false)))
            return fx->pluginName+(txt::startsWith (parameterId, "@wet:") ? " mix" : " bypass");
    if (parameterId == "@gain")
        return "Level";
    if (parameterId == "@pan")
        return "Pan";
    if (parameterId == "@morph")
    {
        const auto* part = rack->getPerformance().findPart (targetId);
        if (part == nullptr || ! part->hasMorph())
            return "Morph";
        return "Morph " + std::string ("\xe2\x80\x94 ") + part->morphNameA + std::string (" \xe2\x86\x94 ") + part->morphNameB;
    }
    if (txt::startsWith (parameterId, "@amount:"))
    {
        if (const auto* part = rack->getPerformance().findPart (targetId))
            for (const auto& slot : part->midiChain)
                if (slot.slotId == txt::substring (parameterId, 8))
                    return "Amount " + std::string ("\xe2\x80\x94 ") + txt::toUpperCase (txt::substring (slot.type, 0, 1)) + txt::substring (slot.type, 1);
        return "Amount";
    }
    if (txt::startsWith (parameterId, "@send:"))
    {
        const auto* chain = rack->getPerformance().findReturn (txt::substring (parameterId, 6));
        return "Send " + std::string ("\xe2\x80\x94 ") + (chain != nullptr && ! chain->name.empty() ? chain->name
                                                                          : std::string ("gone"));
    }
    return parameterId;
}

float InstrumentHostService::virtualParameterDefault (const std::string& targetId,const std::string& parameterId) const
{
    if(txt::startsWith (parameterId, "@device:"))
        if(const auto* c=profileControl(targetId,parameterId)) return c->initial;
    if (parameterId == "@gain")
        return 0.5f;    // unity
    if (parameterId == "@pan")
        return 0.5f;    // centre
    if (parameterId == "@trim") return 0.5f;
    if (txt::startsWith (parameterId, "@wet:")) return 1.0f;
    if (txt::startsWith (parameterId, "@amount:"))
        return 1.0f;    // the module as set
    return 0.0f;        // sends, macros and morphs rest at zero (a morph at zero is A)
}

void InstrumentHostService::setVirtualParameter (const std::string& targetId,
                                                 const std::string& parameterId, float normalized)
{
    if (txt::startsWith (parameterId, "@device:")) { writeHardwareControl(targetId,parameterId,clampTo(0.0f,1.0f,normalized)); return; }
    const auto value = clampTo (0.0f, 1.0f, normalized);

    if (parameterId == "@macro")
    {
        if (auto* macro = rack->findMutableMacro (targetId))
        {
            macro->value = value;
            applyMacroValue (*macro);
            setModulationSourceValue ("macro", macro->macroId, 0, 0, value);
        }
        return;
    }

    if(parameterId=="@mute") rack->setMute(targetId,value>=.5f);
    else if(parameterId=="@solo") rack->setSolo(targetId,value>=.5f);
    else if(parameterId=="@listen") {rack->listenTo(targetId,value>=.5f);}
    else if(parameterId=="@trim")
    {
        if(const auto* part=rack->getPerformance().findPart(targetId);part && part->liveInput)
            rack->configureLiveInput(targetId,part->audioReturnChannel,part->audioReturnStereo,value*48.f-24.f);
    }
    else if(txt::startsWith (parameterId, "@bypass:") && virtualParameterExists(targetId,parameterId))
        rack->setEffectBypassed(txt::substring (parameterId, 8),value>=.5f);
    else if(txt::startsWith (parameterId, "@wet:") && virtualParameterExists(targetId,parameterId))
        rack->setEffectMix(txt::substring (parameterId, 5),value);
    else if (parameterId == "@gain")
        rack->setVolume (targetId, value * 2.0f);
    else if (parameterId == "@pan")
        rack->setPan (targetId, value * 2.0f - 1.0f);
    else if (parameterId == "@morph")
        applyMorphAmount (targetId, value);
    else if (txt::startsWith (parameterId, "@send:"))
        rack->setSendLevel (targetId, txt::substring (parameterId, 6), value * 2.0f);
    else if (txt::startsWith (parameterId, "@amount:"))
        rack->setSlotAmount (targetId, txt::substring (parameterId, 8), value);
}

bool InstrumentHostService::validModulationSourceType (const std::string& sourceType)
{
    static const std::vector<std::string> sourceTypes {
        "velocity", "modWheel", "expression", "channelPressure",
        "polyAftertouch", "pitchBend", "midiCc", "macro", "lfo", "envelope", "mseg",
        "random"
    };
    return txt::contains (sourceTypes, sourceType);
}

std::string InstrumentHostService::modulationSourceKey (const std::string& sourceType,
                                                         const std::string& sourceId,
                                                         int channel, int number)
{
    return sourceType + "|" + sourceId + "|" + std::to_string (channel)
                      + "|" + std::to_string (number);
}

bool InstrumentHostService::modulationRouteResolves (const ModulationRoute& route)
{
    if (! validModulationSourceType (route.sourceType))
        return false;

    if (route.sourceType == "macro"
        && rack->getPerformance().findMacro (route.sourceId) == nullptr)
        return false;
    if (route.sourceType == "lfo"
        && rack->getPerformance().findMidiLfo (route.sourceId) == nullptr)
        return false;
    if (route.sourceType == "envelope"
        && rack->getPerformance().findEnvelope (route.sourceId) == nullptr)
        return false;
    if (route.sourceType == "mseg"
        && rack->getPerformance().findMseg (route.sourceId) == nullptr)
        return false;
    if (route.sourceType == "random"
        && rack->getPerformance().findRandomModulator (route.sourceId) == nullptr)
        return false;
    if (route.parameterId == "@macro"
        && route.sourceType != "lfo" && route.sourceType != "envelope"
        && route.sourceType != "mseg" && route.sourceType != "random")
        return false;

    if (! isVirtualParameterId (route.parameterId)
        && route.targetCeId != targetClassCeId (route.targetId))
        return false;

    return targetParameterExists (route.targetId, route.parameterId);
}

float InstrumentHostService::modulationSourceValue (const ModulationRoute& route) const
{
    if (route.sourceType == "macro")
    {
        const auto* macro = rack->getPerformance().findMacro (route.sourceId);
        return macro != nullptr ? macro->value : 0.0f;
    }

    if (route.sourceType == "lfo")
    {
        const auto key = modulationSourceKey ("lfo", route.sourceId, 0, 0);
        if (const auto found = modulationSourceValues.find (key); found != modulationSourceValues.end())
            return found->second;
        return 0.0f;
    }

    if (route.sourceType == "envelope")
    {
        const auto key = modulationSourceKey ("envelope", route.sourceId, 0, 0);
        if (const auto found = modulationSourceValues.find (key); found != modulationSourceValues.end())
            return found->second;
        return 0.0f;
    }

    if (route.sourceType == "mseg")
    {
        const auto key = modulationSourceKey ("mseg", route.sourceId, 0, 0);
        if (const auto found = modulationSourceValues.find (key); found != modulationSourceValues.end())
            return found->second;
        return 0.0f;
    }

    if (route.sourceType == "random")
    {
        const auto key = modulationSourceKey ("random", route.sourceId, 0, 0);
        if (const auto found = modulationSourceValues.find (key); found != modulationSourceValues.end())
            return found->second;
        return 0.0f;
    }

    const auto key = modulationSourceKey (route.sourceType, {}, route.sourceChannel,
                                          route.sourceType == "midiCc" ? route.sourceNumber : 0);
    if (const auto found = modulationSourceValues.find (key); found != modulationSourceValues.end())
        return found->second;
    return route.sourceType == "pitchBend" ? 0.5f : 0.0f;
}

void InstrumentHostService::writeTargetValueRaw (const std::string& targetId,
                                                  const std::string& parameterId,
                                                  float value, bool wrapGesture)
{
    const auto normalized = clampTo (0.0f, 1.0f, value);
    if (isVirtualParameterId (parameterId))
    {
        setVirtualParameter (targetId, parameterId, normalized);
        return;
    }

    if (auto* parameter = resolveParameter (targetId, parameterId))
    {
        if (wrapGesture)
            parameter->beginChangeGesture();
        parameter->setValueNotifyingHost (normalized);
        parametersWrittenByUs[{targetId,parameterId}] = parameter->getValue();
        if (const auto found = partParameters.find (targetId); found != partParameters.end())
            found->second.lastKnownValues[parameterId] = parameter->getValue();
        if (wrapGesture)
            parameter->endChangeGesture();
    }
}

bool InstrumentHostService::updateModulationBase (const std::string& targetId,
                                                   const std::string& parameterId, float value)
{
    bool found = false;
    auto& routes = const_cast<Performance&> (rack->getPerformance()).modulationRoutes;
    for (auto& route : routes)
        if (route.targetId == targetId && route.parameterId == parameterId)
        {
            if (! isVirtualParameterId (parameterId)
                && route.targetCeId != targetClassCeId (targetId))
                continue;
            route.baseValue = clampTo (0.0f, 1.0f, value);
            found = true;
        }
    return found;
}

void InstrumentHostService::writeTargetBaseValue (const std::string& targetId,
                                                   const std::string& parameterId,
                                                   float value, bool wrapGesture)
{
    if (! applyingModulation && ! isVirtualParameterId (parameterId)) noteRackTouched();
    if (! applyingModulation && updateModulationBase (targetId, parameterId, value))
    {
        auto* parameter = wrapGesture && ! isVirtualParameterId (parameterId)
                            ? resolveParameter (targetId, parameterId) : nullptr;
        if (parameter != nullptr)
            parameter->beginChangeGesture();
        applyModulationTarget (targetId, parameterId);
        if (parameter != nullptr)
            parameter->endChangeGesture();
        return;
    }
    writeTargetValueRaw (targetId, parameterId, value, wrapGesture);
}

void InstrumentHostService::applyModulationTarget (const std::string& targetId,
                                                    const std::string& parameterId)
{
    const auto& routes = rack->getPerformance().modulationRoutes;
    const ModulationRoute* baseRoute = nullptr;
    float contribution = 0.0f;
    for (const auto& route : routes)
    {
        if (route.targetId != targetId || route.parameterId != parameterId)
            continue;
        const auto destinationResolves = (isVirtualParameterId (route.parameterId)
              || route.targetCeId == targetClassCeId (route.targetId))
          && targetParameterExists (route.targetId, route.parameterId);
        if (! destinationResolves)
            continue;
        if (baseRoute == nullptr)
            baseRoute = &route;
        if (! route.enabled || ! modulationRouteResolves (route))
            continue;

        auto source = modulationSourceValue (route);
        if (route.sourceType == "pitchBend")
            source = source * 2.0f - 1.0f;
        contribution += route.amount * source;
    }

    if (baseRoute == nullptr)
        return;

    const ScopedValueSetter<bool> guard (applyingModulation, true);
    writeTargetValueRaw (targetId, parameterId,
                         clampTo (0.0f, 1.0f, baseRoute->baseValue + contribution));
}

void InstrumentHostService::applyAllModulationRoutes()
{
    std::vector<std::string> targets;
    for (const auto& route : rack->getPerformance().modulationRoutes)
    {
        const auto key = route.targetId + "\n" + route.parameterId;
        if (! txt::contains (targets, key))
            targets.push_back (key);
    }
    for (const auto& key : targets)
        applyModulationTarget (txt::upToFirstOccurrenceOf (key, "\n", false, false),
                               txt::fromFirstOccurrenceOf (key, "\n", false, false));
}

void InstrumentHostService::setModulationSourceValue (const std::string& sourceType,
                                                       const std::string& sourceId,
                                                       int channel, int number, float value)
{
    const auto normalized = clampTo (0.0f, 1.0f, value);
    const auto sourceNumber = sourceType == "midiCc" ? clampTo (0, 127, number) : 0;
    modulationSourceValues[modulationSourceKey (sourceType, sourceId, channel, sourceNumber)] = normalized;
    if (channel != 0)
        modulationSourceValues[modulationSourceKey (sourceType, sourceId, 0, sourceNumber)] = normalized;

    std::vector<std::string> targets;
    for (const auto& route : rack->getPerformance().modulationRoutes)
    {
        if (route.sourceType != sourceType || route.sourceId != sourceId
            || (route.sourceChannel != 0 && route.sourceChannel != channel)
            || (sourceType == "midiCc" && route.sourceNumber != sourceNumber))
            continue;
        const auto key = route.targetId + "\n" + route.parameterId;
        if (! txt::contains (targets, key))
            targets.push_back (key);
    }
    for (const auto& key : targets)
        applyModulationTarget (txt::upToFirstOccurrenceOf (key, "\n", false, false),
                               txt::fromFirstOccurrenceOf (key, "\n", false, false));
}

bool InstrumentHostService::validMidiLfoShape (const std::string& shape)
{
    static const std::vector<std::string> shapes {
        "sine", "triangle", "sawUp", "sawDown", "square", "sampleHold"
    };
    return txt::contains (shapes, shape);
}

bool InstrumentHostService::validMidiLfoOutputType (const std::string& type)
{
    static const std::vector<std::string> types { "cc", "nrpn", "sysex" };
    return txt::contains (types, type);
}

float InstrumentHostService::evaluateMidiLfo (const MidiLfo& lfo, MidiLfoRuntime& runtime,
                                               double nowSeconds)
{
    const auto& transport = rack->getEngine().getTransport();
    if (! runtime.initialized)
    {
        runtime.initialized = true;
        runtime.lastSeconds = nowSeconds;
    }

    const auto elapsed = clampTo (0.0, 1.0, nowSeconds - runtime.lastSeconds);
    runtime.lastSeconds = nowSeconds;
    if (lfo.sync && transport.isPlaying())
    {
        const auto origin = runtime.retriggered ? runtime.syncOriginPpq : 0.0;
        runtime.cycles = (transport.getPositionPpq() - origin)
                           / std::max (0.03125, lfo.syncBeats);
    }
    else
    {
        const auto cyclesPerSecond = lfo.sync
          ? transport.getTempo() / (60.0 * std::max (0.03125, lfo.syncBeats))
          : std::max (0.01, lfo.rateHz);
        runtime.cycles += elapsed * cyclesPerSecond;
    }

    const auto cycleWithOffset = runtime.cycles + (double) lfo.phaseOffset;
    auto phase = cycleWithOffset - std::floor (cycleWithOffset);
    if (phase < 0.0)
        phase += 1.0;
    runtime.phase = (float) phase;

    float shape = 0.0f;
    if (lfo.shape == "triangle")
        shape = (float) (1.0 - std::abs (phase * 2.0 - 1.0));
    else if (lfo.shape == "sawUp")
        shape = (float) phase;
    else if (lfo.shape == "sawDown")
        shape = (float) (1.0 - phase);
    else if (lfo.shape == "square")
        shape = phase < 0.5 ? 0.0f : 1.0f;
    else if (lfo.shape == "sampleHold")
    {
        // A stable hash of oscillator identity and cycle: seeking the DAW playhead produces
        // the same held value again instead of consuming an unrelated random stream.
        // ported: the id's hash was the old framework's string hash; FNV-1a 64 now, so a held
        // value differs from what an older build drew for the same cycle.
        auto bits = fnv1a64 (lfo.lfoId)
                  ^ ((std::uint64_t) (std::int64_t) std::floor (cycleWithOffset)
                     * UINT64_C (0x9e3779b97f4a7c15));
        bits ^= bits >> 30;
        bits *= UINT64_C (0xbf58476d1ce4e5b9);
        bits ^= bits >> 27;
        bits *= UINT64_C (0x94d049bb133111eb);
        bits ^= bits >> 31;
        shape = (float) (bits & UINT64_C (0x00ffffff)) / 16777215.0f;
    }
    else
        shape = (float) (0.5 - 0.5 * std::cos ((2 * std::numbers::pi_v<double>) * phase));

    runtime.value = clampTo (0.0f, 1.0f,
                                  lfo.minimum + shape * (lfo.maximum - lfo.minimum));
    return runtime.value;
}

bool InstrumentHostService::buildMidiLfoSysEx (const std::string& text, int value7,
                                               int value14, cm::MidiMessage& message)
{
    auto tokens = txt::tokens (txt::trim (text), " ,;\t\r\n");
    txt::removeEmptyStrings (tokens);
    if (tokens.size() < 3 || tokens.size() > 258)
        return false;

    std::vector<std::uint8_t> bytes;
    bytes.reserve ((size_t) tokens.size());
    for (auto token : tokens)
    {
        int byte = -1;
        if (txt::equalsIgnoreCase (token, "{value7}"))
            byte = clampTo (0, 127, value7);
        else if (txt::equalsIgnoreCase (token, "{valueMSB}"))
            byte = (clampTo (0, 16383, value14) >> 7) & 0x7f;
        else if (txt::equalsIgnoreCase (token, "{valueLSB}"))
            byte = clampTo (0, 16383, value14) & 0x7f;
        else
        {
            if (txt::startsWithIgnoreCase (token, "0x"))
                token = txt::substring (token, 2);
            if (token.empty() || token.length() > 2
                || ! txt::containsOnly (token, "0123456789abcdefABCDEF"))
                return false;
            byte = txt::hexValue32 (token);
        }
        if (! isPositiveAndBelow (byte, 256))
            return false;
        bytes.push_back ((std::uint8_t) byte);
    }

    if (bytes.front() != 0xf0 || bytes.back() != 0xf7)
        return false;
    for (size_t i = 1; i + 1 < bytes.size(); ++i)
        if (bytes[i] >= 0x80)
            return false;

    message = cm::MidiMessage::createSysExMessage (bytes.data() + 1,
                                                      bytes.size() - 2);
    return true;
}

void InstrumentHostService::sendMidiLfoOutputs (const MidiLfo& lfo, float value,
                                                 double nowSeconds)
{
    const auto value7 = clampTo (0, 127, roundToInt (value * 127.0f));
    const auto value14 = clampTo (0, 16383, roundToInt (value * 16383.0f));
    for (const auto& output : lfo.outputs)
    {
        if (! output.enabled)
            continue;
        const auto* part = rack->getPerformance().findPart (output.targetPartId);
        if (part == nullptr || ! part->hardware)
            continue;

        const auto sentValue = output.type == "cc" ? value7 : value14;
        const auto previous = midiLfoLastSentValue.find (output.outputId);
        if (previous != midiLfoLastSentValue.end() && previous->second == sentValue)
            continue;
        const auto minimumInterval = output.type == "sysex" ? 0.1 : 0.025;
        const auto previousTime = midiLfoLastSentSeconds.find (output.outputId);
        if (previousTime != midiLfoLastSentSeconds.end()
            && nowSeconds - previousTime->second < minimumInterval)
            continue;

        perf::MidiBuffer messages;
        if (output.type == "cc")
        {
            messages.addEvent (perf::MidiMessage::controllerEvent (
                output.channel, clampTo (0, 127, output.number), value7), 0);
        }
        else if (output.type == "nrpn")
        {
            const auto number = clampTo (0, 16383, output.number);
            messages.addEvent (perf::MidiMessage::controllerEvent (output.channel, 99,
                                                                    (number >> 7) & 0x7f), 0);
            messages.addEvent (perf::MidiMessage::controllerEvent (output.channel, 98,
                                                                    number & 0x7f), 0);
            messages.addEvent (perf::MidiMessage::controllerEvent (output.channel, 6,
                                                                    (value14 >> 7) & 0x7f), 0);
            messages.addEvent (perf::MidiMessage::controllerEvent (output.channel, 38,
                                                                    value14 & 0x7f), 0);
        }
        else
        {
            cm::MidiMessage sysex;
            if (! buildMidiLfoSysEx (output.sysexTemplate, value7, value14, sysex))
                continue;
            messages.addEvent (sysex.getRawData(), sysex.getRawDataSize(), 0);
        }

        if (rack->sendHardwareMidi (output.targetPartId, messages))
        {
            midiLfoLastSentValue[output.outputId] = sentValue;
            midiLfoLastSentSeconds[output.outputId] = nowSeconds;
        }
    }
}

void InstrumentHostService::emitMidiLfoActivity()
{
    if (options.emit == nullptr)
        return;
    cv::Array values;
    for (const auto& lfo : rack->getPerformance().midiLfos)
    {
        const auto found = midiLfoRuntimes.find (lfo.lfoId);
        cv::Object item;
        setProp (item, "lfoId", lfo.lfoId);
        setProp (item, "phase", found != midiLfoRuntimes.end() ? found->second.phase : 0.0f);
        setProp (item, "value", found != midiLfoRuntimes.end() ? found->second.value : 0.0f);
        values.push_back (cv::Value (item));
    }
    cv::Array macros;
    for (const auto& macro : rack->getPerformance().macros)
    {
        cv::Object item;
        setProp (item, "macroId", macro.macroId);
        setProp (item, "value", macro.value);
        macros.push_back (cv::Value (item));
    }
    cv::Object payload;
    setProp (payload, "lfos", values);
    setProp (payload, "macros", macros);
    options.emit ("instrumentHostLfoActivity", cv::Value (payload));
}

void InstrumentHostService::tickMidiLfos()
{
    const auto nowSeconds = cb::counterMs() * 0.001;
    std::vector<std::string> liveIds;
    for (const auto& lfo : rack->getPerformance().midiLfos)
    {
        liveIds.push_back (lfo.lfoId);
        auto& runtime = midiLfoRuntimes[lfo.lfoId];
        const auto value = lfo.enabled ? evaluateMidiLfo (lfo, runtime, nowSeconds) : 0.0f;
        if (! lfo.enabled)
        {
            runtime.value = 0.0f;
            runtime.lastSeconds = nowSeconds;
        }

        const auto key = modulationSourceKey ("lfo", lfo.lfoId, 0, 0);
        const auto previous = modulationSourceValues.find (key);
        if (previous == modulationSourceValues.end() || std::abs (previous->second - value) > 0.0001f)
            setModulationSourceValue ("lfo", lfo.lfoId, 0, 0, value);
        if (lfo.enabled)
            sendMidiLfoOutputs (lfo, value, nowSeconds);
    }

    for (auto it = midiLfoRuntimes.begin(); it != midiLfoRuntimes.end();)
        it = txt::contains (liveIds, it->first) ? std::next (it) : midiLfoRuntimes.erase (it);

    if (! liveIds.empty() && nowSeconds - lastMidiLfoActivitySeconds >= 0.05)
    {
        lastMidiLfoActivitySeconds = nowSeconds;
        emitMidiLfoActivity();
    }
}

float InstrumentHostService::shapeEnvelopeProgress (float progress, float curve, bool falling)
{
    const auto p = clampTo (0.0f, 1.0f, progress);
    const auto exponent = std::pow (4.0f, clampTo (-1.0f, 1.0f, curve));
    return falling ? 1.0f - std::pow (1.0f - p, exponent)
                   : std::pow (p, exponent);
}

const char* InstrumentHostService::envelopeStageName (EnvelopeRuntime::Stage stage)
{
    switch (stage)
    {
        case EnvelopeRuntime::Stage::attack:  return "attack";
        case EnvelopeRuntime::Stage::decay:   return "decay";
        case EnvelopeRuntime::Stage::sustain: return "sustain";
        case EnvelopeRuntime::Stage::release: return "release";
        case EnvelopeRuntime::Stage::idle:    break;
    }
    return "idle";
}

void InstrumentHostService::triggerEnvelopeAttack (const EnvelopeGenerator& envelope,
                                                    EnvelopeRuntime& runtime, float velocity)
{
    runtime.stage = EnvelopeRuntime::Stage::attack;
    runtime.stageElapsed = 0.0;
    runtime.stageStartValue = runtime.value;
    runtime.peak = clampTo (0.0f, 1.0f,
        1.0f - envelope.velocityAmount
          + envelope.velocityAmount * clampTo (0.0f, 1.0f, velocity));
    runtime.progress = 0.0f;
}

void InstrumentHostService::triggerEnvelopeRelease (EnvelopeRuntime& runtime)
{
    if (runtime.stage == EnvelopeRuntime::Stage::idle
        || runtime.stage == EnvelopeRuntime::Stage::release)
        return;
    runtime.stage = EnvelopeRuntime::Stage::release;
    runtime.stageElapsed = 0.0;
    runtime.stageStartValue = runtime.value;
    runtime.progress = 0.0f;
}

void InstrumentHostService::noteEnvelopeGate (int channel, int note, bool on, float velocity)
{
    const auto key = clampTo (1, 16, channel) * 128 + clampTo (0, 127, note);
    for (const auto& envelope : rack->getPerformance().envelopes)
    {
        if (! envelope.enabled
            || (envelope.channel != 0 && envelope.channel != channel)
            || note < envelope.noteLow || note > envelope.noteHigh)
            continue;

        auto& runtime = envelopeRuntimes[envelope.envelopeId];
        if (on)
        {
            const auto wasEmpty = runtime.heldNotes.empty();
            runtime.heldNotes.insert (key);
            if (envelope.retrigger || wasEmpty)
                triggerEnvelopeAttack (envelope, runtime, velocity);
        }
        else
        {
            runtime.heldNotes.erase (key);
            if (runtime.heldNotes.empty())
                triggerEnvelopeRelease (runtime);
        }
    }
}

float InstrumentHostService::advanceEnvelope (const EnvelopeGenerator& envelope,
                                              EnvelopeRuntime& runtime, double nowSeconds)
{
    if (! runtime.initialized)
    {
        runtime.initialized = true;
        runtime.lastSeconds = nowSeconds;
    }
    auto remaining = clampTo (0.0, 1.0, nowSeconds - runtime.lastSeconds);
    runtime.lastSeconds = nowSeconds;

    // Consume the whole elapsed slice, even when a very short attack and decay both finish
    // inside one 30 Hz control tick. The loop is bounded by the four possible transitions.
    for (int transitions = 0; transitions < 5; ++transitions)
    {
        if (runtime.stage == EnvelopeRuntime::Stage::idle)
        {
            runtime.value = 0.0f;
            runtime.progress = 0.0f;
            break;
        }
        if (runtime.stage == EnvelopeRuntime::Stage::sustain)
        {
            runtime.value = runtime.peak * envelope.sustain;
            runtime.progress = 1.0f;
            break;
        }

        const auto duration = 0.001 * (runtime.stage == EnvelopeRuntime::Stage::attack
                                         ? envelope.attackMs
                                         : runtime.stage == EnvelopeRuntime::Stage::decay
                                             ? envelope.decayMs : envelope.releaseMs);
        if (duration <= 0.0)
        {
            runtime.progress = 1.0f;
        }
        else
        {
            const auto available = std::max (0.0, duration - runtime.stageElapsed);
            const auto consumed = std::min (remaining, available);
            runtime.stageElapsed += consumed;
            remaining -= consumed;
            runtime.progress = (float) clampTo (0.0, 1.0, runtime.stageElapsed / duration);
        }

        if (runtime.stage == EnvelopeRuntime::Stage::attack)
        {
            const auto shaped = shapeEnvelopeProgress (runtime.progress, envelope.curve, false);
            runtime.value = runtime.stageStartValue
                          + (runtime.peak - runtime.stageStartValue) * shaped;
            if (runtime.progress >= 1.0f)
            {
                runtime.value = runtime.peak;
                runtime.stage = EnvelopeRuntime::Stage::decay;
                runtime.stageElapsed = 0.0;
                runtime.stageStartValue = runtime.peak;
                runtime.progress = 0.0f;
                continue;
            }
        }
        else if (runtime.stage == EnvelopeRuntime::Stage::decay)
        {
            const auto target = runtime.peak * envelope.sustain;
            const auto shaped = shapeEnvelopeProgress (runtime.progress, envelope.curve, true);
            runtime.value = runtime.stageStartValue + (target - runtime.stageStartValue) * shaped;
            if (runtime.progress >= 1.0f)
            {
                runtime.value = target;
                runtime.stage = runtime.heldNotes.empty() ? EnvelopeRuntime::Stage::release
                                                           : EnvelopeRuntime::Stage::sustain;
                runtime.stageElapsed = 0.0;
                runtime.stageStartValue = runtime.value;
                runtime.progress = 0.0f;
                continue;
            }
        }
        else
        {
            const auto shaped = shapeEnvelopeProgress (runtime.progress, envelope.curve, true);
            runtime.value = runtime.stageStartValue * (1.0f - shaped);
            if (runtime.progress >= 1.0f)
            {
                runtime.value = 0.0f;
                runtime.stage = EnvelopeRuntime::Stage::idle;
                runtime.stageElapsed = 0.0;
                runtime.progress = 0.0f;
                continue;
            }
        }
        break;
    }

    runtime.value = clampTo (0.0f, 1.0f, runtime.value);
    return runtime.value;
}

void InstrumentHostService::emitEnvelopeActivity()
{
    if (options.emit == nullptr)
        return;
    cv::Array values;
    for (const auto& envelope : rack->getPerformance().envelopes)
    {
        const auto found = envelopeRuntimes.find (envelope.envelopeId);
        cv::Object item;
        setProp (item, "envelopeId", envelope.envelopeId);
        setProp (item, "stage", found != envelopeRuntimes.end()
                                      ? envelopeStageName (found->second.stage) : "idle");
        setProp (item, "progress", found != envelopeRuntimes.end()
                                         ? found->second.progress : 0.0f);
        setProp (item, "value", found != envelopeRuntimes.end()
                                      ? found->second.value : 0.0f);
        setProp (item, "gate", found != envelopeRuntimes.end()
                                     && ! found->second.heldNotes.empty());
        values.push_back (cv::Value (item));
    }
    cv::Array macros;
    for (const auto& macro : rack->getPerformance().macros)
    {
        cv::Object item;
        setProp (item, "macroId", macro.macroId);
        setProp (item, "value", macro.value);
        macros.push_back (cv::Value (item));
    }
    cv::Object payload;
    setProp (payload, "envelopes", values);
    setProp (payload, "macros", macros);
    options.emit ("instrumentHostEnvelopeActivity", cv::Value (payload));
}

void InstrumentHostService::tickEnvelopeGenerators()
{
    const auto nowSeconds = cb::counterMs() * 0.001;
    std::vector<std::string> liveIds;
    for (const auto& envelope : rack->getPerformance().envelopes)
    {
        liveIds.push_back (envelope.envelopeId);
        auto& runtime = envelopeRuntimes[envelope.envelopeId];
        const auto value = envelope.enabled ? advanceEnvelope (envelope, runtime, nowSeconds) : 0.0f;
        if (! envelope.enabled)
        {
            runtime = {};
            runtime.lastSeconds = nowSeconds;
        }
        const auto key = modulationSourceKey ("envelope", envelope.envelopeId, 0, 0);
        const auto previous = modulationSourceValues.find (key);
        if (previous == modulationSourceValues.end() || std::abs (previous->second - value) > 0.0001f)
            setModulationSourceValue ("envelope", envelope.envelopeId, 0, 0, value);
    }

    for (auto it = envelopeRuntimes.begin(); it != envelopeRuntimes.end();)
        it = txt::contains (liveIds, it->first) ? std::next (it) : envelopeRuntimes.erase (it);

    if (! liveIds.empty() && nowSeconds - lastEnvelopeActivitySeconds >= 0.05)
    {
        lastEnvelopeActivitySeconds = nowSeconds;
        emitEnvelopeActivity();
    }
}

float InstrumentHostService::evaluateMseg (const MsegGenerator& mseg, MsegRuntime& runtime,
                                            double nowSeconds)
{
    const auto& transport = rack->getEngine().getTransport();
    if (! runtime.initialized)
    {
        runtime.initialized = true;
        runtime.lastSeconds = nowSeconds;
    }

    const auto elapsed = clampTo (0.0, 1.0, nowSeconds - runtime.lastSeconds);
    runtime.lastSeconds = nowSeconds;
    if (mseg.sync && transport.isPlaying())
        runtime.cycles = transport.getPositionPpq() / std::max (0.03125, mseg.syncBeats);
    else
    {
        const auto cyclesPerSecond = mseg.sync
          ? transport.getTempo() / (60.0 * std::max (0.03125, mseg.syncBeats))
          : std::max (0.01, mseg.rateHz);
        runtime.cycles += elapsed * cyclesPerSecond;
    }

    const auto withOffset = runtime.cycles + (double) mseg.phaseOffset;
    auto phase = withOffset - std::floor (withOffset);
    if (phase < 0.0)
        phase += 1.0;
    runtime.phase = (float) phase;

    if (mseg.points.empty())
    {
        runtime.value = 0.0f;
        return runtime.value;
    }

    auto value = mseg.points.front().value;
    for (int i = 1; i < (int) mseg.points.size(); ++i)
    {
        const auto& left = mseg.points[i - 1];
        const auto& right = mseg.points[i];
        if (phase > right.position)
        {
            value = right.value;
            continue;
        }
        const auto span = right.position - left.position;
        if (span <= 0.000001f)
            value = right.value;
        else
        {
            const auto progress = clampTo (0.0f, 1.0f,
                ((float) phase - left.position) / span);
            const auto exponent = std::pow (4.0f, clampTo (-1.0f, 1.0f, right.curve));
            const auto shaped = std::pow (progress, exponent);
            value = left.value + (right.value - left.value) * shaped;
        }
        break;
    }
    runtime.value = clampTo (0.0f, 1.0f, value);
    return runtime.value;
}

void InstrumentHostService::emitMsegActivity()
{
    if (options.emit == nullptr)
        return;
    cv::Array values;
    for (const auto& mseg : rack->getPerformance().msegs)
    {
        const auto found = msegRuntimes.find (mseg.msegId);
        cv::Object item;
        setProp (item, "msegId", mseg.msegId);
        setProp (item, "phase", found != msegRuntimes.end() ? found->second.phase : 0.0f);
        setProp (item, "value", found != msegRuntimes.end() ? found->second.value : 0.0f);
        values.push_back (cv::Value (item));
    }
    cv::Array macros;
    for (const auto& macro : rack->getPerformance().macros)
    {
        cv::Object item;
        setProp (item, "macroId", macro.macroId);
        setProp (item, "value", macro.value);
        macros.push_back (cv::Value (item));
    }
    cv::Object payload;
    setProp (payload, "msegs", values);
    setProp (payload, "macros", macros);
    options.emit ("instrumentHostMsegActivity", cv::Value (payload));
}

void InstrumentHostService::tickMsegs()
{
    const auto nowSeconds = cb::counterMs() * 0.001;
    std::vector<std::string> liveIds;
    for (const auto& mseg : rack->getPerformance().msegs)
    {
        liveIds.push_back (mseg.msegId);
        auto& runtime = msegRuntimes[mseg.msegId];
        const auto value = mseg.enabled ? evaluateMseg (mseg, runtime, nowSeconds) : 0.0f;
        if (! mseg.enabled)
        {
            runtime.value = 0.0f;
            runtime.lastSeconds = nowSeconds;
        }
        const auto key = modulationSourceKey ("mseg", mseg.msegId, 0, 0);
        const auto previous = modulationSourceValues.find (key);
        if (previous == modulationSourceValues.end() || std::abs (previous->second - value) > 0.0001f)
            setModulationSourceValue ("mseg", mseg.msegId, 0, 0, value);
    }

    for (auto it = msegRuntimes.begin(); it != msegRuntimes.end();)
        it = txt::contains (liveIds, it->first) ? std::next (it) : msegRuntimes.erase (it);

    if (! liveIds.empty() && nowSeconds - lastMsegActivitySeconds >= 0.05)
    {
        lastMsegActivitySeconds = nowSeconds;
        emitMsegActivity();
    }
}

bool InstrumentHostService::validRandomModulatorMode (const std::string& mode)
{
    static const std::vector<std::string> modes {
        "sampleHold", "smoothRandom", "chaos", "randomWalk"
    };
    return txt::contains (modes, mode);
}

float InstrumentHostService::deterministicRandomUnit (int seed, std::int64_t step,
                                                       std::uint32_t salt)
{
    auto x = static_cast<std::uint32_t> (seed) ^ salt;
    x ^= static_cast<std::uint32_t> (step) * 0x9e3779b9u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return static_cast<float> (x & 0x00ffffffu) / 16777215.0f;
}

float InstrumentHostService::evaluateRandomModulator (const RandomModulator& random,
                                                        RandomModulatorRuntime& runtime,
                                                        double nowSeconds)
{
    const auto& transport = rack->getEngine().getTransport();
    if (! runtime.initialized)
    {
        runtime.initialized = true;
        runtime.lastSeconds = nowSeconds;
        runtime.chaosValue = 0.05f + 0.9f * deterministicRandomUnit (
            random.seed, 0, 0x68bc21ebu);
    }

    const auto elapsed = clampTo (0.0, 1.0, nowSeconds - runtime.lastSeconds);
    runtime.lastSeconds = nowSeconds;
    if (random.sync && transport.isPlaying())
        runtime.cycles = transport.getPositionPpq() / std::max (0.03125, random.syncBeats);
    else
    {
        const auto decisionsPerSecond = random.sync
          ? transport.getTempo() / (60.0 * std::max (0.03125, random.syncBeats))
          : std::max (0.01, random.rateHz);
        runtime.cycles += elapsed * decisionsPerSecond;
    }

    const auto boundedCycles = std::max (0.0, runtime.cycles);
    const auto stepIndex = static_cast<std::int64_t> (std::floor (boundedCycles));
    runtime.phase = static_cast<float> (boundedCycles - std::floor (boundedCycles));

    // A transport seek must give the same result every time. Stateful modes replay at most
    // 4096 deterministic decisions; very large seeks start from a documented neutral value
    // near the destination rather than spending an unbounded amount of the control tick.
    if (stepIndex < runtime.step || runtime.step < stepIndex - 4096)
    {
        runtime.step = std::max<std::int64_t> (-1, stepIndex - 4096);
        runtime.previous = runtime.target = 0.5f;
        runtime.walkValue = 0.5f;
        runtime.chaosValue = 0.05f + 0.9f * deterministicRandomUnit (
            random.seed, runtime.step + 1, 0x68bc21ebu);
    }

    while (runtime.step < stepIndex)
    {
        const auto nextStep = runtime.step + 1;
        const auto decision = deterministicRandomUnit (random.seed, nextStep, 0xa341316cu);
        const auto changes = random.probability >= 1.0f || decision < random.probability;

        if (random.mode == "smoothRandom")
        {
            runtime.previous = runtime.target;
            if (changes)
                runtime.target = deterministicRandomUnit (random.seed, nextStep, 0xc8013ea4u);
        }
        else if (random.mode == "chaos")
        {
            if (changes)
            {
                const auto intensity = 3.57f + 0.43f * random.chaos;
                runtime.chaosValue = clampTo (0.0001f, 0.9999f,
                    intensity * runtime.chaosValue * (1.0f - runtime.chaosValue));
                runtime.target = runtime.chaosValue;
            }
            runtime.previous = runtime.target;
        }
        else if (random.mode == "randomWalk")
        {
            if (changes)
            {
                const auto direction = deterministicRandomUnit (
                    random.seed, nextStep, 0xad90777du) * 2.0f - 1.0f;
                auto walked = runtime.walkValue + direction * random.stepSize;
                if (walked < 0.0f) walked = -walked;
                if (walked > 1.0f) walked = 2.0f - walked;
                runtime.walkValue = clampTo (0.0f, 1.0f, walked);
                runtime.target = runtime.walkValue;
            }
            runtime.previous = runtime.target;
        }
        else
        {
            if (changes)
                runtime.target = deterministicRandomUnit (random.seed, nextStep, 0xc8013ea4u);
            runtime.previous = runtime.target;
        }
        runtime.step = nextStep;
    }

    auto normalized = runtime.target;
    if (random.mode == "smoothRandom")
    {
        const auto duration = std::max (0.0001f, random.smoothing);
        auto progress = random.smoothing <= 0.0f ? 1.0f
                                                  : clampTo (0.0f, 1.0f,
                                                      runtime.phase / duration);
        progress = progress * progress * (3.0f - 2.0f * progress);
        normalized = runtime.previous + (runtime.target - runtime.previous) * progress;
    }
    runtime.value = random.minimum
                  + clampTo (0.0f, 1.0f, normalized) * (random.maximum - random.minimum);
    return runtime.value;
}

void InstrumentHostService::emitRandomModulatorActivity()
{
    if (options.emit == nullptr)
        return;
    cv::Array values;
    for (const auto& random : rack->getPerformance().randomModulators)
    {
        const auto found = randomModulatorRuntimes.find (random.randomId);
        cv::Object item;
        setProp (item, "randomId", random.randomId);
        setProp (item, "phase", found != randomModulatorRuntimes.end()
                                      ? found->second.phase : 0.0f);
        setProp (item, "value", found != randomModulatorRuntimes.end()
                                      ? found->second.value : 0.0f);
        setProp (item, "step", found != randomModulatorRuntimes.end()
                                     ? static_cast<std::int64_t> (found->second.step) : -1);
        values.push_back (cv::Value (item));
    }
    cv::Array macros;
    for (const auto& macro : rack->getPerformance().macros)
    {
        cv::Object item;
        setProp (item, "macroId", macro.macroId);
        setProp (item, "value", macro.value);
        macros.push_back (cv::Value (item));
    }
    cv::Object payload;
    setProp (payload, "randomModulators", values);
    setProp (payload, "macros", macros);
    options.emit ("instrumentHostRandomModulatorActivity", cv::Value (payload));
}

void InstrumentHostService::tickRandomModulators()
{
    const auto nowSeconds = cb::counterMs() * 0.001;
    std::vector<std::string> liveIds;
    for (const auto& random : rack->getPerformance().randomModulators)
    {
        liveIds.push_back (random.randomId);
        auto& runtime = randomModulatorRuntimes[random.randomId];
        const auto value = random.enabled
          ? evaluateRandomModulator (random, runtime, nowSeconds) : 0.0f;
        if (! random.enabled)
        {
            runtime = {};
            runtime.lastSeconds = nowSeconds;
        }
        const auto key = modulationSourceKey ("random", random.randomId, 0, 0);
        const auto previous = modulationSourceValues.find (key);
        if (previous == modulationSourceValues.end()
            || std::abs (previous->second - value) > 0.0001f)
            setModulationSourceValue ("random", random.randomId, 0, 0, value);
    }

    for (auto it = randomModulatorRuntimes.begin(); it != randomModulatorRuntimes.end();)
        it = txt::contains (liveIds, it->first) ? std::next (it)
                                         : randomModulatorRuntimes.erase (it);

    if (! liveIds.empty() && nowSeconds - lastRandomModulatorActivitySeconds >= 0.05)
    {
        lastRandomModulatorActivitySeconds = nowSeconds;
        emitRandomModulatorActivity();
    }
}

bool InstrumentHostService::targetParameterExists (const std::string& targetId,
                                                   const std::string& parameterId)
{
    return isVirtualParameterId (parameterId)
             ? virtualParameterExists (targetId, parameterId)
             : resolveParameter (targetId, parameterId) != nullptr;
}

float InstrumentHostService::writeMappedBinding (const ControlBinding& binding, float value01)
{
    // Stepped controls land only on their steps, whoever writes them: a knob, a slider on
    // screen, a scene recall.
    value01 = binding.snap (value01);
    const auto positioned = binding.inverted ? 1.0f - value01 : value01;
    const auto mapped = binding.rangeMin + positioned * (binding.rangeMax - binding.rangeMin);

    if (isVirtualParameterId (binding.parameterId))
    {
        writeTargetBaseValue (binding.partId, binding.parameterId, mapped);
        return mapped;
    }

    if (auto* parameter = resolveParameter (binding.partId, binding.parameterId))
    {
        unused (parameter);
        writeTargetBaseValue (binding.partId, binding.parameterId, mapped, true);
    }
    return mapped;
}

void InstrumentHostService::ensureLibrary()
{
    if (libraryLoaded)
        return;
    libraryLoaded = true;

    createDirectory (options.dataDirectory);

    // A library we could not read is NOT an empty library. Left alone, the first favourite or
    // captured preset after a failed read would write that emptiness over the real one, so the
    // store moves the original aside first and only then starts a new one. If it cannot even be
    // moved, nothing is opened and nothing is written: refusing to save is recoverable, and
    // overwriting somebody's entire curation is not. (LibraryStore.h has the rest of the rules,
    // and the one-time import of an older library->json.)
    const auto opened = libraryStore->open (libraryFile(), legacyLibraryFile(), *library);
    switch (opened.result)
    {
        case LibraryStore::OpenResult::opened:
        case LibraryStore::OpenResult::created:
        case LibraryStore::OpenResult::imported:
            break;

        case LibraryStore::OpenResult::unreadable:
            if (opened.quarantined != fs::path())
                emitError ("The sound library could not be read. It has been set aside as \""
                           + pathText (opened.quarantined.filename()) + "\" and a new one started, so "
                           "nothing in it was overwritten.");
            else
                emitError ("The sound library could not be read, and could not be set aside "
                           "either. Library changes will not be saved until \""
                           + pathText ((fileExists (libraryFile()) ? libraryFile() : legacyLibraryFile()))
                           + "\" is repaired or moved.");
            break;

        case LibraryStore::OpenResult::newerFormat:
            emitError ("The sound library at \"" + pathText (libraryFile()) + "\" was written "
                       "by a newer version of CONspire. It has been left exactly as it is, and changes "
                       "made here will not be saved to it.");
            break;

        case LibraryStore::OpenResult::failed:
            emitError ("The sound library at \"" + pathText (libraryFile()) + "\" could not "
                       "be opened (" + opened.error + "). It has been left as it is, and changes made "
                       "here will not be saved until CONspire is started again.");
            break;
    }

    snapshots = std::make_unique<SnapshotStore> (snapshotDirectory());

    loadSubstitutions();

    if (fileExists (libraryPathsFile()))
    {
        const auto parsed = fromJson (loadFileAsString (libraryPathsFile()));
        if (const auto* arr = arrayOf (prop (parsed, "paths")))
            for (const auto& p : *arr)
                txt::addIfNotAlreadyThere (libraryPaths, textOf (p));
        if (const auto* folders = arrayOf (prop (parsed, "stateFolders")))
            for (const auto& f : *folders)
            {
                StateFolder folder;
                folder.path = textOf (prop (f, "path"));
                folder.ceId = textOf (prop (f, "ceId"));
                folder.pluginName = textOf (prop (f, "plugin"));
                folder.extension = textOf (prop (f, "extension"));
                folder.status = textOf (propOr (f, "status", "refused"));
                folder.detail = textOf (prop (f, "detail"));
                folder.count = intOf (propOr (f, "count", 0));
                // A check interrupted by quitting never finished; it did not pass.
                if (folder.status == "checking")
                {
                    folder.status = "refused";
                    folder.detail = "The test load did not finish. Remove the folder and add it again.";
                }
                if (! folder.path.empty() && ! folder.ceId.empty() && findStateFolder (folder.path) < 0)
                    stateFolders.push_back (folder);
            }
    }

    // The last update's per-plug-in report, so the Library page is not blank after a restart.
    if (const auto stored = fromJson (loadFileAsString (libraryScanReportFile())); stored.isArray())
        for (const auto& row : *arrayOf (stored))
            if (row.isObject())
            {
                libraryScanReport.push_back (row);
                if (const auto candidate = prop (row, "candidate"); candidate.isObject())
                    presetCandidates[textOf (prop (row, "ceId"))] = candidate;
            }
}

void InstrumentHostService::refreshScanReportCounts()
{
    // The report's counts follow the library, so a folder added or removed shows at once.
    for (auto& row : libraryScanReport)
        if (auto* object = objectOf (row))
        {
            const auto ceId = textOf (prop (object, "ceId"));
            int count = 0, files = 0, programs = 0, unavailable = 0;
            for (const auto& record : library->allRecords())
                if (record.targetCeId == ceId
                    && (isVendorPresetSource (record.sourceType) || record.sourceType == "programList"))
                {
                    if (record.missing) { ++unavailable; continue; }
                    ++count;
                    if (record.sourceType == "programList") ++programs; else ++files;
                }
            setProp (*object, "count", count);
            setProp (*object, "files", files);
            setProp (*object, "programs", programs);
            setProp (*object, "unavailable", unavailable);
            const auto candidate = presetCandidates.find (ceId);
            setProp (*object, "candidate", count == 0 && candidate != presetCandidates.end()
                                                ? candidate->second : cv::Value());
        }
    cv::Array rows (libraryScanReport);
    writeTextAtomically (libraryScanReportFile(), toJson (cv::Value (rows)));
}

int InstrumentHostService::findStateFolder (const std::string& path) const
{
    for (int i = 0; i < (int) stateFolders.size(); ++i)
        if (cb::pathFromUtf8 (stateFolders[(size_t) i].path) == cb::pathFromUtf8 (path))
            return i;
    return -1;
}

void InstrumentHostService::saveStateFolders()
{
    const auto saved = updateSharedJsonObject (libraryPathsFile(), [this] (cv::Object& root)
    {
        cv::Array values;
        for (const auto& folder : stateFolders)
        {
            cv::Object f;
            setProp (f, "path", folder.path);
            setProp (f, "ceId", folder.ceId);
            setProp (f, "plugin", folder.pluginName);
            setProp (f, "extension", folder.extension);
            setProp (f, "status", folder.status);
            setProp (f, "detail", folder.detail);
            setProp (f, "count", folder.count);
            values.push_back (cv::Value (f));
        }
        setProp (root, "stateFolders", values);
    });
    if (! saved) emitError ("Could not save the preset folder list.");
}

void InstrumentHostService::indexStateFolder (int index, std::vector<LibraryRecord> records)
{
    if (! isPositiveAndBelow (index, stateFolders.size())) return;
    auto& folder = stateFolders[(size_t) index];
    folder.count = (int) records.size();
    // Scoped to the folder, with its separator, so "Sugar" never claims "Sugar Bytes".
    const auto scope = pathText (cb::pathFromUtf8 (folder.path)) + std::string (1, (char) fs::path::preferred_separator);
    library->mergeVendorScan ("stateFile", std::move (records), scope);
}

void InstrumentHostService::verifyStateFolder (const std::string& path)
{
    const auto index = findStateFolder (path);
    if (index < 0) return;
    const auto folder = stateFolders[(size_t) index];
    const auto conclude = [this, path] (const std::string& status, const std::string& detail)
    {
        const auto at = findStateFolder (path);
        if (at < 0) return;
        stateFolders[(size_t) at].status = status;
        stateFolders[(size_t) at].detail = detail;
        saveStateFolders();
        saveLibrary();
        refreshScanReportCounts();
        emitLibrary (*libraryView);
    };

    PluginClassRecord plugin;
    std::string refusal;
    {
        const std::scoped_lock lock (catalogLock);
        const ModuleRecord* module = nullptr;
        if (const auto* found = findClass (folder.ceId, &module); found != nullptr && module != nullptr)
        {
            plugin = *found;
            if (const auto reason = module->unavailableReason(); ! reason.empty()) refusal = reason;
            else refusal = safeModeRefusal (module->path);
        }
        else refusal = "The plug-in is no longer in the catalogue.";
    }
    if (! refusal.empty()) { conclude ("refused", refusal); return; }
    if (options.instantiate == nullptr || options.applyVstPreset == nullptr)
    {
        conclude ("refused", "Plug-ins cannot be test-loaded in this build.");
        return;
    }

    // Two files that differ, so "two presets, two sounds" can be asked of them.
    auto files = findFilesRecursively (cb::pathFromUtf8 (folder.path), folder.extension);
    if (files.empty()) { conclude ("refused", "There are no ." + folder.extension + " files in it."); return; }
    const auto first = files.front();
    fs::path second;
    // ported: compared by the old framework's SHA-256 of each file; ours by its bytes.
    const auto firstPrint = loadFileAsString (first);
    for (int i = 1; i < std::min ((int) files.size(), 40) && second == fs::path(); ++i)
        if (loadFileAsString (files[(size_t) i]) != firstPrint) second = files[(size_t) i];

    options.instantiate (plugin.descriptionXml, options.sampleRate, options.blockSize,
        [this, token = alive, path, plugin, first, second, conclude]
        (std::unique_ptr<cr::Processor> processor, const std::string& error)
        {
            if (! token->load()) return;
            if (processor == nullptr)
            {
                conclude ("refused", plugin.name + " could not be opened to test the files"
                                     + (! error.empty() ? ": " + error : std::string (".")));
                return;
            }
            try
            {
                // Prepared as a part would be: some plug-ins settle their parameter list only
                // once they are ready to play, and a snapshot taken before that disagrees with
                // the worker about how many parameters there are.
                processor->prepare (options.sampleRate, options.blockSize);
                const auto state = [&processor]
                {
                    return processor->getState();
                };
                const auto values = [&processor]
                {
                    std::vector<float> out;
                    for (auto* parameter : parametersOf (processor.get())) out.push_back (parameter->getValue());
                    return out;
                };
                const auto sameValues = [] (const std::vector<float>& a, const std::vector<float>& b)
                {
                    if (a.size() != b.size()) return false;
                    for (size_t i = 0; i < a.size(); ++i)
                        if (std::abs (a[i] - b[i]) > 1.0e-4f) return false;
                    return true;
                };
                const auto initialState = state();
                const auto initialValues = values();
                if (! options.applyVstPreset (*processor, first))
                {
                    conclude ("refused", plugin.name + " refused " + pathText (first.filename()) + ".");
                    return;
                }
                const auto firstState = state();
                const auto firstValues = values();
                if (firstState == initialState && sameValues (firstValues, initialValues))
                {
                    conclude ("refused", "Loading " + pathText (first.filename()) + " left " + plugin.name
                                         + " as it was, so these are not its presets.");
                    return;
                }
                if (second != fs::path())
                {
                    if (! options.applyVstPreset (*processor, second))
                    {
                        conclude ("refused", plugin.name + " refused " + pathText (second.filename()) + ".");
                        return;
                    }
                    const auto secondState = state();
                    const auto secondValues = values();
                    if (secondState == firstState && sameValues (secondValues, firstValues))
                    {
                        conclude ("refused", pathText (first.filename()) + " and " + pathText (second.filename())
                                             + " made the same sound, so " + plugin.name + " is not reading them.");
                        return;
                    }
                    if (! options.applyVstPreset (*processor, first)
                        || ! (state() == firstState || sameValues (values(), firstValues)))
                    {
                        conclude ("refused", "Loading " + pathText (first.filename()) + " twice gave two different sounds.");
                        return;
                    }
                }
            }
            catch (const std::exception& failure)
            {
                conclude ("refused", plugin.name + " failed while the files were being tested: "
                                     + std::string (failure.what()));
                return;
            }
            catch (...)
            {
                conclude ("refused", plugin.name + " failed while the files were being tested.");
                return;
            }
            processor->release();
            processor.reset();

            const auto at = findStateFolder (path);
            if (at < 0) return;
            const auto& current = stateFolders[(size_t) at];
            indexStateFolder (at, discoverStateFiles (cb::pathFromUtf8 (current.path), current.extension, plugin));
            conclude ("ok", {});
        });
}

std::string InstrumentHostService::recordUnavailableReason (const LibraryRecord& record) const
{
    if (record.type == "rack")
    {
        Performance manifest;
        if (! Performance::fromVar (fromJson (record.rackManifestJson), manifest))
            return "The captured rack manifest is damaged.";

        std::vector<std::string> missing;
        {
            const std::scoped_lock lock (catalogLock);
            for (const auto& part : manifest.parts)
                if (! part.pluginCeId.empty() && findClass (part.pluginCeId) == nullptr)
                    txt::addIfNotAlreadyThere (missing, ! part.pluginName.empty() ? part.pluginName
                                                                               : part.pluginCeId);
        }
        return missing.empty() ? std::string()
                                 : "Missing instruments: " + txt::join (missing, ", ");
    }

    if (record.type == "chain")
    {
        // What makes a chain unloadable is its instrument, not its effects: a missing insert
        // is named at load time and the rest still plays, so flagging the whole record
        // unavailable for one absent reverb would be a lie the library tells before you ask.
        Performance manifest;
        if (! Performance::fromVar (fromJson (record.rackManifestJson), manifest)
            || manifest.parts.empty())
            return "The captured chain is damaged.";

        const auto& source = manifest.parts[0];
        if (source.pluginCeId.empty())
            return "This chain has no instrument.";

        const std::scoped_lock lock (catalogLock);
        const ModuleRecord* module = nullptr;
        if (findClass (source.pluginCeId, &module) == nullptr)
            return "Requires " + (! source.pluginName.empty() ? source.pluginName
                                                                 : source.pluginCeId)
                 + ", which is not in the catalogue.";
        if (module != nullptr)
            if (const auto why = module->unavailableReason(); ! why.empty())
                return "Requires " + source.pluginName + ", whose module is " + why + ".";

        return {};
    }

    // A hardware patch has no class to be missing. What it needs is a synth on a cable, which
    // the library cannot see and must not pretend to: the record is always loadable, and
    // whether the bytes reach anything is reported by the send, not guessed at here.
    if (record.sourceType == "hardwarePatch")
        return record.stateBlobBase64.empty() ? std::string ("The captured patch is empty.")
                                                : std::string();

    if (record.targetCeId.empty())
        return "No installed instrument matches this preset — scan for instruments, then "
               "rescan the library.";

    const ModuleRecord* module = nullptr;
    const std::scoped_lock lock (catalogLock);
    if (findClass (record.targetCeId, &module) == nullptr)
        return "Requires " + (! record.instrument.empty() ? record.instrument : record.targetCeId)
             + ", which is not in the catalogue.";
    if (module != nullptr)
        if (const auto why = module->unavailableReason(); ! why.empty())
            return "Requires " + record.instrument + ", whose module is " + why + ".";

    if (isVendorPresetSource (record.sourceType) && ! fileExists (cb::pathFromUtf8 (record.sourceLocator)))
        return "The preset file is gone: " + record.sourceLocator;

    return {};
}

std::string InstrumentHostService::applyRecordState (cr::Processor& instrument,
                                                      const LibraryRecord& record) const try
{
    if (isVendorPresetSource (record.sourceType))
    {
        if (options.applyVstPreset == nullptr)
            return "Vendor preset loading is not available in this build.";
        if (! options.applyVstPreset (instrument, cb::pathFromUtf8 (record.sourceLocator)))
            return "The plug-in refused this preset: " + record.name;
        return {};
    }

    if (record.sourceType == "programList")
    {
        const auto index = presetProgramIndex (record.sourceLocator);
        if (index < 0 || index >= programCount (instrument))
            // The plug-in changed its list since ingestion; a stale index must refuse, not
            // select whatever now sits at that position.
            return "The plug-in no longer has this program: " + record.name;
        selectProgram (instrument, index);
        return {};
    }

    const auto decoded = cb::fromBase64 (record.stateBlobBase64);
    if (! decoded)
        return "The captured state for " + record.name + " is damaged.";
    instrument.setState (reinterpret_cast<const std::uint8_t*> (decoded->data()), decoded->size());
    return {};
}
catch (const std::exception& error)
{
    return "Could not load " + record.name + ": " + std::string (error.what());
}
catch (...)
{
    return "The plug-in failed while loading " + record.name + ".";
}

std::string InstrumentHostService::substitutionKey (const std::string& pluginCeId,
                                                     const std::string& presetName)
{
    // A newline, because neither a class identifier nor a preset name contains one, and a
    // separator that can appear in either half is a key that collides quietly.
    return pluginCeId + "\n" + presetName;
}

void InstrumentHostService::loadSubstitutions()
{
    substitutions.clear();

    if (! fileExists (substitutionsFile()))
        return;

    const auto parsed = fromJson (loadFileAsString (substitutionsFile()));
    if (const auto* entries = arrayOf (prop (parsed, "substitutions")))
        for (const auto& entry : *entries)
        {
            const auto ceId = textOf (prop (entry, "pluginCeId"));
            const auto preset = textOf (prop (entry, "presetName"));
            const auto chosen = textOf (prop (entry, "recordId"));
            if (! ceId.empty() && ! chosen.empty())
                substitutions[substitutionKey (ceId, preset)] = chosen;
        }
}

bool InstrumentHostService::saveSubstitution (const std::string& changedKey)
{
    const auto found = substitutions.find (changedKey);
    const auto replacement = found != substitutions.end() ? found->second : std::string();
    return updateSharedJsonObject (substitutionsFile(), [&] (cv::Object& root)
    {
        cv::Array entries;
        if (const auto* stored = arrayOf (prop (root, "substitutions")))
            entries = *stored;

        for (int i = (int) entries.size(); --i >= 0;)
            if (substitutionKey (textOf (prop (entries[(size_t) i], "pluginCeId")),
                                 textOf (prop (entries[(size_t) i], "presetName"))) == changedKey)
                entries.erase (entries.begin() + i);

        if (! replacement.empty())
        {
            cv::Object entry;
            setProp (entry, "pluginCeId", txt::upToFirstOccurrenceOf (changedKey, "\n", false, false));
            setProp (entry, "presetName", txt::fromFirstOccurrenceOf (changedKey, "\n", false, false));
            setProp (entry, "recordId", replacement);
            entries.push_back (cv::Value (entry));
        }
        setProp (root, "substitutions", entries);
    });
}

std::vector<InstrumentHostService::AnalysisTask>
InstrumentHostService::analysisBacklog (bool remeasureEverything) const
{
    std::vector<AnalysisTask> tasks;

    for (const auto& record : library->allRecords())
    {
        // Only things a plug-in can be asked to play. A rack is many sounds at once, a hardware
        // patch is bytes going down a cable to a box this process cannot hear, and a chain is
        // its instrument plus effects — measuring the instrument alone would describe something
        // the chain does not sound like, so chains wait for a stage that renders the chain.
        if (record.type != "preset" || record.sourceType == "hardwarePatch")
            continue;
        if (record.missing || record.targetCeId.empty())
            continue;

        // Measured against the bytes it was measured from: a rescan that finds the same content
        // never re-renders it, which is what makes the second run of a 12,000-preset library
        // take no time at all.
        // Tried these exact bytes already — either it measured, or it refused and said why.
        // Both are answers; only "never tried" is a reason to try. Asking for everything to be
        // measured again is how you get another go at a preset that refused.
        if (! remeasureEverything && record.sonicFingerprint == record.fingerprint
            && (record.sonic.measured || ! record.sonicRefusal.empty()))
            continue;

        AnalysisTask task;
        task.recordId = record.recordId;
        task.name = record.name;
        task.targetCeId = record.targetCeId;
        task.sourceType = record.sourceType;
        task.sourceLocator = record.sourceLocator;
        task.stateBlobBase64 = record.stateBlobBase64;
        task.fingerprint = record.fingerprint;

        {
            const std::scoped_lock lock (catalogLock);
            const ModuleRecord* module = nullptr;
            const auto* classRecord = findClass (record.targetCeId, &module);
            if (classRecord == nullptr || module == nullptr
                || ! module->unavailableReason().empty() || ! classRecord->isInstrument)
                continue;   // nothing installed to play it with; not a failure, just not now
            task.descriptionXml = classRecord->descriptionXml;
        }

        tasks.push_back (std::move (task));
    }

    // Grouped by plug-in, because instantiating one is the expensive part and playing its
    // presets afterwards is not: one instance, then every preset it holds, then the next.
    std::stable_sort (tasks.begin(), tasks.end(),
                      [] (const AnalysisTask& a, const AnalysisTask& b)
                      { return a.targetCeId.compare (b.targetCeId) < 0; });
    return tasks;
}

void InstrumentHostService::emitAnalysisProgress (int done, int total, const std::string& what,
                                                  bool running)
{
    if (options.emit == nullptr)
        return;

    cv::Object payload;
    setProp (payload, "done", done);
    setProp (payload, "total", total);
    setProp (payload, "what", what);
    setProp (payload, "running", running);
    options.emit ("instrumentHostAnalysisProgress", cv::Value (payload));
}

void InstrumentHostService::runAnalysisNow (std::vector<AnalysisTask> tasks)
{
    // Everything below runs off the controlling thread. It touches no member the command
    // surface touches: the work list was copied before it started, the findings go back through
    // onControlThread, and the only shared things are the two atomics and the emit hook.
    std::vector<AnalysisFinding> findings;

    // The service can be destroyed while this runs — the plug-in removed from the DAW, the
    // project closed in the middle of Listen. The destructor joins this thread, but what this
    // thread has POSTED is not joined: in the plug-in, onControlThread is a bare callAsync, and
    // the DAW's message loop runs the closure after the service is freed. So nothing posted
    // from here touches `this` without asking the token first, which is what the library
    // scan's `finish` has always done.
    const auto token = alive;

    const auto marshal = [this] (std::function<void()> work)
    {
        if (options.onControlThread != nullptr)
            options.onControlThread (std::move (work));
        else
            work();
    };

    // Waiting on the control thread from here has the mirror-image problem. The destructor
    // runs ON the control thread and blocks in the join, so whatever this thread is waiting
    // for there cannot be delivered until it gives up: closing the plug-in mid-Listen hung
    // before it could crash. A wait therefore gives up when the token goes, and only then —
    // a late answer finds `abandoned` set under the same lock and touches nothing it was given.
    struct ControlThreadWait
    {
        std::mutex mutex;
        std::condition_variable ready;
        bool done = false;        // the control thread answered
        bool abandoned = false;   // this thread stopped waiting; a late answer must do nothing
    };

    const auto waitForControlThread = [token] (ControlThreadWait& wait)
    {
        std::unique_lock lock (wait.mutex);
        while (! wait.done)
        {
            if (! token->load())
            {
                wait.abandoned = true;
                return false;
            }
            wait.ready.wait_for (lock, std::chrono::milliseconds (20));
        }
        return true;
    };

    // The same as marshal, but the caller waits. Applying a preset to a VST3 is a CONTROLLER
    // operation, and the old framework marshalled it to the message thread (ported: the worker's
    // proxy does the same) — so calling it from here and
    // rendering immediately renders the state that was there BEFORE. That is not a
    // hypothetical: against a real plug-in every preset was measured with the previous
    // preset's sound, one whole render behind, and every number was plausible. The stub could
    // never show it, because a plain processor applies its state where it is asked.
    // False when the service went away first and `work` never ran.
    const auto marshalAndWait = [&marshal, &waitForControlThread, token] (std::function<void()> work)
    {
        auto wait = std::make_shared<ControlThreadWait>();

        marshal ([wait, token, work = std::move (work)]
        {
            {
                // `work` holds references into the waiting thread's stack and calls into the
                // service, so it runs only while that thread is provably still waiting.
                const std::scoped_lock lock (wait->mutex);
                if (! wait->abandoned && token->load())
                    work();
                wait->done = true;
            }
            wait->ready.notify_all();
        });

        return waitForControlThread (*wait);
    };

    ProbeSpec spec;

    // Stage B2: the listening happens in a child process where there is a worker to do it in.
    // §17's argument for the out-of-process SCAN applies here with more force, because
    // auditioning does not merely instantiate a plug-in — it drives it through every preset it
    // holds and renders each one. Without a worker this measures in process exactly as before,
    // which is what a test does and what a build shipping no helper falls back to.
    int done = 0;
    const auto total = hostCount (tasks.size());

    std::unique_ptr<SonicAnalysisWorker> worker;
    std::error_code workerError;
    if (options.auditionOutOfProcess && fs::is_regular_file (options.workerExecutable, workerError))
    {
        SonicAnalysisWorker::Options workerOptions;
        workerOptions.workerExecutable = options.workerExecutable;
        workerOptions.jobDirectory = options.dataDirectory / "audition-jobs";
        // A crash or a hang is the one thing somebody browsing needs told about, so the
        // worker's own account of it goes to the same progress line the names go to.
        workerOptions.log = [this, &done, total] (const std::string& line)
                            { emitAnalysisProgress (done, total, line, true); };
        worker = std::make_unique<SonicAnalysisWorker> (std::move (workerOptions));
    }

    emitAnalysisProgress (0, total, "Listening…", true);

    for (size_t i = 0; i < tasks.size();)
    {
        if (analysisStopRequested.load())
            break;

        const auto ceId = tasks[i].targetCeId;

        // One plug-in and every preset it holds is the unit of work: instantiating is the
        // expensive part and playing is not, so an instance is made once and everything it can
        // play is played before the next one exists. That is also exactly one worker process.
        AnalysisJob job;
        job.targetCeId = ceId;
        job.descriptionXml = tasks[i].descriptionXml;
        job.spec = spec;
        if (snapshots != nullptr)
            job.snapshotDirectory = snapshots->getDirectory();

        for (; i < tasks.size() && tasks[i].targetCeId == ceId; ++i)
        {
            const auto& task = tasks[i];
            AnalysisPreset preset;
            preset.recordId = task.recordId;
            preset.fingerprint = task.fingerprint;
            preset.name = task.name;
            preset.sourceType = task.sourceType;
            preset.sourceLocator = task.sourceLocator;
            preset.stateBlobBase64 = task.stateBlobBase64;
            job.presets.push_back (std::move (preset));
        }

        const auto moduleEnd = i;
        const auto nameOf = [&job] (const std::string& recordId)
        {
            for (const auto& preset : job.presets)
                if (preset.recordId == recordId)
                    return preset.name;
            return std::string();
        };

        const auto keep = [&] (const AnalysisFinding& finding)
        {
            findings.push_back (finding);
            ++done;
            if (done % 8 == 0 || done == total)
                emitAnalysisProgress (done, total, nameOf (finding.recordId), true);
        };

        const auto keepGoing = [this] { return ! analysisStopRequested.load(); };

        if (worker != nullptr)
        {
            const auto outcome = worker->run (job, keep, keepGoing);

            if (outcome.moduleFailed)
                emitAnalysisProgress (done, total, "Skipped " + ceId + " — " + outcome.detail, true);

            // Whatever the worker could not reach — a plug-in that never loaded, or the tail of
            // a job it gave up on — is counted as gone through so the bar reaches its end. The
            // records themselves are untouched, which is what lets a later run try them again.
            if (keepGoing())
                done = hostCount (moduleEnd);
            continue;
        }

        // No worker: measure here, which is what a test does. The instance still comes through
        // the same hook everything else uses, so it lands wherever the host puts it — the
        // message thread in the app — and this thread waits for it rather than making one.
        std::unique_ptr<cr::Processor> instrument;
        std::string instantiationError;

        if (options.instantiate == nullptr)
        {
            instantiationError = "no instantiator";
        }
        else
        {
            // The live worker's handshake answers on the message thread, so this is the same
            // wait as marshalAndWait's and gives up the same way. An instance that arrives
            // after this thread stopped waiting stays in `answer` and goes with the callback,
            // on the thread that delivered it.
            struct Instantiation : ControlThreadWait
            {
                std::unique_ptr<cr::Processor> made;
                std::string error;
            };
            auto answer = std::make_shared<Instantiation>();

            options.instantiate (job.descriptionXml, spec.sampleRate, spec.blockSize,
                [answer] (std::unique_ptr<cr::Processor> made, const std::string& error)
                {
                    {
                        const std::scoped_lock lock (answer->mutex);
                        answer->made = std::move (made);
                        answer->error = error;
                        answer->done = true;
                    }
                    answer->ready.notify_all();
                });

            if (waitForControlThread (*answer))
            {
                instrument = std::move (answer->made);
                instantiationError = answer->error;
            }
            else
            {
                instantiationError = "stopped";
            }
        }

        if (instrument == nullptr)
        {
            // A plug-in that will not load is not a reason to stop, and it is not a reason to
            // mark its presets unmeasurable either: every other plug-in's presets are still
            // measurable, and these can be tried again the day it loads.
            done = hostCount (moduleEnd);
            emitAnalysisProgress (done, total,
                                  "Skipped " + ceId + (instantiationError.empty()
                                                         ? std::string() : " — " + instantiationError),
                                  true);
            continue;
        }

        // Applying a preset to a VST3 is a CONTROLLER operation, and the old framework marshalled
        // it to the message thread (ported: the worker's proxy does the same) — so calling it from here and rendering immediately renders the state
        // that was there BEFORE. That is not a hypothetical: against a real plug-in every preset
        // was measured with the previous preset's sound, one whole render behind, and every
        // number was plausible. The stub could never show it, because a plain processor
        // applies its state where it is asked. The worker above has no such problem — over
        // there, everything is already on the one thread.
        // ported: the auditioner drives an AuditionTarget; the rack's processor is one through
        // ProcessorAuditionTarget, and applyRecordState is given the processor behind it.
        ProcessorAuditionTarget target (*instrument);
        const auto applyState = [this, &marshalAndWait] (AuditionTarget& driven,
                                                         const AnalysisPreset& preset)
        {
            auto& processor = static_cast<ProcessorAuditionTarget&> (driven).processor;
            LibraryRecord asRecord;
            asRecord.name = preset.name;
            asRecord.sourceType = preset.sourceType;
            asRecord.sourceLocator = preset.sourceLocator;
            asRecord.stateBlobBase64 = preset.stateBlobBase64;

            std::string refusal;
            if (! marshalAndWait ([&] { refusal = applyRecordState (processor, asRecord); }))
                return std::string ("stopped");
            return refusal;
        };

        // ported: measurePresets kept each loud render in a store it opened on
        // job.snapshotDirectory; the caller hands that in now (SonicAnalysisJob.h, KeepRender).
        KeepRender keepRender;
        if (! job.snapshotDirectory.empty())
            keepRender = [store = std::make_shared<SnapshotStore> (job.snapshotDirectory)]
                         (const AnalysisPreset& preset, const ProbeRender& loud, bool silent)
            {
                const auto key = snapshotKeyFor (preset.fingerprint, preset.recordId);
                if (silent) { store->remove (key); return; }
                cr::AudioBuffer audio (loud.audio.getNumChannels(), loud.audio.getNumSamples());
                for (int c = 0; c < audio.channels(); ++c)
                    std::copy (loud.audio.channels[(size_t) c].begin(), loud.audio.channels[(size_t) c].end(), audio.channel (c));
                store->put (key, audio, loud.sampleRate);
            };

        measurePresets (job, target, applyState,
            [&keep] (const AnalysisEvent& event)
            {
                if (event.kind == AnalysisEvent::Kind::finding)
                    keep (event.finding);
            },
            keepGoing, keepRender);

        // Handing the instance back is the other thing that must not happen here: a plug-in
        // expects to be destroyed where it was made. Shared rather than unique only because a
        // std::function has to be copyable — nothing else ever holds a second reference.
        marshal ([held = std::shared_ptr<cr::Processor> (std::move (instrument))]
                 { (void) held; });
    }

    const auto cancelled = analysisStopRequested.load();

    marshal ([this, token, findings = std::move (findings), done, total, cancelled]
    {
        // Run whenever the control thread gets to it, which in the plug-in can be after the
        // service that posted it is gone. The findings go with it: a record without its stamp
        // is simply measured again by the next run.
        if (! token->load())
            return;

        int measured = 0;
        for (const auto& finding : findings)
        {
            if (finding.problem.empty())
                ++measured;

            if (auto* record = library->edit (finding.recordId, LibraryChanges::sonic))
            {
                record->sonic = finding.profile;
                // The bytes that were ATTEMPTED, whether or not they yielded anything. A preset
                // that crashed the plug-in is stamped exactly like one that measured, because
                // the point of the stamp is that the next run does not walk into it again.
                record->sonicFingerprint = finding.fingerprint;
                record->sonicRefusal = finding.problem;
            }
        }

        if (! findings.empty())
            saveLibrary();

        // A cache, and it behaves like one. Least recently heard goes first, and a snapshot
        // that goes takes nothing with it: the record, its measurements and its rating stay,
        // and browsing it falls back to loading the plug-in the slow way.
        if (snapshots != nullptr)
            snapshots->sweep (snapshotBudgetBytes);

        analysisBusy = false;
        emitAnalysisProgress (done, total,
                              cancelled ? "Stopped." : "Done — " + std::to_string (measured)
                                                         + " measured.",
                              false);
        emitLibrary (*libraryView);
    });
}

void InstrumentHostService::emitAudition (const std::string& recordId, const std::string& stage,
                                          const std::string& detail)
{
    if (options.emit == nullptr)
        return;

    cv::Object payload;
    setProp (payload, "recordId", recordId);
    setProp (payload, "stage", stage);      // "snapshot" | "loading" | "live" | "silent" | "stopped"
    setProp (payload, "detail", detail);
    setProp (payload, "phrase", auditionPhraseMode);
    setProp (payload, "bars", auditionBars);
    options.emit ("instrumentHostAudition", cv::Value (payload));
}

/** The audition phrase as (interval above the root, start in ms) pairs. One list for the load
    audition and the browser's preview, so they cannot drift into two different tests. */
std::vector<std::pair<int, double>> auditionPhraseNotes (const PresetAuditionSettings& settings)
{
    std::vector<std::pair<int, double>> notes;
    const auto stepMs = (double) settings.noteLengthMs + (double) settings.gapMs;

    if (settings.phrase == "single")
    {
        notes.push_back ({ 0, 0.0 });
    }
    else if (settings.phrase == "chord")
    {
        for (const auto interval : { 0, 4, 7 })
            notes.push_back ({ interval, 0.0 });
    }
    else if (settings.phrase == "scale")
    {
        static constexpr int intervals[] { 0, 2, 4, 5, 7, 9, 11, 12 };
        for (int i = 0; i < (int) std::size (intervals); ++i)
            notes.push_back ({ intervals[i], (double) i * stepMs });
    }
    else
    {
        // A short register-spanning phrase reveals attack, sustain and release without
        // making somebody listen to a whole demo every time they press Down.
        static constexpr int intervals[] { 0, 7, 12, 7, 4, 5, 0 };
        for (int i = 0; i < (int) std::size (intervals); ++i)
            notes.push_back ({ intervals[i], (double) i * stepMs });
    }
    return notes;
}

std::vector<RecentNote> InstrumentHostService::auditionPhrase() const
{
    std::vector<RecentNote> out;

    if (auditionPhraseMode == "recent")
    {
        const auto& transport = rack->getEngine().getTransport();
        out = recentPlay.phrase (nowBeats(), auditionBars, transport.barLengthPpq());
        if (! out.empty())
            return out;
        // Nothing played yet is not a reason to make no sound: fall through to the single note,
        // which is what a browser with nothing to go on should do.
    }

    // Otherwise the audition settings: the same phrase, root, velocity and note lengths the
    // load audition plays, so a preview and a load sound like the same test.
    const auto& settings = rack->getPerformance().presetAudition;
    const auto beatsPerMs = rack->getEngine().getTransport().getTempo() / 60000.0;
    for (const auto& [interval, atMs] : auditionPhraseNotes (settings))
    {
        const auto note = clampTo (0, 127, settings.rootNote + interval);
        out.push_back ({ atMs * beatsPerMs,
                   cm::MidiMessage::noteOn (1, note, (std::uint8_t) clampTo (1, 127, settings.velocity)) });
        out.push_back ({ (atMs + settings.noteLengthMs) * beatsPerMs, cm::MidiMessage::noteOff (1, note) });
    }
    return out;
}

double InstrumentHostService::nowBeats() const
{
    const auto& transport = rack->getEngine().getTransport();
    if (transport.isPlaying())
        return transport.getPositionPpq();

    // Parked, so free-count from the same tempo — the convention the arpeggiator and the
    // pattern lanes already share, so a phrase captured with the transport stopped still lines
    // up with one captured while it rolls.
    return (cb::counterMs() * 0.001 - freeRunEpoch)
             * transport.getTempo() / 60.0;
}

void InstrumentHostService::playPhrase (const std::string& partId)
{
    if (! audioRunning)
        return;

    const auto phrase = auditionPhrase();
    if (phrase.empty())
        return;

    // Beats to seconds against the current tempo, stamped forward from now. Anything already
    // sounding on this part is released first: an audition that stacks on top of the last one
    // is a mess by the third preset.
    const auto secondsPerBeat = 60.0 / std::max (20.0, rack->getEngine().getTransport().getTempo());
    perf::MidiMessageSequence events;
    for (const auto& note : phrase)
        events.addEvent (perf::MidiMessage (note.message.getRawData(), note.message.getRawDataSize(),
                                            0.02 + note.beat * secondsPerBeat));
    rack->getEngine().setAuditionPhrase (std::move (events));

    (void) partId;   // the phrase enters where the keyboard does, so zones and the chain apply
}

std::string InstrumentHostService::beginAudition (const LibraryRecord& record,
                                                   const std::string& partId)
{
    rack->getEngine().setAuditionPhrase ({});
    referencePlayback.clear();
    rack->setAuditionTarget (partId);
    auditioningRecordId = record.recordId;

    if (snapshots == nullptr)
        return "loading";

    auto snapshot = snapshots->get (snapshotKeyFor (record.fingerprint, record.recordId));
    if (snapshot.frames() == 0)
        // Not a failure. This is the ordinary case for anything the auditioner has not reached
        // or whose snapshot was swept, and it degrades to exactly the old behaviour: load the
        // plug-in and wait. "loading" rather than "live", because nothing is sounding yet and
        // an indicator that says otherwise is lying for as long as the plug-in takes.
        return "loading";

    rack->getAuditionPlayer().start (std::move (snapshot),
                                    (double) SnapshotStore::snapshotSampleRate);
    return "snapshot";
}

void InstrumentHostService::handOffAudition (const std::string& partId)
{
    if (auditioningRecordId.empty() || rack->getAuditionTarget() != partId)
        return;

    // The real thing has arrived. The snapshot fades rather than cuts, and the phrase goes in
    // behind it — which is the whole point of the rolling capture: you hear the new sound
    // playing the line you were just playing, not a middle C.
    rack->getAuditionPlayer().stop();
    playPhrase (partId);
    emitAudition (auditioningRecordId, "live",
                  auditionPhraseMode == "recent" ? "Playing your last " + std::to_string (auditionBars)
                                                     + " bars."
                                                 : std::string ("Playing the audition phrase."));
    auditioningRecordId.clear();
}

std::string InstrumentHostService::applyStateBlob (cr::Processor& instrument,
                                                    const std::string& base64)
{
    const auto decoded = cb::fromBase64 (base64);
    if (! decoded)
        return "That saved state could not be read back.";
    instrument.setState (reinterpret_cast<const std::uint8_t*> (decoded->data()), decoded->size());
    return {};
}

std::vector<InstrumentHostService::ParameterReading>
InstrumentHostService::readParameters (cr::Processor& instrument)
{
    std::vector<ParameterReading> out;
    const auto inventory = describeParameters (instrument);
    const auto parameters = parametersOf (instrument);

    for (const auto& descriptor : inventory.descriptors)
    {
        if (! isPositiveAndBelow (descriptor.index, parameters.size()))
            continue;
        auto* parameter = parameters[(size_t) descriptor.index];
        out.push_back (ParameterReading { descriptor.definitionId, descriptor.name,
                   parameter->getCurrentValueAsText(), parameter->getValue() });
    }

    return out;
}

std::string InstrumentHostService::versionTargetPart (const cv::Value& payload) const
{
    const auto named = textOf (prop (payload, "partId"));
    return ! named.empty() ? named : rack->getPerformance().focusedPartId;
}

std::string InstrumentHostService::sampleMorph (const std::string& partId)
{
    const auto* part = rack->getPerformance().findPart (partId);
    if (part == nullptr || ! part->hasMorph())
        return "That part has no morph.";

    auto* instrument = rack->getInstrument (partId);
    if (instrument == nullptr)
        return "Load the instrument first — a morph is read through the plug-in that "
               "understands both sounds.";

    ensureLibrary();
    const auto* a = library->find (part->morphRecordIdA);
    const auto* b = library->find (part->morphRecordIdB);
    if (a == nullptr || b == nullptr)
        return "One end of the morph is no longer in the library: "
               + (a == nullptr ? part->morphNameA : part->morphNameB);
    if (a->targetCeId != part->pluginCeId || b->targetCeId != part->pluginCeId)
        return "The morph was made for another plug-in.";

    // Same shape as diffVersions: apply, read, apply, read, put back. What was on the part
    // when you asked is what is on it afterwards — reading the ends is not a change.
    const auto before = instrument->getState();

    MorphSample sampled;
    auto refusal = applyRecordState (*instrument, *a);
    if (refusal.empty())
    {
        sampled.a = readParameters (*instrument);
        refusal = applyRecordState (*instrument, *b);
    }
    if (refusal.empty())
        sampled.b = readParameters (*instrument);

    instrument->setState (before.data(), before.size());

    if (! refusal.empty())
        return refusal;

    morphSamples[partId] = std::move (sampled);
    return {};
}

void InstrumentHostService::applyMorphAmount (const std::string& partId, float amount)
{
    if (! rack->setPartMorphAmount (partId, amount))
        return;

    // The amount is remembered whether or not it can be heard yet: a macro turned while the
    // instrument is still loading is a position, and the part takes it up on the next turn
    // once the plug-in is there. The refusal is state, not a burst of errors per tick.
    if (morphSamples.find (partId) == morphSamples.end())
    {
        // Sampling loads both sounds into the plug-in and puts the old one back. A macro riding
        // the morph calls this thirty times a second, so after a refusal it is tried again no
        // sooner than a second later (setting the morph's ends clears the wait).
        const auto now = cb::counterMs();
        if (const auto wait = morphRetryAtMs.find (partId); wait != morphRetryAtMs.end() && now < wait->second)
            return;
        if (const auto refusal = sampleMorph (partId); ! refusal.empty())
        {
            morphRefusals[partId] = refusal;
            morphRetryAtMs[partId] = now + 1000.0;
            return;
        }
    }
    morphRefusals.erase (partId);
    morphRetryAtMs.erase (partId);

    const auto clamped = clampTo (0.0f, 1.0f, amount);
    const auto& sample = morphSamples[partId];
    for (int i = 0; i < (int) sample.a.size() && i < (int) sample.b.size(); ++i)
    {
        const auto& a = sample.a[i];
        const auto& b = sample.b[i];
        // A parameter the two ends agree on is not part of the morph. Leaving it alone is
        // what lets you nudge the filter by hand while a macro rides the pair underneath.
        if (a.definitionId != b.definitionId || approximatelyEqual (a.value, b.value))
            continue;
        writeTargetValueRaw (partId, a.definitionId, a.value + clamped * (b.value - a.value));
    }
}

cv::Value InstrumentHostService::morphProjection (const RackPart& part, float amount) const
{
    if (! part.hasMorph())
        return {};

    cv::Object obj;
    setProp (obj, "recordIdA", part.morphRecordIdA);
    setProp (obj, "nameA", part.morphNameA);
    setProp (obj, "recordIdB", part.morphRecordIdB);
    setProp (obj, "nameB", part.morphNameB);
    setProp (obj, "amount", amount);
    // "Live" is the honest word: the pair exists either way, but it only moves the sound
    // when the plug-in is here to move. The refusal names why not, when there is a why.
    setProp (obj, "live", rack->partHasInstrument (part.partId));
    if (const auto found = morphRefusals.find (part.partId); found != morphRefusals.end())
        setProp (obj, "refusal", found->second);
    return cv::Value (obj);
}

void InstrumentHostService::handleRecordingSelection(const cv::Value& payload, bool play)
{
    // ported: `answer` was the object `result` shared; one value now, the same thing.
    cv::Value result = cv::Object();
    auto& answer = result;
    setProp (answer, "requestId", prop (payload, "requestId"));
    const auto encoded = textOf (prop (payload, "samples"));
    const int channels = intOf (propOr (payload, "channels", 0));
    constexpr int rate = 44100, maxFrames = 12 * rate;
    std::optional<std::string> bytes;
    const ScopeGuard reply { [&] {
        if (options.emit) options.emit("instrumentHostRecordingMatches",result);
    }};
    if (channels < 1 || channels > 2 || (int) encoded.length() > maxFrames*6
        || !(bytes = cb::fromBase64(encoded)) || bytes->size() % (size_t) (2*channels) != 0)
    {
        setProp (answer, "error", "The selected audio could not be read.");
        return;
    }
    const int frames = (int)(bytes->size() / (size_t) (2*channels));
    const int off = intOf (propOr (payload, "releaseFrame", 0));
    if (frames < rate/10 || frames > maxFrames || off < 1 || off >= frames)
    {
        setProp (answer, "error", "Select between 0.1 and 12 seconds and place the release within it.");
        return;
    }
    ProbeRender render;
    render.sampleRate = rate;
    render.noteOffSample = off;
    render.audio.channels.assign ((size_t) channels, std::vector<float> ((size_t) frames, 0.0f));
    const auto* data = reinterpret_cast<const std::uint8_t*>(bytes->data());
    for (int ch=0; ch<channels; ++ch)
    {
        auto* out = render.audio.channels[(size_t) ch].data();
        for (int frame=0; frame<frames; ++frame)
        {
            const auto* sample = data + (frame*channels+ch)*2;   // 16-bit little-endian
            out[frame] = (float) (std::int16_t) (sample[0] | (sample[1] << 8)) / 32768.f;
        }
    }
    if (play)
    {
        const auto next = textOf (prop (payload, "nextRecordId"));
        if (! next.empty())
        {
            ensureLibrary();
            const auto* record = library->find(next);
            auto clip = record && snapshots ? snapshots->get(snapshotKeyFor(record->fingerprint,next))
                                            : cr::AudioBuffer();
            if (clip.frames() < 2)
            {
                setProp (answer, "error", "This sound has no audition snapshot. Measure it again to preview it.");
                return;
            }
            const int gap = rate/5;
            const double step = (double)SnapshotStore::snapshotSampleRate/rate;
            const int length = (int)((clip.frames()-1)/step);
            for (auto& channel : render.audio.channels)
                channel.resize ((size_t) (frames+gap+length), 0.0f);   // the gap stays silent
            for (int ch=0; ch<channels; ++ch)
            {
                auto* dest = render.audio.channels[(size_t) ch].data() + frames + gap;
                const auto* src = clip.channel(std::min(ch,clip.channels()-1));
                for (int i=0;i<length;++i)
                {
                    const double pos = i*step;
                    const int lo = (int)pos;
                    dest[i] = src[lo]+(float)(pos-lo)*(src[lo+1]-src[lo]);
                }
            }
        }
        auditioningRecordId.clear();
        referencePlayback = textOf (prop (payload, "requestId"));
        rack->setAuditionTarget(rack->getPerformance().focusedPartId);
        cr::AudioBuffer heard (channels, (int) render.audio.channels.front().size());
        for (int ch=0; ch<channels; ++ch)
            std::copy (render.audio.channels[(size_t) ch].begin(), render.audio.channels[(size_t) ch].end(), heard.channel (ch));
        rack->getAuditionPlayer().start(std::move(heard),rate);
        return;
    }
    ProbeSpec spec;
    spec.sampleRate = rate;
    spec.holdSeconds = off/(double)rate;
    spec.tailSeconds = (frames-off)/(double)rate;
    const auto profile = analyseProbe(render,{},spec);
    if (profile.silent)
    {
        setProp (answer, "error", "The selected audio is silent.");
        return;
    }
    ensureLibrary();
    const auto available = libraryAvailability();
    // The instruments are listed once, under the lock: a scan on its thread may be rewriting the
    // catalogue while the sounds below are compared.
    std::set<std::string> instruments;
    {
        const std::scoped_lock lock (catalogLock);
        for (const auto& module : catalog->allModules())
            for (const auto& cls : module.classes)
                if (cls.isInstrument) instruments.insert (cls.ceId);
    }
    const auto eligible = [&](const LibraryRecord& record) {
        if (record.hidden || record.type != "preset" || !available(record)) return false;
        return instruments.count (record.targetCeId) != 0;
    };
    setProp (answer, "matches", matchesToVar(nearestSounds(*library,profile,12,eligible,{},false),profile,false));
}

cv::Array InstrumentHostService::matchesToVar (const std::vector<SoundMatch>& matches,
                                                            const SonicProfile& to, bool includeDynamics) const
{
    cv::Array out;
    for (const auto& match : matches)
    {
        cv::Object m;
        setProp (m, "recordId", match.record->recordId);
        setProp (m, "name", match.record->name);
        setProp (m, "instrument", match.record->instrument);
        setProp (m, "sourceType", match.record->sourceType);
        setProp (m, "distance", match.distance);
        // A percentage is what a person reads; the distance is what it was computed from, and
        // both are here so the number can be argued with.
        setProp (m, "percent", roundToInt (100.0f * (1.0f - match.distance)));

        cv::Array axes;
        for (const auto& [axis, delta] : sonicDifferences (to, match.record->sonic, includeDynamics))
        {
            cv::Object a;
            setProp (a, "axis", axis);
            setProp (a, "delta", delta);
            axes.push_back (cv::Value (a));
        }
        setProp (m, "axes", axes);
        out.push_back (cv::Value (m));
    }
    return out;
}

surface::BrowseSurface InstrumentHostService::browseSurface() const
{
    surface::BrowseSurface out;

    // The owner's own described controller wins over an authored profile, exactly as the
    // drawing does — describing one is something you only do when the authored profile is not
    // your device.
    ctrl49::SurfaceCapabilities capabilities;
    if (! userSurfaceName.empty())
    {
        capabilities = userSurfaceCapabilities;
    }
    else
    {
        const auto& registry = ctrl49::SurfaceProfileRegistry::instance();
        for (const auto& id : registry.profileIds())
            if (const auto* profile = registry.find (id); profile != nullptr)
            {
                capabilities = profile->capabilities;
                break;
            }
    }

    out.encoders = capabilities.encoders;
    out.pads = capabilities.pads;
    out.hasDisplay = capabilities.hasDisplay;
    out.displayColumns = capabilities.displayColumns;
    // Eight, because that is what the transport turned out to be: the browser rides the knob
    // page's eight labelled slots (Ctrl49RackDisplay's browseSlotViews), so eight rows is what
    // a screen with a display can actually show rather than a conservative guess at it. A
    // profile with no display still gets none, and every function in SurfaceBrowse.h handles
    // that by refusing rather than by inventing.
    out.displayRows = capabilities.hasDisplay ? 8 : 0;
    return out;
}

std::vector<surface::BrowseFacet> InstrumentHostService::browseFacets() const
{
    // The library's own facet values, in the order the browser already ranks them, never a
    // vocabulary invented for the hardware. An encoder turning through "Pad, Bass, Lead" is
    // turning through what this library actually holds.
    const auto facets = libraryFacets (*library, *libraryView, libraryAvailability());
    const std::pair<const char*, const std::vector<LibraryFacetValue>*> wanted[] {
        { "TYPE",       &facets.categories },
        { "CHARACTER",  &facets.tags },
        { "INSTRUMENT", &facets.instruments },
        { "MAKER",      &facets.manufacturers },
        { "SOURCE",     &facets.sources },
    };

    std::vector<surface::BrowseFacet> out;
    for (const auto& [label, values] : wanted)
    {
        if (values->empty())
            continue;

        surface::BrowseFacet facet;
        facet.label = label;
        for (const auto& value : *values)
        {
            if (facet.selected < 0 && value.selected)
                facet.selected = (int) facet.values.size();
            facet.values.push_back (value.value);
        }
        out.push_back (std::move (facet));
    }
    return out;
}

std::vector<surface::BrowseEntry> InstrumentHostService::browseResults() const
{
    std::vector<surface::BrowseEntry> out;
    for (const auto* record : searchLibrary (*library, *libraryView, libraryAvailability()))
    {
        surface::BrowseEntry entry;
        entry.name = record->name;
        entry.detail = txt::toUpperCase ((record->type == "rack" ? std::string ("RACK")
                        : record->type == "chain" ? std::string ("CHAIN")
                        : record->sourceType == "hardwarePatch"
                            ? "HW · " + record->instrument
                            : record->instrument));
        entry.available = recordUnavailableReason (*record).empty();
        entry.instant = snapshots != nullptr
                          && snapshots->has (snapshotKeyFor (record->fingerprint, record->recordId));
        out.push_back (std::move (entry));
    }
    return out;
}

void InstrumentHostService::emitSurfaceBrowse()
{
    if (options.emit == nullptr)
        return;

    const auto hardware = browseSurface();
    const auto facets = browseFacets();
    const auto results = browseResults();
    const auto total = (int) results.size();

    browseCursor = surface::browseScroll (browseCursor, 0, total,
                                          std::max (1, hardware.displayRows));

    auto strings = [] (const std::vector<std::string>& values)
    {
        cv::Array out;
        for (const auto& value : values) out.push_back (std::string (value));
        return out;
    };

    cv::Array rows;
    const auto window = surface::browseWindow (results, browseCursor, hardware.displayRows);
    for (int i = 0; i < (int) window.size(); ++i)
    {
        cv::Object row;
        setProp (row, "name", std::string (surface::fitToColumns (window[(size_t) i].name,
                                                                          hardware.displayColumns)));
        setProp (row, "detail", std::string (window[(size_t) i].detail));
        setProp (row, "current", browseCursor.firstVisible + i == browseCursor.index);
        setProp (row, "available", window[(size_t) i].available);
        setProp (row, "instant", window[(size_t) i].instant);
        rows.push_back (cv::Value (row));
    }

    cv::Array knobs;
    for (const auto& knob : surface::assignBrowseEncoders (hardware, facets, total,
                                                            browseCursor.index))
    {
        cv::Object k;
        setProp (k, "role", std::string (knob.role));
        setProp (k, "label", std::string (knob.label));
        setProp (k, "value", std::string (knob.value));
        knobs.push_back (cv::Value (k));
    }

    cv::Array pads;
    for (const auto& pad : surface::assignBrowsePads (hardware, results))
    {
        cv::Object p;
        setProp (p, "name", std::string (surface::fitToColumns (pad.name, 12)));
        setProp (p, "available", pad.available);
        pads.push_back (cv::Value (p));
    }

    cv::Object root;
    setProp (root, "browsing", surfaceBrowsing);
    setProp (root, "title", std::string (surface::browseTitle (facets, browseCursor.index,
                                                                       total)));
    setProp (root, "rows", rows);
    setProp (root, "encoders", knobs);
    setProp (root, "pads", pads);
    setProp (root, "index", browseCursor.index);
    setProp (root, "total", total);
    setProp (root, "limitations", std::string (surface::browseLimitations (hardware, (int) facets.size())));

    cv::Object caps;
    setProp (caps, "encoders", hardware.encoders);
    setProp (caps, "pads", hardware.pads);
    setProp (caps, "hasDisplay", hardware.hasDisplay);
    setProp (caps, "displayRows", hardware.displayRows);
    setProp (caps, "displayColumns", hardware.displayColumns);
    setProp (root, "surface", cv::Value (caps));

    (void) strings;
    options.emit ("instrumentHostSurfaceBrowse", cv::Value (root));
}


} // namespace conspire::host
