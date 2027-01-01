// HostService_4.cpp — InstrumentHostService, range 4 (CE/hostage/PORTING.md, "The ranges"): the
// old InstrumentHostService.cpp lines 8977–13056. handleCommand's groups K (library) and L
// (modules), then the part presets, session restore and recovery, editors, line check, input
// learn, interface connections, feedback finder, talkback, audio devices and preferences, the
// loopback probe, MIDI outputs and port learn.

#include <chrono>
#include "HostServiceAll.h"
#include "Ctrl49MacEndpoints.h"   // isCtrl49MacControlInput, macOS only
#include <array>
#include <limits>
#include <thread>

#include <fstream>

namespace conspire::host
{

// -- range 4's own helpers (ported: what the old framework's types did for these lines) -------
namespace
{
/** A processor's state as the base64 the rack keeps blobs in (cb::toBase64, as cr::RackHost
    writes them). Ported: the old framework's Base64 and byte-block encodings. */
std::string blobToBase64 (const std::vector<std::uint8_t>& bytes)
{
    return cb::toBase64 (std::string_view (reinterpret_cast<const char*> (bytes.data()), bytes.size()));
}

/** The bytes of a base64 blob, or nothing when it does not decode. */
std::optional<std::vector<std::uint8_t>> blobFromBase64 (std::string_view text)
{
    const auto decoded = cb::fromBase64 (text);
    if (! decoded) return std::nullopt;
    return std::vector<std::uint8_t> (decoded->begin(), decoded->end());
}

/** A processor's parameters: its cr::ParameterOwner's, or none (ported: the old processor's
    getParameters()). */
std::vector<cr::Parameter*> processorParameters (cr::Processor& processor)
{
    if (auto* owner = dynamic_cast<cr::ParameterOwner*> (&processor))
        return owner->getParameters();
    return {};
}

void restoreProcessorState (cr::Processor& processor, const std::vector<std::uint8_t>& state)
{
    processor.setState (state.data(), state.size());
}

/** FNV-1a 64 of a text, as hex: a record's fingerprint (ported: the old framework's 64-bit
    string hash, so a fingerprint made here differs from one the old program made). */
/** Ported: the old File's deleteFile() and createDirectory(); failures are what they were,
    ignored by every caller here. */
bool deleteFileQuietly (const fs::path& file)
{
    std::error_code error;
    return fs::remove (file, error);
}

bool createDirectoryQuietly (const fs::path& folder)
{
    std::error_code error;
    if (folder.empty()) return false;
    fs::create_directories (folder, error);
    return fs::is_directory (folder, error);
}

std::string fingerprintOf (std::string_view text)
{
    std::uint64_t hash = 14695981039346656037ull;
    for (const auto c : text) { hash ^= static_cast<std::uint8_t> (c); hash *= 1099511628211ull; }
    return txt::toHexString (static_cast<long long> (hash));
}

/** Reads, mutates and atomically replaces one shared JSON object under process-wide locks.
    Missing files start as an empty object; malformed files are refused and left untouched.
    Ported from CE/src/SharedJsonFile.h (ranges 2 and 5 call it too, each from its own file):
    the lock's name hashes the path with FNV-1a now. */
bool updateSharedJsonObject (const fs::path& file, const std::function<void (cv::Object&)>& mutation)
{
    static std::mutex inProcessMutex;
    const std::scoped_lock inProcessGuard (inProcessMutex);

    auto path = pathText (file);
   #if defined (_WIN32)
    path = txt::toLowerCase (path);
   #endif
    cb::ProcessLock lock ("CONspireJson-" + fingerprintOf (path));
    if (! lock.enter (1000))
        return false;

    cv::Value root;
    if (fileExists (file))
    {
        const auto text = loadFileAsString (file);
        if (text.empty()) return false;
        try { root = cv::parse (text); } catch (...) { return false; }
        if (! root.isObject()) return false;
    }
    else
    {
        root = cv::Value (cv::Object());
    }

    mutation (*objectOf (root));
    return writeTextAtomically (file, toJson (root));
}
} // namespace

bool InstrumentHostService::handleLibraryCommands (const std::string& cmd, const cv::Value& payload)
{

    if (cmd == "getLibrary")
    {
        ensureLibrary();
        const auto query = libraryQueryFromVar (payload);
        const auto consumer = textOf (prop (payload, "consumer"));
        // Both capped, so that adding them (here and in emitLibrary) cannot overflow an int.
        const auto offset = clampTo (0, 1000000000, intOf (propOr (payload, "offset", 0)));
        const auto limit = clampTo (0, 1000000000, intOf (propOr (payload, "limit", 0)));
        // Background consumers (for example Setlist's rack picker) must not replace the
        // Sounds browser's remembered view. They receive the same payload, tagged so the web
        // store can route it to a separate cache.
        if (consumer.empty())
        {
            // A first page starts the view over; a later one extends how far it reaches.
            if (offset == 0)
                libraryViewLimit = limit;
            else if (libraryViewLimit > 0)
                libraryViewLimit = limit > 0 ? std::max (libraryViewLimit, offset + limit) : 0;
            *libraryView = query;
        }
        emitLibrary (query, consumer, offset, limit);
        return true;
    }

    if (cmd == "browseOnSurface")
    {
        ensureLibrary();
        // Off until asked for: a surface that becomes a browser under somebody's hands is a
        // surface that stopped doing what they had it doing.
        surfaceBrowsing = objectOf (payload) != nullptr
                            && objectOf (payload)->contains ("on")
                              ? boolOf (prop (payload, "on")): ! surfaceBrowsing;
        browseCursor = {};
        emitSurfaceBrowse();
        return true;
    }

    if (cmd == "setControlScreenSkin")
    {
        const auto id = propOr (payload, "skin", -1);
        if ((! id.isInt() && ! id.isDouble())
            || ! isPositiveAndBelow (doubleOf (id), (double) numControlSkins)
            || doubleOf (id) != (double) intOf (id)) return true;
        surfaceSkin = intOf (id);
        if (! saveSurfacePages()) emitError ("Could not save the CTRL49 control page skin.");
        emitState();
        return true;
    }

    if (cmd == "soundcheckOnSurface" || cmd == "layersOnSurface" || cmd == "discoverOnSurface"
        || cmd == "cueOnSurface" || cmd == "changesOnSurface" || cmd == "metersOnSurface"
        || cmd == "liveOnSurface")
    {
        // Off until asked for, like the browser page: a keyboard that grows a page under somebody's
        // hands is one that stopped doing what they had it doing. Asking for one is asking to see
        // it, so switching a page on also sends the surface there, once (the owner, 2026-10-08:
        // a page that was switched on and did not appear looked like a switch that did nothing).
        const bool soundcheck = cmd == "soundcheckOnSurface";
        auto& flag = soundcheck ? surfaceSoundcheckPage
                   : cmd == "layersOnSurface" ? surfaceLayersPage
                   : cmd == "cueOnSurface" ? surfaceCuePage
                   : cmd == "changesOnSurface" ? surfaceChangesPage
                   : cmd == "metersOnSurface" ? surfaceMetersPage
                   : cmd == "liveOnSurface" ? surfaceLivePage : surfaceDiscoverPage;
        const bool wanted = objectOf (payload) != nullptr
                              && objectOf (payload)->contains ("on")
                            ? boolOf (prop (payload, "on")): ! flag;
        if ((soundcheck || cmd == "cueOnSurface") && wanted
            && ! requireFeature (cl::Feature::scenesAndSetlists))
            return true;
        const auto kind = txt::upToFirstOccurrenceOf (cmd, "OnSurface", false, false);
        if (wanted && ! flag)
            requestedSurfaceStagePage = kind;
        else if (! wanted && requestedSurfaceStagePage == kind)
            requestedSurfaceStagePage.clear();
        flag = wanted;
        if (! saveSurfacePages())
            emitError ("Could not save which pages the keyboard shows.");
        if (soundcheck && wanted)
            checkSetlistSoundcheck();   // the page opens on fresh results
        emitState();
        return true;
    }

    if (cmd == "browseTurn")
    {
        ensureLibrary();
        const auto hardware = browseSurface();
        const auto encoder = std::max (0, intOf (propOr (payload, "encoder", 0)));
        const auto delta = clampTo (-64, 64, intOf (propOr (payload, "delta", 1)));

        const auto facets = browseFacets();
        const auto assignments = surface::assignBrowseEncoders (hardware, facets,
                                                                 (int) browseResults().size(),
                                                                 browseCursor.index);
        if (encoder >= (int) assignments.size())
        {
            emitError ("That encoder is not part of the browser.");
            return true;
        }

        const auto& assignment = assignments[(size_t) encoder];
        if (assignment.role == "scroll")
        {
            browseCursor = surface::browseScroll (browseCursor, delta,
                                                  (int) browseResults().size(),
                                                  std::max (1, hardware.displayRows));
        }
        else if (assignment.role == "facet"
                 && assignment.facetIndex < (int) facets.size())
        {
            // Turning a filter walks its values and then off the end into "no opinion", which is
            // the detent people expect and the only way to clear one without a mouse.
            const auto& facet = facets[(size_t) assignment.facetIndex];
            const auto count = (int) facet.values.size();
            const auto next = clampTo (-1, count - 1, facet.selected + delta);

            const auto label = std::string (facet.label);
            auto* selection = label == "TYPE"       ? &libraryView->categories
                            : label == "CHARACTER"  ? &libraryView->tags
                            : label == "INSTRUMENT" ? &libraryView->instruments
                            : label == "MAKER"      ? &libraryView->manufacturers
                                                    : &libraryView->sources;
            selection->include.clear();
            if (next >= 0)
                selection->include.push_back (std::string (facet.values[(size_t) next]));

            browseCursor = {};
            emitLibrary (*libraryView);
        }

        emitSurfaceBrowse();
        return true;
    }

    if (cmd == "browsePad")
    {
        ensureLibrary();
        const auto hardware = browseSurface();
        const auto results = browseResults();
        const auto pads = surface::assignBrowsePads (hardware, results);
        const auto pad = intOf (propOr (payload, "pad", 0));

        if (pad < 0 || pad >= (int) pads.size())
        {
            emitError (hardware.pads <= 0
                         ? std::string ("This surface has no pads.")
                         : "Pad " + std::to_string (pad + 1) + " holds nothing.");
            return true;
        }

        // The pads hold the top of the list, so pad N is result N — the same order the screen
        // shows, which is what makes a pad press predictable without looking.
        const auto found = searchLibrary (*library, *libraryView, libraryAvailability());
        if (pad >= (int) found.size())
            return true;

        handleCommand ([&]
        {
            cv::Object p;
            p.set ("cmd", "auditionRecord");
            p.set ("recordId", found[pad]->recordId);
            return cv::Value (std::move (p));
        }());
        emitSurfaceBrowse();
        return true;
    }

    if (cmd == "stopRecordingPreview")
    {
        if (! referencePlayback.empty() && referencePlayback == textOf (prop (payload, "requestId")))
        {
            rack->getAuditionPlayer().stop();
            referencePlayback.clear();
        }
        return true;
    }
    if (cmd == "matchRecording" || cmd == "playRecordingPreview")
    {
        handleRecordingSelection(payload, cmd == "playRecordingPreview");
        return true;
    }

    if (cmd == "similarSounds")
    {
        ensureLibrary();
        const auto* record = library->find (textOf (prop (payload, "recordId")));
        if (record == nullptr)
        {
            emitError ("Unknown library record.");
            return true;
        }

        const auto count = clampTo (1, 24, intOf (propOr (payload, "count", 5)));
        cv::Object answer;
        answer.set ("recordId", record->recordId);
        answer.set ("measured", record->sonic.measured);
        answer.set ("matches",
                             matchesToVar (nearestSounds (*library, record->sonic, count,
                                                          libraryAvailability(), record->recordId),
                                           record->sonic));
        if (options.emit != nullptr)
            options.emit ("instrumentHostSimilar", cv::Value (std::move (answer)));
        return true;
    }

    if (cmd == "unplayedLikeHabits")
    {
        ensureLibrary();
        const auto count = clampTo (1, 200, intOf (propOr (payload, "count", 20)));

        // The centre is answered too, and not only as a curiosity: "here are twenty you have
        // never opened" is a recommendation somebody has to be able to disagree with, and the
        // only way to disagree is to be told what it thinks you like.
        const auto centre = habitualProfile (*library);
        const auto matches = unplayedLikeHabits (*library, count, libraryAvailability());

        cv::Object answer;
        answer.set ("enough",  centre.measured);
        answer.set ("matches", matchesToVar (matches, centre));
        answer.set ("from",    [this] { int n = 0;
                                                 for (const auto& r : library->allRecords())
                                                     if (! r.hidden && r.loadCount > 0
                                                         && r.sonic.measured && ! r.sonic.silent)
                                                         ++n;
                                                 return n; }());
        if (options.emit != nullptr)
            options.emit ("instrumentHostUnplayed", cv::Value (std::move (answer)));
        return true;
    }

    if (cmd == "recordFamily")
    {
        ensureLibrary();
        const auto* record = library->find (textOf (prop (payload, "recordId")));
        if (record == nullptr)
        {
            emitError ("Unknown library record.");
            return true;
        }

        // Answered on demand for the ONE record somebody is looking at, the way similarSounds
        // is, rather than carried on every row of a browse: a family is read when a family is
        // asked about, and most rows are never asked.
        const auto family = conspire::host::recordFamily (*library, record->recordId);
        std::vector<cv::Value> nodeVars;
        for (const auto& node : family.nodes)
        {
            cv::Object n;
            n.set ("recordId", node.recordId);
            n.set ("name",     node.name);
            n.set ("parentRecordId", node.parentRecordId);
            n.set ("depth",    node.depth);
            nodeVars.push_back (cv::Value (std::move (n)));
        }

        cv::Object answer;
        answer.set ("recordId",      record->recordId);
        answer.set ("rootRecordId",  family.rootRecordId);
        answer.set ("truncated",     family.truncated);
        answer.set ("nodes",         nodeVars);
        if (options.emit != nullptr)
            options.emit ("instrumentHostRecordFamily", cv::Value (std::move (answer)));
        return true;
    }

    if (cmd == "rackSubstitutes")
    {
        ensureLibrary();
        const auto* record = library->find (textOf (prop (payload, "recordId")));
        if (record == nullptr || record->type != "rack")
        {
            emitError ("That library record is not a rack.");
            return true;
        }

        const auto isAvailable = libraryAvailability();
        std::vector<cv::Value> partVars;
        int needing = 0;

        for (const auto& part : record->parts)
        {
            bool installed = false;
            {
                const std::scoped_lock lock (catalogLock);
                const ModuleRecord* module = nullptr;
                const auto* classRecord = findClass (part.pluginCeId, &module);
                installed = classRecord != nullptr && module != nullptr
                              && module->unavailableReason().empty();
            }

            cv::Object pv;
            pv.set ("partId",     part.partId);
            pv.set ("pluginCeId", part.pluginCeId);
            pv.set ("pluginName", part.pluginName);
            pv.set ("presetName", part.presetName);
            pv.set ("installed",  installed);
            pv.set ("measured",   part.sonic.measured);

            if (! installed)
            {
                ++needing;
                // Only what the library actually heard can be ranked. A part played from
                // nowhere has no profile, and offering a guess dressed as a percentage would be
                // worse than saying there is nothing to go on.
                auto candidates = nearestSounds (*library, part.sonic, 3, isAvailable);

                // What you chose last time comes first, whether or not the distance function
                // would have put it there — you have already answered this question, and a rig
                // with five gaps should be five confirmations rather than five decisions. It is
                // still only OFFERED: the record goes on naming the plug-in it wants, so the
                // day that comes back the rig plays properly again.
                const auto rememberedAt = substitutions.find (
                    substitutionKey (part.pluginCeId, part.presetName));
                const auto remembered = rememberedAt != substitutions.end() ? rememberedAt->second : std::string();

                if (! remembered.empty())
                {
                    int at = -1;
                    for (int c = 0; c < (int) candidates.size(); ++c)
                        if (candidates[c].record != nullptr
                            && candidates[c].record->recordId == remembered)
                            at = c;

                    if (at >= 0)
                    {
                        std::rotate (candidates.begin(), candidates.begin() + at, candidates.begin() + at + 1);
                    }
                    else if (const auto* chosen = library->find (remembered);
                             chosen != nullptr && isAvailable (*chosen))
                    {
                        // Outside the nearest three, and still the answer: a choice you made
                        // deliberately outranks a ranking. Its distance is the real one, so the
                        // report can be argued with rather than just obeyed.
                        candidates.insert (candidates.begin(), SoundMatch { chosen, sonicDistance (part.sonic, chosen->sonic) });
                    }
                }

                pv.set ("candidates", matchesToVar (candidates, part.sonic));
                pv.set ("remembered", remembered);
            }

            partVars.push_back (cv::Value (std::move (pv)));
        }

        cv::Object answer;
        answer.set ("recordId", record->recordId);
        answer.set ("name",     record->name);
        answer.set ("parts",    partVars);
        answer.set ("needing",  needing);
        if (options.emit != nullptr)
            options.emit ("instrumentHostSubstitutes", cv::Value (std::move (answer)));
        return true;
    }

    // Remembering a substitute (Stage E). Machine-local by design — see substitutionsFile().
    if (cmd == "rememberSubstitute")
    {
        ensureLibrary();

        const auto pluginCeId = textOf (prop (payload, "pluginCeId"));
        const auto presetName = textOf (prop (payload, "presetName"));
        const auto recordId   = textOf (prop (payload, "recordId"));

        if (pluginCeId.empty())
        {
            emitError ("There is no plug-in named to substitute for.");
            return true;
        }

        const auto key = substitutionKey (pluginCeId, presetName);

        // An empty recordId forgets, which is the only way back out of a choice you regret and
        // is why it is the same command rather than a second one.
        if (recordId.empty())
        {
            substitutions.erase (key);
        }
        else if (library->find (recordId) == nullptr)
        {
            emitError ("That sound is not in the library.");
            return true;
        }
        else
        {
            substitutions[key] = recordId;
        }

        if (! saveSubstitution (key))
            emitError ("Could not save the plug-in substitution. The existing file was left untouched.");

        // Answer with the rack's report again where the caller said which rack it was asking
        // about, so the list redraws with the choice in it rather than needing a second round
        // trip to look right.
        if (const auto rackId = textOf (prop (payload, "rackRecordId"));
            ! rackId.empty())
        {
            cv::Object again;
            again.set ("cmd", "rackSubstitutes");
            again.set ("recordId", rackId);
            handleCommand (cv::Value (std::move (again)));
        }
        return true;
    }

    if (cmd == "commitVersion")
    {
        ensureLibrary();

        const auto partId = versionTargetPart (payload);
        const auto* part = rack->getPerformance().findPart (partId);
        if (part == nullptr)
        {
            emitError ("Focus a rack part first.");
            return true;
        }

        // What to capture: a hardware part's patch bytes, or a software part's plug-in state.
        std::string blob;
        if (part->hardware)
        {
            if (part->hardwarePatchBase64.empty())
            {
                emitError ("Capture a patch from the synth first — there is nothing to save yet.");
                return true;
            }
            blob = part->hardwarePatchBase64;
        }
        else
        {
            auto* instrument = rack->getInstrument (partId);
            if (instrument == nullptr)
            {
                emitError ("That part has no instrument loaded.");
                return true;
            }
            const auto state = instrument->getState();
            blob = blobToBase64 (state);
        }

        auto requestedId = textOf (prop (payload, "recordId"));
        if (requestedId.empty())
            requestedId = part->lastPresetRecordId;

        const auto* target = library->find (requestedId);
        if (target == nullptr)
        {
            emitError ("Load a sound from the library first, or save this as a new one.");
            return true;
        }

        const auto label = txt::trim (textOf (prop (payload, "label")));

        // A vendor record's versions would be YOURS, not the vendor's, and a rescan is entitled
        // to refresh everything on a vendor record. So the first save of a factory preset
        // branches: a record of your own that remembers where it came from, which is what the
        // diff's "against factory" side is then measured against.
        if (target->factory)
        {
            LibraryRecord branch;
            branch.type = target->type;
            branch.sourceType = "userState";
            branch.name = ! label.empty() ? label : target->name;
            branch.manufacturer = target->manufacturer;
            branch.instrument = target->instrument;
            branch.targetCeId = target->targetCeId;
            branch.category = target->category;
            branch.stateBlobBase64 = blob;
            branch.branchedFromRecordId = target->recordId;
            branch.user = target->user;

            LibraryVersion first;
            first.versionId = cb::uuid();
            first.label = label;
            first.savedAtMs = cb::nowMs();
            first.stateBlobBase64 = blob;
            branch.versions.push_back (std::move (first));

            const auto newId = library->addCapturedRecord (std::move (branch));
            rack->setPartLastPreset (partId, newId, library->find (newId)->name);
            saveLibrary();
            savePerformance();
            emitState();
            emitLibrary (*libraryView);
            return true;
        }

        LibraryVersion version;
        version.versionId = cb::uuid();
        version.label = label;
        version.savedAtMs = cb::nowMs();
        version.stateBlobBase64 = blob;
        auto* saving = library->edit (target->recordId, LibraryChanges::state);
        saving->versions.push_back (std::move (version));
        saving->versions = pruneLibraryVersions (std::move (saving->versions),
                                                 cb::nowMs());
        // The record's own state is the newest version — one current state, so nothing that
        // already reads a record has to learn about versions.
        saving->stateBlobBase64 = saving->versions.back().stateBlobBase64;

        saveLibrary();
        emitLibrary (*libraryView);
        return true;
    }

    if (cmd == "applyVersion")
    {
        ensureLibrary();
        const auto* record = library->find (textOf (prop (payload, "recordId")));
        if (record == nullptr)
        {
            emitError ("Unknown library record.");
            return true;
        }

        const auto versionId = textOf (prop (payload, "versionId"));
        const LibraryVersion* version = nullptr;
        for (const auto& v : record->versions)
            if (v.versionId == versionId)
                version = &v;

        if (version == nullptr)
        {
            emitError ("That version is not on this record.");
            return true;
        }

        // Earlier versions' states stay on disk until one is used (LibraryVersion::stateLoaded).
        const auto versionState = libraryStore->versionState (*record, *version);
        if (versionState.empty())
        {
            emitError ("That version's saved state could not be read from the library.");
            return true;
        }

        const auto partId = versionTargetPart (payload);
        if (const auto* part = rack->getPerformance().findPart (partId); part != nullptr && part->hardware)
        {
            rack->setHardwarePatch (partId, versionState, record->name);
            queueHardwarePatchSend (partId);
            savePerformance();
            emitState();
            return true;
        }

        auto* instrument = rack->getInstrument (partId);
        if (instrument == nullptr)
        {
            emitError ("That part has no instrument loaded.");
            return true;
        }

        if (const auto refusal = applyStateBlob (*instrument, versionState);
            ! refusal.empty())
        {
            emitError (refusal);
            return true;
        }

        rack->setPartLastPreset (partId, record->recordId,
                                ! version->label.empty() ? record->name + " — " + version->label
                                                            : record->name);
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "diffVersions" || cmd == "morphVersions")
    {
        ensureLibrary();
        const auto* record = library->find (textOf (prop (payload, "recordId")));
        if (record == nullptr)
        {
            emitError ("Unknown library record.");
            return true;
        }

        // Either side may be a version of this record, or — with no id — the thing it was
        // branched from, which is the comparison people actually want: "what did I change?"
        std::string blobA, nameA, blobB, nameB;
        const auto findVersion = [record] (const std::string& id) -> const LibraryVersion*
        {
            for (const auto& v : record->versions)
                if (v.versionId == id)
                    return &v;
            return nullptr;
        };

        const auto idA = textOf (prop (payload, "versionIdA"));
        const auto idB = textOf (prop (payload, "versionIdB"));

        if (const auto* v = findVersion (idA); v != nullptr)
        {
            blobA = libraryStore->versionState (*record, *v);
            nameA = ! v->label.empty() ? v->label : "an earlier save";
        }
        else if (const auto* origin = library->find (record->branchedFromRecordId); origin != nullptr)
        {
            blobA = origin->stateBlobBase64;
            nameA = origin->name + " (factory)";
        }

        if (const auto* v = findVersion (idB); v != nullptr)
        {
            blobB = libraryStore->versionState (*record, *v);
            nameB = ! v->label.empty() ? v->label : "a later save";
        }
        else if (! record->versions.empty())
        {
            blobB = libraryStore->versionState (*record, record->versions.back());
            nameB = "now";
        }
        else
        {
            blobB = record->stateBlobBase64;
            nameB = "now";
        }

        if (blobA.empty() || blobB.empty())
        {
            emitError ("There is nothing to compare this against yet.");
            return true;
        }

        // A hardware patch has no parameters to name, and PatchDiff already says the one true
        // thing about the bytes: WHERE they differ. Route there rather than pretending.
        if (record->sourceType == "hardwarePatch")
        {
            const auto decodedA = blobFromBase64 (blobA), decodedB = blobFromBase64 (blobB);
            if (! decodedA || ! decodedB)
            {
                emitError ("One of the saves could not be read back.");
                return true;
            }

            const auto& bytesA = *decodedA;
            const auto& bytesB = *decodedB;
            auto result = patchDiff::toVar (patchDiff::compare (bytesA, bytesB));
            if (auto* obj = objectOf (result))
            {
                obj->set ("recordId", record->recordId);
                obj->set ("nameA", nameA);
                obj->set ("nameB", nameB);
            }
            if (options.emit != nullptr)
                options.emit ("instrumentHostPatchCompare", result);
            return true;
        }

        // A parameter diff needs the plug-in: two opaque blobs cannot be compared by parameter
        // without something that understands them. So the live instrument reads both, and what
        // was on it is put back — a comparison must not be a change.
        const auto partId = versionTargetPart (payload);
        auto* instrument = rack->getInstrument (partId);
        if (instrument == nullptr)
        {
            emitError ("Load this sound onto a part first — comparing needs the plug-in that "
                       "understands these states.");
            return true;
        }

        const auto before = instrument->getState();

        auto refusal = applyStateBlob (*instrument, blobA);
        const auto valuesA = refusal.empty() ? readParameters (*instrument)
                                               : std::vector<ParameterReading>();
        if (refusal.empty())
            refusal = applyStateBlob (*instrument, blobB);
        const auto valuesB = refusal.empty() ? readParameters (*instrument)
                                               : std::vector<ParameterReading>();

        if (cmd == "morphVersions")
        {
            // Between the two, on the parameters the plug-in exposes. Anything it keeps out of
            // its parameter list does not move — the diff says which those are by omission, and
            // the morph is honest about being a parameter blend rather than a state blend.
            const auto amount = clampTo (0.0f, 1.0f,
                                              (float) doubleOf (propOr (payload, "amount", 1.0)));
            restoreProcessorState (*instrument, before);
            if (! refusal.empty())
            {
                // A state the plug-in would not take leaves nothing to blend between: the sound
                // is back as it was, and the page is told why nothing moved.
                emitError (refusal);
                return true;
            }
            const auto parameters = processorParameters (*instrument);
            for (size_t i = 0; i < valuesA.size() && i < valuesB.size(); ++i)
            {
                const auto& a = valuesA[i];
                const auto& b = valuesB[i];
                const auto inventory = describeParameters (*instrument);
                if (const auto* descriptor = inventory.find (a.definitionId);
                    descriptor != nullptr
                    && isPositiveAndBelow (descriptor->index, parameters.size()))
                    parameters[(size_t) descriptor->index]
                        ->setValueNotifyingHost (a.value + amount * (b.value - a.value));
            }
            savePerformance();
            emitState();
            return true;
        }

        restoreProcessorState (*instrument, before);

        if (! refusal.empty())
        {
            emitError (refusal);
            return true;
        }

        std::vector<cv::Value> rows;
        int differing = 0;
        for (size_t i = 0; i < valuesA.size() && i < valuesB.size(); ++i)
        {
            const auto& a = valuesA[i];
            const auto& b = valuesB[i];
            const auto changed = ! approximatelyEqual (a.value, b.value);
            if (changed)
                ++differing;

            cv::Object row;
            row.set ("definitionId", a.definitionId);
            row.set ("name",   a.name);
            row.set ("a",      a.value);
            row.set ("b",      b.value);
            row.set ("aText",  a.text);
            row.set ("bText",  b.text);
            row.set ("changed", changed);
            rows.push_back (cv::Value (std::move (row)));
        }

        cv::Object answer;
        answer.set ("recordId",   record->recordId);
        answer.set ("nameA",      nameA);
        answer.set ("nameB",      nameB);
        answer.set ("parameters", rows);
        answer.set ("differing",  differing);
        answer.set ("total",      (int) rows.size());

        answer.set ("identical",  differing == 0);
        if (options.emit != nullptr)
            options.emit ("instrumentHostVersionDiff", cv::Value (std::move (answer)));
        return true;
    }

    if (cmd == "setMorph" || cmd == "clearMorph")
    {
        const auto partId = versionTargetPart (payload);
        const auto* part = rack->getPerformance().findPart (partId);
        if (part == nullptr)
        {
            emitError ("Unknown rack part.");
            return true;
        }

        if (cmd == "clearMorph")
        {
            // The sound stays where the ride left it: clearing the pair is not a recall.
            rack->setPartMorph (partId, {}, {}, {}, {});
            morphSamples.erase (partId);
            morphRefusals.erase (partId);
            morphRetryAtMs.erase (partId);
            savePerformance();
            emitState();
            return true;
        }

        ensureLibrary();
        // A is the sound the part is on unless you say otherwise; B is the one you picked —
        // the neighbour on the map, the pad next to this pad.
        const auto idA = hasProp (payload, "recordIdA")
                           ? textOf (prop (payload, "recordIdA"))
                           : part->lastPresetRecordId;
        const auto idB = textOf (prop (payload, "recordIdB"));
        const auto* a = library->find (idA);
        const auto* b = library->find (idB);
        if (a == nullptr || b == nullptr)
        {
            emitError (idA.empty() ? "Load a sound onto the part first, or name both ends "
                                       "of the morph."
                                     : "Unknown library record.");
            return true;
        }
        if (a->recordId == b->recordId)
        {
            emitError ("A morph needs two different sounds.");
            return true;
        }
        // Both ends must be sounds THIS plug-in understands: a parameter vector read through
        // one class means nothing to another, and a rack or a hardware patch has no parameters
        // to read at all.
        for (const auto* end : { a, b })
        {
            if (end->type != "preset" || end->sourceType == "hardwarePatch")
            {
                emitError (end->name + " is not a sound a plug-in can be moved between.");
                return true;
            }
            if (part->pluginCeId.empty() || end->targetCeId != part->pluginCeId)
            {
                emitError (end->name + " is a sound for " + end->instrument + ", and this part "
                           + (! part->pluginName.empty() ? "plays " + part->pluginName
                                                             : std::string ("plays nothing yet"))
                           + ". Both ends of a morph belong to the part's plug-in.");
                return true;
            }
        }

        rack->setPartMorph (partId, a->recordId, a->name, b->recordId, b->name);
        morphSamples.erase (partId);
        morphRefusals.erase (partId);
        morphRetryAtMs.erase (partId);

        // Read the ends now rather than on the first ride, so the first turn of the macro is
        // a turn and not a wait — and so a pair that cannot be read (the preset file gone, the
        // plug-in refusing it) is refused HERE, aloud, instead of quietly never moving.
        if (rack->getInstrument (partId) != nullptr)
        {
            if (const auto refusal = sampleMorph (partId); ! refusal.empty())
            {
                rack->setPartMorph (partId, {}, {}, {}, {});
                emitError (refusal);
                return true;
            }
            // Rest at A. The part is usually on A already, in which case this changes
            // nothing audible; when A was named explicitly the ride starts from its end.
            applyMorphAmount (partId, 0.0f);
        }

        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "auditionRecord")
    {
        ensureLibrary();
        const auto* record = library->find (textOf (prop (payload, "recordId")));
        if (record == nullptr)
        {
            emitError ("Unknown library record.");
            return true;
        }

        if (const auto reason = recordUnavailableReason (*record); ! reason.empty())
        {
            emitError (reason);
            return true;
        }

        // A rack is many sounds at once and a hardware patch is bytes going down a cable; both
        // are loaded rather than previewed, and saying so beats a silent no-op.
        if (record->type == "rack" || record->sourceType == "hardwarePatch")
        {
            emitAudition (record->recordId, "silent", "This one loads rather than previews.");
            return true;
        }

        const auto partId = rack->getPerformance().focusedPartId;
        const auto stage = beginAudition (*record, partId);
        emitAudition (record->recordId, stage,
                      stage == "loading" ? "No snapshot yet — loading the plug-in." : std::string());

        // The load starts on the same command, behind the preview. When it lands,
        // handOffAudition() fades the snapshot out and plays the phrase through the real thing.
        if (boolOf (propOr (payload, "load", true)))
        {
            loadPresetRecord (*record, ! partId.empty() ? partId : rack->addPart());
            // Same class already live: the preset applied in place, so there is no commit to
            // wait for and the handoff is now.
            if (! partId.empty() && rack->getInstrument (partId) != nullptr)
                handOffAudition (partId);
        }
        return true;
    }

    if (cmd == "stopAudition")
    {
        rack->getEngine().setAuditionPhrase ({});
        rack->getAuditionPlayer().stop();
        if (! auditioningRecordId.empty())
            emitAudition (auditioningRecordId, "stopped");
        auditioningRecordId.clear();
        return true;
    }

    if (cmd == "setAuditionPhrase")
    {
        const auto mode = textOf (prop (payload, "phrase"));
        if (mode == "phrase" || mode == "recent")
            auditionPhraseMode = mode;
        auditionBars = clampTo (1, 16, intOf (propOr (payload, "bars", auditionBars)));
        emitAudition (auditioningRecordId, "phrase");
        return true;
    }

    if (cmd == "analyseLibrary")
    {
        ensureLibrary();

        if (analysisBusy.load())
        {
            emitError ("The auditioner is already running.");
            return true;
        }

        auto tasks = analysisBacklog (boolOf (propOr (payload, "all", false)));
        if (tasks.empty())
        {
            // Not an error: the usual reason is that everything with a plug-in behind it has
            // already been measured, and the browser should say so rather than spin.
            emitAnalysisProgress (0, 0, "Nothing left to measure.", false);
            return true;
        }

        analysisBusy = true;
        analysisStopRequested = false;
        if (analysisThread.joinable())
            analysisThread.join();   // a finished previous run; reclaim it

        auto body = [this, tasks = std::move (tasks)]() mutable { runAnalysisNow (std::move (tasks)); };
        if (options.analysisExecutor != nullptr)
            options.analysisExecutor (std::move (body));
        else
            analysisThread = std::thread (std::move (body));
        return true;
    }

    if (cmd == "cancelAnalysis")
    {
        analysisStopRequested = true;
        return true;
    }

    if (cmd == "saveSmartCollection")
    {
        ensureLibrary();
        SmartCollection collection;
        collection.collectionId = textOf (prop (payload, "collectionId"));
        collection.name = txt::trim (textOf (prop (payload, "name")));
        if (collection.name.empty())
        {
            emitError ("A collection needs a name.");
            return true;
        }

        // No query in the payload means "save what I am looking at", which is the gesture the
        // browser actually offers — you filter until the results are right, then name them.
        collection.query = objectOf (payload) != nullptr
                             && objectOf (payload)->contains ("query")
                               ? libraryQueryFromVar (prop (payload, "query"))
                               : *libraryView;

        library->putSmartCollection (std::move (collection));
        saveLibrary();
        emitLibrary (*libraryView);
        return true;
    }

    if (cmd == "removeSmartCollection")
    {
        ensureLibrary();
        if (! library->removeSmartCollection (textOf (prop (payload, "collectionId"))))
        {
            emitError ("Unknown collection.");
            return true;
        }

        saveLibrary();
        emitLibrary (*libraryView);
        return true;
    }

    if (cmd == "scanLibrary")
    {
        ensureLibrary();
        scanVstPresets();
        return true;
    }

    if (cmd == "addLibraryPath" || cmd == "removeLibraryPath")
    {
        ensureLibrary();
        const auto path = txt::trim (textOf (prop (payload, "path")));
        if (path.empty())
        {
            emitError ("A preset folder must not be empty.");
            return true;
        }

        std::vector<std::string> mergedPaths;
        const auto saved = updateSharedJsonObject (libraryPathsFile(), [&] (cv::Object& root)
        {
            if (const auto* stored = arrayOf (prop (root, "paths")))
                for (const auto& item : *stored)
                    txt::addIfNotAlreadyThere (mergedPaths, textOf (item));
            if (cmd == "addLibraryPath") txt::addIfNotAlreadyThere (mergedPaths, path);
            else                          txt::removeString (mergedPaths, path);
            std::vector<cv::Value> values;
            for (const auto& item : mergedPaths) values.push_back (item);
            root.set ("paths", values);
        });
        if (saved) libraryPaths = mergedPaths;
        else       emitError ("Could not save the preset folder list.");
        emitLibrary (*libraryView);
        return true;
    }

    if (cmd == "browseLibraryPath")
    {
        if (options.pickDirectory == nullptr)
        {
            emitError ("A folder picker is not available in this build — type the path instead.");
            return true;
        }

        options.pickDirectory ([this, aliveToken = alive] (const std::string& directory)
        {
            if (! aliveToken->load() || directory.empty())
                return;
            cv::Object obj;
            obj.set ("cmd", "addLibraryPath");
            obj.set ("path", directory);
            handleCommand (cv::Value (std::move (obj)));
        });
        return true;
    }

    if (cmd == "browseStateFolder")
    {
        if (options.pickDirectory == nullptr)
        {
            emitError ("A folder picker is not available in this build.");
            return true;
        }
        const auto ceId = textOf (prop (payload, "ceId"));
        options.pickDirectory ([this, aliveToken = alive, ceId] (const std::string& directory)
        {
            if (! aliveToken->load() || directory.empty())
                return;
            cv::Object obj;
            obj.set ("cmd", "addStateFolder");
            obj.set ("path", directory);
            obj.set ("ceId", ceId);
            handleCommand (cv::Value (std::move (obj)));
        });
        return true;
    }

    if (cmd == "addStateFolder")
    {
        ensureLibrary();
        const auto path = txt::trim (textOf (prop (payload, "path")));
        const auto ceId = textOf (prop (payload, "ceId"));
        const fs::path folder = cb::pathFromUtf8 (path);
        std::error_code folderError;
        if (! folder.is_absolute() || ! fs::is_directory (folder, folderError))
        {
            emitError ("That preset folder does not exist.");
            return true;
        }
        PluginClassRecord plugin;
        {
            const std::scoped_lock lock (catalogLock);
            if (const auto* found = findClass (ceId)) plugin = *found;
        }
        if (plugin.ceId.empty())
        {
            emitError ("Choose which plug-in these presets are for.");
            return true;
        }
        const auto extension = dominantPresetExtension (folder);
        if (extension.empty())
        {
            emitError ("There are no preset files in " + pathText (folder.filename()) + ".");
            return true;
        }
        // Formats read by name need no test: the folder joins the ordinary preset folders.
        if (isNamedVendorPresetFile (fs::path ("preset." + extension)))
        {
            cv::Object obj;
            obj.set ("cmd", "addLibraryPath");
            obj.set ("path", pathText (folder));
            handleCommand (cv::Value (std::move (obj)));
            scanVstPresets();
            return true;
        }
        if (const auto existing = findStateFolder (pathText (folder)); existing >= 0)
            stateFolders.erase (stateFolders.begin() + existing);
        StateFolder entry;
        entry.path = pathText (folder);
        entry.ceId = plugin.ceId;
        entry.pluginName = plugin.name;
        entry.extension = extension;
        entry.status = "checking";
        entry.detail = "Test-loading two presets into " + plugin.name + "…";
        stateFolders.push_back (entry);
        saveStateFolders();
        emitLibrary (*libraryView);
        verifyStateFolder (entry.path);
        return true;
    }

    if (cmd == "removeStateFolder")
    {
        ensureLibrary();
        const auto index = findStateFolder (textOf (prop (payload, "path")));
        if (index < 0)
        {
            emitError ("That preset folder is not in the list.");
            return true;
        }
        // Its presets go with it: they were only ever this folder's files.
        // ported: the old full path name with the platform's separator after it.
        const auto scope = pathText (cb::pathFromUtf8 (stateFolders[(size_t) index].path))
                         + std::string (1, (char) fs::path::preferred_separator);
        std::vector<std::string> ids;
        for (const auto& record : library->allRecords())
            if (record.sourceType == "stateFile" && txt::startsWith (record.sourceLocator, scope))
                ids.push_back (record.recordId);
        for (const auto& id : ids) library->removeRecord (id);
        stateFolders.erase (stateFolders.begin() + index);
        saveStateFolders();
        saveLibrary();
        refreshScanReportCounts();
        emitLibrary (*libraryView);
        return true;
    }

    if (cmd == "saveUserPreset")
    {
        ensureLibrary();
        const auto partId = textOf (prop (payload, "partId"));
        const auto* part = rack->getPerformance().findPart (partId);
        if (part == nullptr)
        {
            emitError ("Unknown rack part.");
            return true;
        }

        LibraryRecord record;
        record.type = "preset";
        record.name = txt::trim (textOf (prop (payload, "name")));
        record.category = txt::trim (textOf (prop (payload, "category")));

        if (part->hardware)
        {
            // A hardware part's sound is the patch it captured, and the library is where a
            // sound belongs whichever box makes it: "warm pad" should find the Serum preset
            // and the Juno patch in one list. The bytes stay opaque here exactly as they are
            // on the part — the record carries them, never reads them.
            if (part->hardwarePatchBase64.empty())
            {
                emitError ("Capture a patch from the synth first — there is nothing to save yet.");
                return true;
            }
            record.sourceType = "hardwarePatch";
            record.targetCeId = hardwarePatchTarget (*part);
            record.instrument = hardwareInstrumentName (*part);
            if (record.name.empty())
                record.name = ! part->hardwarePatchName.empty() ? part->hardwarePatchName
                                                                   : record.instrument + " patch";
            record.stateBlobBase64 = part->hardwarePatchBase64;
        }
        else
        {
            auto* instrument = rack->getInstrument (partId);
            if (instrument == nullptr)
            {
                emitError ("That part has no instrument to capture.");
                return true;
            }

            const auto state = instrument->getState();

            record.sourceType = "userState";
            record.targetCeId = part->pluginCeId;
            record.instrument = part->pluginName;
            record.manufacturer = part->pluginVendor;
            if (record.name.empty())
                record.name = part->pluginName + " preset";
            record.stateBlobBase64 = blobToBase64 (state);
        }
        record.fingerprint = fingerprintOf (record.stateBlobBase64);

        const auto recordId = saveCapturedLibraryRecord (std::move (record));
        if (recordId.empty())
            return true;

        // Saving is also arriving: the part's preset cursor lands on what it just saved, so
        // prev/next walks on from here rather than from the top.
        if (const auto* saved = library->find (recordId))
        {
            rack->setPartLastPreset (partId, saved->recordId, saved->name);
            savePerformance();
            emitState();
        }
        emitLibrary (*libraryView);
        return true;
    }

    if (cmd == "saveChainToLibrary")
    {
        // The whole voice, not just the sound: the instrument and its state, the MIDI
        // modules ahead of it, and the insert chain after it — one record you drop onto any
        // part. The manifest is a Performance carrying exactly one part, so it reuses the
        // proven serialization instead of inventing a second document format.
        ensureLibrary();
        const auto partId = textOf (prop (payload, "partId"));
        const auto captured = rack->captureState();
        const auto* part = captured.findPart (partId);
        if (part == nullptr)
        {
            emitError ("Unknown rack part.");
            return true;
        }
        if (part->pluginCeId.empty())
        {
            emitError ("That part has no instrument to capture.");
            return true;
        }

        Performance one = Performance::create();
        one.parts.push_back (*part);
        one.focusedPartId = part->partId;

        LibraryRecord record;
        record.type = "chain";
        record.sourceType = "chainCapture";
        record.targetCeId = part->pluginCeId;
        record.instrument = part->pluginName;
        record.manufacturer = part->pluginVendor;
        record.name = txt::trim (textOf (prop (payload, "name")));
        if (record.name.empty())
            record.name = (! part->pluginName.empty() ? part->pluginName
                                                         : std::string ("Chain")) + " chain";
        record.rackManifestJson = toJson (one.toVar());
        record.fingerprint = fingerprintOf (record.rackManifestJson);

        if (saveCapturedLibraryRecord (std::move (record)).empty())
            return true;
        emitLibrary (*libraryView);
        return true;
    }

    if (cmd == "renameSavedRack" || cmd == "duplicateSavedRack")
    {
        ensureLibrary();
        const auto id = textOf (prop (payload, "recordId"));
        const auto* source = library->find (id);
        const auto name = txt::trim (textOf (prop (payload, "name")));
        if (source == nullptr || source->type != "rack" || source->factory)
        {
            emitError ("Select a saved rack in the sound library.");
            return true;
        }
        if (name.empty())
        {
            emitError ("Enter a rack name.");
            return true;
        }

        if (cmd == "renameSavedRack")
        {
            library->edit (id, LibraryChanges::identity)->name = name;
            saveLibrary();
        }
        else
        {
            LibraryRecord copy;
            copy.type = "rack";
            copy.sourceType = "rackCapture";
            copy.name = name;
            copy.rackManifestJson = source->rackManifestJson;
            copy.fingerprint = source->fingerprint;
            copy.parts = source->parts;
            copy.user = source->user;
            if (saveCapturedLibraryRecord (std::move (copy)).empty())
                return true;
        }
        emitLibrary (*libraryView);
        return true;
    }

    if (cmd == "makeSongRigFromSound")
    {
        if (requireFeature(cl::Feature::scenesAndSetlists))
            makeSongRigFromSound(textOf (prop (payload, "itemId")),textOf (prop (payload, "partId")),textOf (prop (payload, "recordId")));
        return true;
    }

    if (cmd == "saveRackToLibrary")
    {
        ensureLibrary();
        auto name = txt::trim (textOf (prop (payload, "name")));
        if (name.empty()) name = ! rack->getPerformance().name.empty() ? rack->getPerformance().name : std::string("Rack capture");
        std::string captureError;
        const auto captured = rack->captureState (&captureError);
        if (! captureError.empty())
        {
            emitError ("Rack was not saved: " + captureError);
            return true;
        }
        if (saveRackCapture(captured,name).empty()) return true;
        emitLibrary (*libraryView);
        return true;
    }

    if (cmd == "setLibraryUserMetadata")
    {
        ensureLibrary();
        auto* record = library->find (textOf (prop (payload, "recordId")));
        if (record == nullptr)
        {
            emitError ("Unknown library record.");
            return true;
        }

        // Partial merge, like setPartMixer: only named fields move.
        auto user = record->user;
        const auto* fields = objectOf (payload);
        if (fields != nullptr)
        {
            if (fields->contains ("favourite")) user.favourite = boolOf (prop (payload, "favourite"));
            if (fields->contains ("rating"))    user.rating = clampTo (0, 5, intOf (prop (payload, "rating")));
            if (fields->contains ("notes"))     user.notes = textOf (prop (payload, "notes"));
            if (fields->contains ("tags"))
            {
                user.tags.clear();
                if (const auto* tags = arrayOf (prop (payload, "tags")))
                    for (const auto& t : *tags)
                    {
                        if (user.tags.size() >= 64) break;      // a page cannot grow a record without end
                        user.tags.push_back (txt::trim (textOf (t)));
                    }
            }
            if (fields->contains ("collections"))
            {
                user.collections.clear();
                if (const auto* collections = arrayOf (prop (payload, "collections")))
                    for (const auto& c : *collections)
                    {
                        if (user.collections.size() >= 64) break;
                        user.collections.push_back (txt::trim (textOf (c)));
                    }
            }
        }

        library->setUserMetadata (record->recordId, user);
        saveLibrary();
        emitLibrary (*libraryView);
        return true;
    }

    if (cmd == "mergeDuplicateSet")
    {
        ensureLibrary();
        const auto keyRecordId = textOf (prop (payload, "keyRecordId"));

        // The set is re-derived here rather than trusted from the payload. The browser's copy is
        // as old as its last answer, and by now a measurement or a rescan may have dissolved the
        // set — folding on a stale list would hide sounds that are no longer duplicates of
        // anything, and that is unrecoverable by anyone who does not know to look for hidden rows.
        LibraryDuplicateSet set;
        bool found = false;
        for (const auto& candidate : libraryDuplicates (*library))

            if (candidate.keyRecordId == keyRecordId)
            {
                set = candidate;
                found = true;
                break;
            }

        if (! found)
        {
            emitError ("Those sounds are no longer a duplicate set.");
            return true;
        }

        // Only the same bytes. A near match is the measurement's opinion, and the measurement is
        // a tolerance away from being wrong — two patches that merely sound alike are two patches,
        // and folding them would be the program quietly deciding somebody's edit did not count.
        if (! set.identical)
        {
            emitError ("Only sounds that are byte-for-byte identical can be folded.");
            return true;
        }

        library->setUserMetadata (set.keyRecordId, mergedDuplicateMetadata (*library, set));

        int folded = 0;
        for (const auto& id : set.recordIds)
            if (id != set.keyRecordId && library->setRecordHidden (id, true))
                ++folded;

        saveLibrary();
        emitLibrary (*libraryView);

        cv::Object answer;
        answer.set ("keyRecordId", set.keyRecordId);
        answer.set ("folded",      folded);
        if (options.emit != nullptr)
            options.emit ("instrumentHostDuplicatesMerged", cv::Value (std::move (answer)));
        return true;
    }

    if (cmd == "setLibraryRecordHidden")
    {
        ensureLibrary();
        const auto* record = library->find (textOf (prop (payload, "recordId")));
        if (record == nullptr)
        {
            emitError ("Unknown library record.");
            return true;
        }

        // Both directions on one command, because a fold nobody can undo is a delete with better
        // manners. The browse query's `includeHidden` is how somebody finds the row again.
        library->setRecordHidden (record->recordId, boolOf (propOr (payload, "hidden", true)));
        saveLibrary();
        emitLibrary (*libraryView);
        return true;
    }

    if (cmd == "removeLibraryRecord")
    {
        ensureLibrary();
        const auto* record = library->find (textOf (prop (payload, "recordId")));
        if (record == nullptr)
        {
            emitError ("Unknown library record.");
            return true;
        }
        if (record->factory)
        {
            // A vendor record's source is the file on disk; deleting the row would only last
            // until the next rescan resurrected it. Say so instead of pretending.
            emitError ("Vendor records come back on rescan — remove the source file instead.");
            return true;
        }

        library->removeRecord (record->recordId);
        saveLibrary();
        emitLibrary (*libraryView);
        return true;
    }

    if (cmd == "setPresetAudition")
    {
        auto& settings = const_cast<Performance&> (rack->getPerformance()).presetAudition;
        const auto* fields = objectOf (payload);
        if (fields != nullptr)
        {
            if (fields->contains ("enabled"))
                settings.enabled = boolOf (prop (payload, "enabled"));
            if (fields->contains ("phrase"))
            {
                static const std::vector<std::string> phrases { "single", "chord", "scale", "riff" };
                const auto phrase = textOf (prop (payload, "phrase"));
                if (txt::contains (phrases, phrase))
                    settings.phrase = phrase;
            }
            if (fields->contains ("rootNote"))
                settings.rootNote = clampTo (0, 127, intOf (prop (payload, "rootNote")));
            if (fields->contains ("velocity"))
                settings.velocity = clampTo (1, 127, intOf (prop (payload, "velocity")));
            if (fields->contains ("noteLengthMs"))
                settings.noteLengthMs = clampTo (40, 4000,
                                                       intOf (prop (payload, "noteLengthMs")));
            if (fields->contains ("gapMs"))
                settings.gapMs = clampTo (0, 2000, intOf (prop (payload, "gapMs")));
        }
        if (! settings.enabled)
            stopPresetAudition();
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "startSoundComparison")
    {
        ensureLibrary();
        auto partId = textOf (prop (payload, "partId"));
        if (partId.empty())
            partId = rack->getPerformance().focusedPartId;
        std::vector<std::string> requested;
        if (const auto* ids = arrayOf (prop (payload, "recordIds")))
            for (const auto& id : *ids)
                txt::addIfNotAlreadyThere (requested, textOf (id));
        startSoundComparison (partId, requested);
        return true;
    }

    if (cmd == "stepSoundComparison")
    {
        if (! soundComparison.active || soundComparison.recordIds.empty())
        {
            emitError ("Sound Comparison Mode is not active.");
            return true;
        }
        const auto delta = intOf (propOr (payload, "delta", 1)) < 0 ? -1 : 1;
        const auto comparisonSize = soundComparison.recordIds.size();
        if (comparisonSize > static_cast<std::size_t> ((std::numeric_limits<int>::max)()))
        {
            emitError ("Too many sounds to compare.");
            return true;
        }
        const auto count = static_cast<int> (comparisonSize);
        const auto next = static_cast<std::int64_t> (soundComparison.index) + delta;
        applySoundComparisonIndex (static_cast<int> ((next + count) % count));
        return true;
    }

    if (cmd == "keepSoundComparison" || cmd == "cancelSoundComparison")
    {
        if (! soundComparison.active)
        {
            emitError ("Sound Comparison Mode is not active.");
            return true;
        }
        finishSoundComparison (cmd == "keepSoundComparison");
        return true;
    }

    if (cmd == "loadLibraryRecord" || cmd == "auditionLibraryRecord")
    {
        const auto shouldAudition = cmd == "auditionLibraryRecord";
        ensureLibrary();
        const auto* record = library->find (textOf (prop (payload, "recordId")));
        if (record == nullptr)
        {
            emitError ("Unknown library record.");
            return true;
        }

        if (const auto reason = recordUnavailableReason (*record); ! reason.empty()
            && record->type != "rack"     // a rack loads degraded-but-loud; presets refuse
            && record->type != "chain")   // a chain reports its missing effects and loads
        {
            emitError (reason);
            return true;
        }

        // Counted here, where the load is ACCEPTED, rather than when the plug-in finishes
        // instantiating. Reaching for a sound is the signal this records; a plug-in that then
        // fails to start does not mean it was not wanted, and counting on success would make a
        // flaky plug-in's presets look unloved.
        const auto noteUsed = [this, recordId = record->recordId, shouldAudition]
        {
            library->noteRecordUsed (recordId, shouldAudition, cb::nowMs());
            saveLibrary();
        };

        if (record->type == "rack")
        {
            if (shouldAudition)
            {
                emitError ("Preset audition plays presets, not whole racks.");
                return true;
            }
            noteUsed();
            loadRackRecord (*record);
            return true;
        }

        // A chain lands on a part like a preset does — same target resolution below — but it
        // brings the MIDI modules and the inserts with it, which is the whole point.

        // Resolve the target part per §18.6.7: focused, replace a named part, or add new.
        const auto action = textOf (propOr (payload, "action", "focused"));
        bool effectPreset = false;
        {
            const std::scoped_lock lock (catalogLock);
            if (const auto* plugin = findClass (record->targetCeId))
                effectPreset = record->type == "preset" && ! plugin->isInstrument;
        }
        const auto placement = prop (payload, "placement");
        if (! placement.isNull() && (action != "add" || effectPreset || record->type != "preset" || ! validRackPlacement (placement)))
        { emitError ("The rack zones changed. Drop the sound again."); return true; }
        if (effectPreset)
        {
            const auto target = textOf (propOr (payload, "partId", rack->getPerformance().focusedPartId));
            loadEffectPresetRecord (*record, target, action == "add",
                shouldAudition ? std::function<void()> ([this, target] { startPresetAudition (target); })
                               : std::function<void()>());
            return true;
        }
        std::string partId;
        if (action == "add" && ! record->targetCeId.empty() && refusedByPluginLimit())
            return true;
        if (action == "add")
            partId = rack->addPart();
        else if (action == "replace")
            partId = textOf (prop (payload, "partId"));
        else
            partId = rack->getPerformance().focusedPartId;

        if (rack->getPerformance().findPart (partId) == nullptr)
        {
            emitError (action == "focused" ? "No rack part is focused."
                                           : "Unknown rack part.");
            return true;
        }

        if (record->type == "chain")
        {
            if (shouldAudition)
            {
                emitError ("Preset audition plays presets; load a chain normally.");
                return true;
            }
            noteUsed();
            loadChainRecord (*record, partId, action=="add");
        }
        else
        {
            std::function<void()> afterLoaded;
            if (shouldAudition)
                afterLoaded = [this, partId] { startPresetAudition (partId); };
            if (! placement.isNull())
                afterLoaded = [this, partId, placement] { applyRackPlacement (partId, placement); };
            noteUsed();
            loadPresetRecord (*record, partId, std::move (afterLoaded), action=="add");
        }
        return true;
    }
    return false;
}

bool InstrumentHostService::handleModuleCommands (const std::string& cmd, const cv::Value& payload)
{

    if (cmd == "learnKeyChord")
    {
        // The chorder's capture, one arm per chord: tap the key that should carry it,
        // play the chord, done — grouped by "pressed together until released together",
        // heard through the same observer the other learns use. The chord joins the
        // module's set and the key is mapped to it.
        const auto partId = textOf (prop (payload, "partId"));
        if (rack->getPerformance().findPart (partId) == nullptr)
        {
            emitError ("Unknown rack part.");
            return true;
        }
        chordLearn = {};
        chordLearn.armed = true;
        chordLearn.setOnly = boolOf (propOr (payload, "setOnly", false));
        chordLearn.partId = partId;
        chordLearn.slotId = textOf (prop (payload, "slotId"));
        {
            const std::scoped_lock lock (midiActivityLock);
            pendingChordNotes.clear();
        }
        chordLearnListening.store (true);
        emitChordLearn (true, chordLearn.setOnly ? "chord" : "key", -1, 0);
        return true;
    }

    if (cmd == "cancelKeyChordLearn")
    {
        chordLearn = {};
        chordLearnListening.store (false);
        emitChordLearn (false, "cancelled", -1, 0);
        return true;
    }

    if (cmd == "saveModulePreset" || cmd == "removeModulePreset")
    {
        // A module's settings saved by name, per module type, beside the catalogue: a strum
        // you like is a strum you like in every rack.
        const auto type = perf::MidiSlot::canonicalType (textOf (prop (payload, "type")));
        const auto name = txt::substring (txt::trim (textOf (prop (payload, "name"))), 0, 80);
        if (! txt::contains (perf::MidiSlot::types(), type) || name.empty())
        {
            emitError ("A module preset needs a module type and a name.");
            return true;
        }
        if (options.dataDirectory == fs::path())
        {
            emitError ("Module presets need a data folder, and this host has none.");
            return true;
        }
        const auto saved = updateSharedJsonObject (modulePresetsFile(), [&] (cv::Object& root)
        {
            std::vector<cv::Value> kept;
            if (const auto* list = arrayOf (prop (root, "presets")))
                for (const auto& preset : *list)
                    if (textOf (prop (preset, "type")) != type
                        || textOf (prop (preset, "name")) != name)
                        kept.push_back (preset);
            if (cmd == "saveModulePreset")
            {
                cv::Object preset;
                preset.set ("type", type);
                preset.set ("name", name);
                preset.set ("settings", prop (payload, "settings"));
                kept.push_back (cv::Value (std::move (preset)));
            }
            root.set ("presets", kept);
        });
        modulePresetsLoaded = false;
        if (! saved)
        {
            emitError ("Could not write the module presets file.");
            return true;
        }
        emitState();
        return true;
    }

    if (cmd == "setPartKey")
    {
        // The part's song key. Every module that follows it hears the change at once; the
        // ones with a key of their own keep theirs.
        const auto partId = textOf (prop (payload, "partId"));
        const auto* part = rack->getPerformance().findPart (partId);
        if (part == nullptr)
        {
            emitError ("Unknown rack part.");
            return true;
        }
        const auto scale = textOf (propOr (payload, "scale", part->keyScale));
        if (! txt::contains (perf::scaleNames(), scale))
        {
            emitError ("Unknown scale: " + scale);
            return true;
        }
        rack->setPartKey (partId, intOf (propOr (payload, "root", part->keyRoot)), scale);
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "saveResponseProfile" || cmd == "removeResponseProfile")
    {
        // A keyboard's velocity/expression calibration, kept by name beside the catalogue.
        // Saving replaces a profile of the same name; the port hint is what makes a new
        // Velocity module start from it when that keyboard is connected.
        const auto name = txt::substring (txt::trim (textOf (prop (payload, "name"))), 0, 80);
        if (name.empty())
        {
            emitError ("A response profile needs a name.");
            return true;
        }
        if (options.dataDirectory == fs::path())
        {
            emitError ("Response profiles need a data folder, and this host has none.");
            return true;
        }
        const auto saved = updateSharedJsonObject (responseProfilesFile(), [&] (cv::Object& root)
        {
            std::vector<cv::Value> kept;
            if (const auto* list = arrayOf (prop (root, "profiles")))
                for (const auto& profile : *list)
                    if (textOf (prop (profile, "name")) != name)
                        kept.push_back (profile);
            if (cmd == "saveResponseProfile")
            {
                cv::Object profile;
                profile.set ("name", name);
                profile.set ("portHint", txt::substring (txt::trim (textOf (prop (payload, "portHint"))), 0, 80));
                // Only the calibration travels: which keyboard it is, not what this part does
                // with it (fixed velocity and the final scale stay per part).
                for (const auto* key : { "velocityCurve", "velocityCurveValues", "velocityInputMin",
                                         "velocityInputMax", "velocityOutputMin", "velocityOutputMax",
                                         "expressionSource", "expressionCc", "expressionCurve",
                                         "expressionCurveValues", "expressionInputMin", "expressionInputMax",
                                         "expressionOutputMin", "expressionOutputMax" })
                    if (objectOf (payload) != nullptr && objectOf (payload)->contains (key))
                        profile.set (key, prop (payload, key));
                kept.push_back (cv::Value (std::move (profile)));
            }
            root.set ("profiles", kept);
        });
        responseProfilesLoaded = false;
        responseProfilePortsAt = 0;
        if (! saved)
        {
            emitError ("Could not write the response profiles file.");
            return true;
        }
        emitState();
        return true;
    }

    if (cmd == "selectArticulation")
    {
        rack->selectArticulation (textOf (prop (payload, "partId")), textOf (prop (payload, "slotId")), textOf (prop (payload, "entryId")));
        return true;
    }

    if (cmd == "chordPad" || cmd == "chordStep")
    {
        // Playing, not editing: a pad of a Chords module struck (velocity 0 lets it go), or
        // its progression moved. Nothing is saved; the readout follows on the next drain.
        const auto partId = textOf (prop (payload, "partId"));
        const auto slotId = textOf (prop (payload, "slotId"));
        if (rack->getPerformance().findPart (partId) == nullptr)
        {
            emitError ("Unknown rack part.");
            return true;
        }
        const auto* fields = objectOf (payload);
        if (cmd == "chordPad")
            rack->triggerChordPad (partId, slotId, intOf (propOr (payload, "pad", 0)),
                                  intOf (propOr (payload, "velocity", 100)));
        else if (fields != nullptr && fields->contains ("step"))
            rack->moveChordProgression (partId, slotId, intOf (propOr (payload, "step", 0)), true);
        else
            rack->moveChordProgression (partId, slotId, intOf (propOr (payload, "delta", 1)), false);
        return true;
    }

    if (cmd == "clearKeyChord")
    {
        const auto partId = textOf (prop (payload, "partId"));
        auto* part = rack->getPerformance().findPart (partId);
        if (part == nullptr)
        {
            emitError ("Unknown rack part.");
            return true;
        }
        const auto key = intOf (propOr (payload, "key", -1));
        // The key forgets its chord; the chord stays in the set for other keys and pads.
        editChordModule (partId, textOf (prop (payload, "slotId")),
                         [key] (perf::MidiFxSettings& fx) { fx.mapKey (key, -1); return true; });
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "walkPartPreset")
    {
        // Prev/next preset on a part, VIP's front-panel walk: every library preset for the
        // part's plug-in class, in one predictable order — the factory program list by its
        // own indexes, then vendor .vstpreset files by name, then captured user state by
        // name — wrapping at the ends. The cursor is wherever the last preset load landed,
        // whichever source it came from.
        ensureLibrary();
        auto partId = textOf (prop (payload, "partId"));
        if (partId.empty())
            partId = rack->getPerformance().focusedPartId;

        const auto* part = rack->getPerformance().findPart (partId);
        if (part == nullptr)
        {
            emitError ("Unknown rack part.");
            return true;
        }
        if (part->pluginCeId.empty() && ! part->hardware)
        {
            emitError ("Load an instrument on this part first — presets walk what is loaded.");
            return true;
        }

        // A hardware part walks the patches captured from the same synth — the front-panel
        // prev/next VIP had for plug-ins, on a box that never had a preset browser at all.
        const auto candidates = orderedPartPresets (*part);

        if (candidates.empty())
        {
            emitError (part->hardware
                         ? "No patches in the library for " + hardwareInstrumentName (*part)
                             + " — capture one from the synth and save it."
                         : "No presets in the library for " + part->pluginName
                             + " — its factory sounds may only live in its own browser.");
            return true;
        }

        const auto delta = intOf (propOr (payload, "delta", 1)) < 0 ? -1 : 1;
        int position = -1;
        for (int i = 0; i < (int) candidates.size(); ++i)
            if (candidates[(size_t) i]->recordId == part->lastPresetRecordId)
                { position = i; break; }

        // No cursor yet (or its record is gone): next starts at the top, prev at the end.
        const auto next = position < 0
                            ? (delta > 0 ? 0 : candidates.size() - 1)
                            : (position + delta + candidates.size()) % candidates.size();

        std::function<void()> afterLoaded;
        if (rack->getPerformance().presetAudition.enabled)
            afterLoaded = [this, partId] { startPresetAudition (partId); };
        loadPresetRecord (*candidates[next], partId, std::move (afterLoaded));
        return true;
    }

    return false;
}


std::vector<const LibraryRecord*> InstrumentHostService::orderedPartPresets (const RackPart& part)
{
    const auto target = part.hardware ? hardwarePatchTarget (part) : part.pluginCeId;
    std::vector<const LibraryRecord*> candidates;
    for (const auto& record : library->allRecords())
        if (record.type == "preset" && ! record.missing
            && record.targetCeId == target
            && (record.sourceType == "hardwarePatch") == part.hardware)
            candidates.push_back (&record);

    const auto rankOf = [] (const LibraryRecord& r)
    { return r.sourceType == "programList" ? 0 : isVendorPresetSource (r.sourceType) ? 1 : 2; };
    const auto indexOf = [] (const LibraryRecord& r)
    { return presetProgramIndex (r.sourceLocator); };
    std::sort (candidates.begin(), candidates.end(),
               [&] (const LibraryRecord* a, const LibraryRecord* b)
               {
                   if (rankOf (*a) != rankOf (*b)) return rankOf (*a) < rankOf (*b);
                   if (rankOf (*a) == 0 && indexOf (*a) != indexOf (*b))
                       return indexOf (*a) < indexOf (*b);
                   const auto byName = txt::compareIgnoreCase (a->name, b->name);
                   if (byName != 0) return byName < 0;
                   return a->recordId < b->recordId;
               });
    return candidates;
}

std::vector<InstrumentHostService::SurfacePreset> InstrumentHostService::surfacePartPresets (const std::string& partId)
{
    ensureLibrary();
    std::vector<SurfacePreset> result;
    if (const auto* part = rack->getPerformance().findPart (partId))
        for (const auto* record : orderedPartPresets (*part))
            if (! record->hidden)
            {
                SurfacePreset sound { record->recordId, record->name, {}, {}, {} };
                if (cb::pathFromUtf8 (record->sourceLocator).is_absolute())
                    sound.folder = pathText (cb::pathFromUtf8 (record->sourceLocator).parent_path().filename());

                if (record->sourceType == "h2p")
                {
                    auto& groups = surfaceH2pGroups[record->recordId];
                    if (groups.fingerprint != record->fingerprint || groups.fingerprint.empty())
                    {
                        groups = {};
                        // ported: the old file input stream's first 16 KB, read with std::ifstream.
                        std::ifstream input (cb::pathFromUtf8 (record->sourceLocator), std::ios::binary);
                        std::string text;
                        if (input.is_open())
                        {
                            text.resize (16384);
                            input.read (text.data(), (std::streamsize) text.size());
                            text.resize ((size_t) std::max<std::streamsize> (0, input.gcount()));
                        }
                        if (txt::startsWith (txt::trimStart (text), "/*@Meta") && txt::contains (text, "*/"))
                        {
                            const auto lines = txt::lines (txt::upToFirstOccurrenceOf (text, "*/", false, false));
                            for (size_t i = 1; i < lines.size(); ++i)
                            {
                                const auto value = txt::trim (txt::unquoted (txt::trim (lines[i])));
                                if (txt::trim (lines[i - 1]) == "Bank:") groups.bank = value;
                                if (txt::trim (lines[i - 1]) != "Categories:") continue;
                                for (const auto& tag : txt::tokens (value, ","))
                                {
                                    auto levels = txt::tokens (tag, ":");
                                    for (auto& level : levels) level = txt::trim (level);
                                    txt::removeEmptyStrings (levels);
                                    if (! levels.empty()) groups.categories.push_back (levels);
                                }
                            }
                        }
                        if (input.is_open()) groups.fingerprint = record->fingerprint;
                    }
                    sound.bank = groups.bank;
                    sound.categories = groups.categories;
                }
                else if (! record->category.empty() && record->category != sound.folder)
                    sound.categories.push_back ({ record->category });
                result.push_back (std::move (sound));
            }
    return result;
}

void InstrumentHostService::loadSurfacePartPreset (const std::string& partId, const std::string& recordId)
{
    const auto* part = rack->getPerformance().findPart (partId);
    const auto* record = library->find (recordId);
    if (! part || ! record || record->type != "preset" || record->hidden || record->missing
        || record->targetCeId != (part->hardware ? hardwarePatchTarget (*part) : part->pluginCeId)
        || (record->sourceType == "hardwarePatch") != part->hardware)
        return;
    cv::Object cmd;
    cmd.set ("cmd", "loadLibraryRecord");
    cmd.set ("action", "replace");
    cmd.set ("partId", partId);
    cmd.set ("recordId", recordId);
    handleCommand (cv::Value (std::move (cmd)));
}

void InstrumentHostService::restoreSession()
{
    restoreSessionImpl (true);
}

void InstrumentHostService::restoreSessionImpl (bool includePerformance)
{
    if (sessionRestored)
        return;
    sessionRestored = true;

    createDirectoryQuietly (options.dataDirectory);

    // §17.3, before anything else touches disk: consume the risky-operation marker and, when
    // one was there, preserve the session that was live. The first save of this run would
    // otherwise overwrite the only copy of the state that produced the crash.
    if (recovery != nullptr)
        recovery->consumeAtStartup (performanceFile());

    {
        const std::scoped_lock lock (catalogLock);
        if (! catalog->loadFrom (catalogFile()))
            emitError ("The plug-in catalogue could not be read and was left untouched. "
                       "Scan results will not be saved until that file is repaired.");

        // Safe startup, active side (§17.1, §18.3.3): a leftover ACTIVE marker names the plug-in
        // that was live when the process died. Stage 7 recorded it as evidence for the
        // isolation decision §18.9.8 gates. Recording is not enough on its own — a module
        // counted and then loaded again on the very next start is a crash loop with a log
        // file attached — so the incident also makes the module a SUSPECT, and a suspect does
        // not load until somebody vouches for it. The evidence log is untouched by this: the
        // count is what a decision about isolation rests on, the suspect list is what keeps
        // the product startable in the meantime.
        if (activeMarker != nullptr)
        {
            const auto incident = activeMarker->consumePendingIncident();
            if (! incident.modulePath.empty())
            {
                pendingActiveIncident = incident;

                if (safeMode != nullptr)
                    safeMode->addSuspect (incident.modulePath, incident.name,
                                          "live when the last run ended abnormally",
                                          incident.count);
            }
        }

        // Safe startup: a leftover dead-man marker names the module that was on the scanner's
        // plate when something died abnormally. Quarantine it before anything loads.
        const auto suspect = PluginScannerCoordinator::pendingMarkerModule (options.dataDirectory);
        if (! suspect.empty())
        {
            catalog->recordFailure (suspect, PluginCatalog::fingerprintFor (cb::pathFromUtf8 (suspect)),
                                   "active during an abnormal termination", true);
            deleteFileQuietly (PluginScannerCoordinator::markerFile (options.dataDirectory));
            saveCatalog();
        }
    }

    if (fileExists (scanPathsFile()))
    {
        const auto parsed = fromJson (loadFileAsString (scanPathsFile()));
        if (const auto* arr = arrayOf (prop (parsed, "paths")))
            for (const auto& p : *arr)
                txt::addIfNotAlreadyThere (userScanPaths, textOf (p));
    }

    rack->prepare (options.sampleRate, options.blockSize);

    // Which Performance boots the rack, in order of who knows best: the user's own saved
    // session (only where persistence is on — the outer VST3's session arrives through
    // restoreFromVar from the DAW's chunk, and a file read would race it); otherwise the
    // product's shipped factory rack, so a generated product opens as the rack its author
    // built rather than empty. restoreFromVar suppresses both — the chunk it carries is
    // about to replace whatever this would load.
    const auto performanceSource = [this]() -> fs::path
    {
        if (options.persistSession && fileExists (performanceFile()))
            return performanceFile();
        if (fileExists (options.factoryPerformanceFile))
            return options.factoryPerformanceFile;
        return {};
    }();

    // The standalone's session file is shared by every running instance. Remember its exact
    // bytes (or its absence) before loading so a later save can detect another instance's
    // complete write rather than silently replacing it with stale state.
    if (options.persistSession)
    {
        performanceBaselineKnown = true;
        performanceBaselineExisted = fileExists (performanceFile());
        performanceBaselineText = performanceBaselineExisted
                                    ? loadFileAsString (performanceFile()) : std::string();
    }

    if (includePerformance && performanceSource != fs::path())
    {
        // Named, so a crash inside a vendor's setStateInformation says "restoring the session"
        // rather than leaving the next start to guess (§17.3 step 3).
        const SessionRecovery::ScopedOperation operation (recovery.get(), "restoreSession",
                                                          pathText (performanceSource.filename()));

        const auto sourceText = performanceSource == performanceFile()
                                  ? performanceBaselineText : loadFileAsString (performanceSource);
        Performance restored;
        const auto document = fromJson (sourceText);
        recoveryUsesCachedPlugInState = boolOf (propOr (document, "recoveryUsesCachedPlugInState", false));
        if (recoveryUsesCachedPlugInState)
            emitError ("The recovered startup rack includes last-known plug-in settings.");
        if (Performance::fromVar (document, restored))
        {
            if (options.confirmRackChangesOnClose)
                openingRackDocument = document;
            applyPerformance (std::move (restored));
        }
        else
        {
            if (performanceSource == performanceFile())
                performanceSavesBlocked = true;
            emitError (performanceSource == performanceFile()
                         ? "The saved rack session could not be read. It was left untouched, "
                           "and session saves are blocked so an empty rack cannot overwrite it."
                         : "The factory rack session could not be read; starting empty.");
        }
    }

    // A product's very first start, with no session yet: the show it was built with.
    if (includePerformance && performanceSource == fs::path())
        openFirstBuiltInShow();

    if (options.confirmRackChangesOnClose)
    {
        if (! openingRackDocument.isObject())
            openingRackDocument = rack->getPerformance().toVar();

        openingRackComparison = toJson (rack->captureState().toVar());
    }

    checkStateDigests();

    // The rig has proved itself: it restored, everything it named resolved, nothing was
    // refused and no stored state was damaged. THAT is a state worth being returned to — the
    // last saved session is the one that was live at the crash, which is exactly the state
    // under suspicion, so it cannot serve as the thing recovery goes back to.
    //
    // The run that FOLLOWS an interruption is excluded, and that is the point: it is restoring
    // the very state that was live when the last one died, and promoting it here would quietly
    // replace the offer the user is about to be shown with the thing they are being offered an
    // escape from. A later run that starts cleanly promotes it — two clean boots is evidence,
    // one is the state under suspicion loading once.
    if (recovery != nullptr && options.persistSession && performanceSource == performanceFile()
        && ! recovery->lastReport().interrupted
        && ! lastRestoreReport().degraded() && safeModeRefusals.empty()
        && stateDigestMismatches.empty())
        recovery->markKnownGood (performanceFile());

    // From here on a save is somebody changing the rig, and the show hears about it.
    showTracking = true;

    if (options.enableAudio)
        startAudio();
}

void InstrumentHostService::checkStateDigests()
{
    stateDigestMismatches.clear();

    const auto checkOne = [this] (const std::string& label, const std::string& blob,
                                  const std::string& storedHash)
    {
        // An empty hash is a state written before hashes existed. Unchecked, not damaged —
        // calling every pre-existing session corrupt would be a false alarm at scale.
        if (blob.empty() || storedHash.empty())
            return;

        if (SessionRecovery::hashState (blob) != storedHash)
            stateDigestMismatches.push_back (label + "'s saved state does not match the digest stored "
                                               "with it; it was kept and loaded anyway.");
    };

    const auto& performance = rack->getPerformance();

    const auto checkChain = [&checkOne] (const std::vector<EffectSlot>& chain)
    {
        for (const auto& slot : chain)
            checkOne (! slot.pluginName.empty() ? slot.pluginName : slot.effectId,
                      slot.stateBlobBase64, slot.stateBlobHash);
    };

    for (const auto& part : performance.parts)
    {
        checkOne (! part.pluginName.empty() ? part.pluginName : part.partId,
                  part.stateBlobBase64, part.stateBlobHash);
        checkChain (part.effects);
    }

    checkChain (performance.masterEffects);
    for (const auto& chain : performance.returns)
        checkChain (chain.effects);
}

SessionRecovery::Report InstrumentHostService::recoveryReport() const
{
    return recovery != nullptr ? recovery->lastReport() : SessionRecovery::Report();
}

void InstrumentHostService::acknowledgeRecoveryReport()
{
    if (recovery != nullptr)
        recovery->acknowledgeReport();
}

bool InstrumentHostService::restoreLastKnownGood()
{
    if (recovery == nullptr)
        return false;

    const auto good = recovery->lastKnownGoodFile();
    if (! fileExists (good))
        return false;

    Performance restored;
    if (! Performance::fromVar (fromJson (loadFileAsString (good)), restored))
    {
        emitError ("The last known good session could not be read.");
        return false;
    }

    {
        const SessionRecovery::ScopedOperation operation (recovery.get(), "restoreLastKnownGood",
                                                          pathText (good.filename()));
        applyPerformance (std::move (restored));
    }

    // The rig on screen is now the recovered one, so the live session file must agree — a
    // recovery the next start silently undoes is not a recovery.
    savePerformance();
    checkStateDigests();
    return true;
}

void InstrumentHostService::applyPerformance (Performance&& performance, std::vector<std::string>* keptPlugins)
{
    if (macroLearning) finishMacroLearn(false, {});
    rangeCapture = {};
    pageTouches.clear();
    swapReviews.clear();
    pageCopyReview=cv::Value();
    pendingSongRigs.clear();
    practiceSession->stop();
    practiceListening = false;
    editorVisits.clear();
    finishSoundcheck();
    midiPickups.clear();
    faderPickups = {};
    if (! restoringEditHistory)
    {
        editHistory.clear();
        historyRestorationPending = false;
        historyUnloadedParts.clear();
    }
    // A document restore replaces the complete live environment. Runtime-only capture and
    // replay state must not survive it, otherwise a newly loaded rig could receive events
    // that were recorded against the previous one.
    performanceRecording = false;
    performanceRecordingTake = {};
    performanceRecordingStartSample = 0;
    performanceRecordingMidiCursor = 0;
    performanceRecordingMidi.clear();
    rack->getEngine().clearReplayMidi();
    performanceReplay = {};
    pendingSetlistRecall = {};
    failovers.clear();
    currentSurfacePageId.clear();
    requestedSurfacePageId.clear();
    requestedSurfacePageForSong = false;

    clearHardwareRead();
    hardwareProfiles.clear();
    ++panelEpoch;
    if(options.closeLayout) options.closeLayout();
    closeHardwarePanel();
    sequenceCapturing = false;
    queuedCommands.clear();
    sequenceRamps.clear();
    sceneSequencePaths.clear();
    if(auto* oldInput=rack->inputTools(beatbox.input))oldInput->beatbox.stop();
    beatbox={};buildRecordPads=false;kitProbe={};sampleAuditions.clear();liveKitMutes.clear();heldBuildPads.clear();kitGrooveHistory.clear();drumReleases.clear();stepFxBases.clear();
    pendingScenes.clear();
    sceneMorph = {};
    pendingArrangementLaunches.clear();
    arrangementPlaying = false;
    songToStart.clear();
    songCursorId.clear();
    songCursor = 0.0;
    songStoppedAt = -1.0;
    shownAtCursor = false;
    arrangementCurrentIndex = -1;
    arrangementQueuedIndex = -1;
    arrangementItemStartPpq = 0.0;
    arrangementStopAtPpq = -1.0;
    modulationSourceValues.clear();
    midiLfoRuntimes.clear();
    midiLfoLastSentValue.clear();
    midiLfoLastSentSeconds.clear();
    lastMidiLfoActivitySeconds = 0.0;
    envelopeRuntimes.clear();
    lastEnvelopeActivitySeconds = 0.0;
    msegRuntimes.clear();
    lastMsegActivitySeconds = 0.0;
    randomModulatorRuntimes.clear();
    lastRandomModulatorActivitySeconds = 0.0;
    applyingModulation = false;
    midiLoopRecording = false;
    midiLoopOverdub = false;
    midiLoopTargetClipId = {};
    midiLoopStartSample = 0;
    midiLoopStartPhasePpq = 0.0;
    fillPedalStates.clear();
    gestureRecording = false;
    gestureReplace = false;
    gestureTruncated = false;
    gestureTargetClipId = {};
    lastGestureClipId = {};
    gestureStartSample = 0;
    gestureStartPhasePpq = 0.0;
    gesturePoints.clear();

    if (! restoringEditHistory)
        for (auto& part : performance.parts)
            if (part.liveInput) part.mute = true;
    std::vector<std::string> kept;
    for (const auto& unresolved : rack->loadModel (std::move (performance), ! consumingSetlistPreloadRecordId.empty(),
                                                   keptPlugins != nullptr ? &kept : nullptr))
        if (! restoringEditHistory || ! txt::contains (historyUnloadedParts, unresolved.partId))
            requestInstrument (unresolved.partId, unresolved.ceId);

    const auto& songs = rack->getPerformance().setlist;
    if (consumingSetlistPreloadRecordId.empty() && isPositiveAndBelow (songs.currentIndex, songs.items.size()))
        selectSongBacking (songs.items[songs.currentIndex].backing);
    else selectSongBacking ({});   // not the rack's own call: this one clears the parts' MIDI backing too

    // The Stage 5 halves of the manifest load through their own transaction; a class that
    // fails to resolve leaves its slot unresolved-and-repairable, same as an instrument.
    const auto& model = rack->getPerformance();
    std::vector<std::pair<std::string, std::string>> effectLoads;
    for (const auto& part : model.parts)
        for (const auto& slot : part.effects)
            if (! slot.pluginCeId.empty())
                effectLoads.push_back ({ slot.effectId, slot.pluginCeId });
    for (const auto& slot : model.masterEffects)
        if (! slot.pluginCeId.empty())
            effectLoads.push_back ({ slot.effectId, slot.pluginCeId });
    for (const auto& chain : model.returns)
        for (const auto& slot : chain.effects)
            if (! slot.pluginCeId.empty())
                effectLoads.push_back ({ slot.effectId, slot.pluginCeId });
    for (const auto& chain : model.buses)
        for (const auto& slot : chain.effects)
            if (! slot.pluginCeId.empty())
                effectLoads.push_back ({ slot.effectId, slot.pluginCeId });

    for (const auto& [effectId, ceId] : effectLoads)
        if (! txt::contains (kept, effectId))
            requestEffect (effectId, ceId);

    // A kept plug-in took its new state in place: read its parameters afresh, as a load does,
    // silence what it was playing (its part's note tracking started over), and send its tuning.
    for (const auto& targetId : kept)
    {
        attachParameters (targetId);
        if (const auto* part = model.findPart (targetId); part != nullptr)
        {
            rack->panicPart (targetId);
            deliveredTunings.erase (targetId);
            if (part->microtuningEnabled && model.microtuning.enabled)
                sendMicrotuningToPart (targetId, false);
        }
    }
    if (keptPlugins != nullptr)
        *keptPlugins = std::move (kept);

    // The Stage 6 half: transport defaults become live, and the patterns compile so the
    // engine has something to play the moment a clip is launched.
    auto& transport = rack->getEngine().getTransport();
    transport.setTempo (model.transport.tempo);
    transport.setTimeSignature (model.transport.timeSignatureNumerator,
                                model.transport.timeSignatureDenominator);
    if (model.transport.externalClock && (linkConsentPending || transport.linkPeers() >= 0)) setLinkEnabled (false);
    transport.setExternalClockEnabled (model.transport.externalClock);
    recompilePerformance();

    // Hardware parts reconnect their ports and recall their program; a port that is gone
    // shows up as the part's diagnostic, never as a silent no-op.
    std::vector<std::string> hardwarePartIds;
    for (const auto& part : model.parts)
        if (part.hardware)
            hardwarePartIds.push_back (part.partId);
    for (const auto& partId : hardwarePartIds)
    {
        openHardwareMidi (partId);
        if (! restoringEditHistory) rack->sendHardwareProgram (partId); // edit undo never transmits a hardware patch
    }
    // Plug-in MIDI outputs open afresh: the loaded parts' senders hold no port yet.
    pluginMidiErrors.clear();
    resolvedPluginOutputs.clear();
    for (const auto& part : model.parts)
        if (! part.hardware && ! part.liveInput) openPluginMidi (part.partId, true);

    // Total recall: a captured patch goes home, but never silently and never by default.
    // "always" is a decision the owner of that synth already made for that part; "ask" puts
    // the question to them, because the thing on the other end of that cable may not be the
    // thing that was there when the patch was captured, and transmitting a dump at it
    // uninvited can overwrite an edit buffer somebody is standing in front of.
    std::vector<std::string> askParts, askNames;
    for (const auto& partId : hardwarePartIds)
    {
        const auto* part = model.findPart (partId);
        if (restoringEditHistory || part == nullptr || part->hardwarePatchBase64.empty())
            continue;

        if (part->hardwareRestore == "always")
            queueHardwarePatchSend (partId);
        else if (part->hardwareRestore != "never")
        {
            askParts.push_back (partId);
            askNames.push_back (! part->hardwarePatchName.empty() ? part->hardwarePatchName
                                                               : part->pluginName);
        }
    }

    if (! askParts.empty() && options.emit != nullptr)
    {
        std::vector<cv::Value> asks;
        for (size_t i = 0; i < askParts.size(); ++i)
        {
            cv::Object obj;
            obj.set ("partId", askParts[i]);
            obj.set ("patchName", askNames[i]);
            asks.push_back (cv::Value (std::move (obj)));
        }
        cv::Object payload;
        payload.set ("parts", asks);
        options.emit ("instrumentHostHardwarePatchPrompt", cv::Value (std::move (payload)));
    }

    // Virtual mixer destinations can be recalled immediately; plug-in destinations are
    // applied from attachParameters as each asynchronous instance becomes available.
    applyAllModulationRoutes();
    restartAudioIfNeeded();
    refreshSetlistPreloads();
}

void InstrumentHostService::requestInstrument (const std::string& partId, const std::string& ceId,
                                               std::function<void (cr::Processor&)> afterCommit,
                                               std::function<void (bool, const std::string&)> completion,
                                               bool failoverAttempt,
                                               std::optional<std::string> primedState, PartHistoryEdit edit)
{
    std::string descriptionXml, refusal;
    ClassInfoForCommit info;
    bool pluginLimit = false;

    // Emitting under catalogLock would deadlock — buildStatePayload takes the same lock —
    // so refusals are carried out of the block and spoken after it.
    {
        const std::scoped_lock lock (catalogLock);
        const ModuleRecord* module = nullptr;
        const auto* record = findClass (ceId, &module);

        if (const auto* part = rack->getPerformance().findPart (partId); part != nullptr && part->liveInput)
            refusal = "Add effects to the live input, or load the instrument into an instrument part.";
        else if (ceId == OneShotSampler::classId)
        {
            if(!rack->partHasInstrument(partId) && loadedPartCount()>=entitlements().maxLoadedParts)
            {
                refusal="The rack has reached its loaded instrument limit.";
                pluginLimit = true;
            }
            else info={ceId,{},"Sample pads","HoSTage"};
        }
        else if (record == nullptr || module == nullptr)
        {
            refusal = "Instrument not in the catalogue: " + ceId;
        }
        else if (const auto why = module->unavailableReason(); ! why.empty())
        {
            // One sentence for every reason a module cannot be offered — quarantine, absence
            // and now the wrong architecture (§17.2). Three separate checks here would drift.
            refusal = "Module is " + why + ": " + module->path;
        }
        else if (const auto blocked = safeModeRefusal (module->path); ! blocked.empty())
        {
            // Safe startup (§17.1, §18.3.3). Recorded per module as well as spoken, so the
            // restore report can say the part was REFUSED rather than merely missing — the
            // difference matters: one is repaired by installing something, the other by
            // clicking "load it anyway".
            refusal = record->name + " was " + blocked;
            safeModeRefusals[module->path] = blocked;
        }
        else if (const auto allowed = entitlements();
                 ! rack->partHasInstrument (partId) && loadedPartCount() >= allowed.maxLoadedParts)
        {
            // §26.2's free tier loads "one plug-in". Replacing the one already loaded is not
            // an extra plug-in and is deliberately allowed — the free edition is a product
            // somebody uses, not a demonstration they get one shot at.
            pluginLimit = true;
            refusal = allowed.maxLoadedParts == 1
                        ? "The " + allowed.label() + " edition loads one plug-in at a time. "
                          "Replace the one already loaded, or unload it first — the keyboard, "
                          "the pages and the mappings all keep working."
                        : "The " + allowed.label() + " edition loads "
                            + std::to_string (allowed.maxLoadedParts) + " plug-ins at a time.";
        }
        else
        {
            descriptionXml = record->descriptionXml;
            info = { record->ceId, module->path, record->name, record->vendor };
        }
    }

    if (! refusal.empty())
    {
        if (completion != nullptr)
            completion (false, refusal);
        // Somebody loading a plug-in (its edit has a name) gets the popup; a rack being restored,
        // which may ask once for each of its parts, only the line.
        if (! pluginLimit || edit.label.empty() || ! refusedByPluginLimit())
            emitError (refusal);
        emitState();
        return;
    }

    // A deliberate selection owns this slot from now on. Cancelling its old recovery before the
    // generation ticket is minted prevents a scheduled automatic retry from superseding what the
    // user just chose, even when both asynchronous constructors finish in the opposite order.
    if (! failoverAttempt)
        failovers.erase (partId);

    const auto generation = rack->beginLoad (partId);
    if (generation == 0)
    {
        if (completion != nullptr)
            completion (false, "Unknown rack part.");
        emitError ("Unknown rack part.");
        return;
    }

    auto preloaded = takePreloadedProcessor (partId, ceId, false);
    const bool statePrepared = preloaded != nullptr;
    if(!preloaded && ceId==OneShotSampler::classId)
        preloaded=std::make_unique<OneShotSampler>(options.dataDirectory / ("Backing files"));
    if (preloaded == nullptr && options.instantiate == nullptr)
    {
        if (completion != nullptr)
            completion (false, "No instrument instantiator is configured.");
        emitError ("No instrument instantiator is configured.");
        return;
    }

    if (!restoringEditHistory && edit.label.empty()) editHistory.clear();
    ++historyPendingLoads;
    instrumentLoadsInFlight[partId] = generation;
    const auto asked = newestLoadAsked[partId] = ++loadsAsked;
    emitState();
    const auto activeLoad = activeMarker && ! preloaded ? activeMarker->markActive (info.modulePath, info.name) : 0;
    const auto operation = recovery && ! preloaded ? recovery->beginOperation ("loadInstrument", info.name) : 0;
    // Restored plug-ins can finish loading after the show starts tracking edits.
    const bool markShowChanged = showTracking && ! openingShow;
    auto finishLoad =
        [this, operation, activeLoad, markShowChanged, aliveToken = alive, partId, generation, asked, info, statePrepared, primedState = std::move (primedState),
         afterCommit = std::move (afterCommit), completion = std::move (completion), edit=std::move(edit)]
        (std::unique_ptr<cr::Processor> instrument, const std::string& error,
         bool completedInstantiation)
        {
            if (! aliveToken->load())
                return;
            --historyPendingLoads;
            if (const auto inFlight = instrumentLoadsInFlight.find (partId);
                inFlight != instrumentLoadsInFlight.end() && inFlight->second == generation)
                instrumentLoadsInFlight.erase (inFlight);
            const auto historyLoad = restoringEditHistory || historyRestorationPending;
            const ScopeGuard finishHistoryLoad { [this, historyLoad]
            {
                if (! historyLoad) return;
                editHistory.expectedModel = historyModel();
                if (historyPendingLoads == 0) historyRestorationPending = false;
                emitState();
            } };

            // Survived construction: whatever happens next is not attributable to this load.
            if (completedInstantiation && activeMarker != nullptr)
                activeMarker->clear (activeLoad);
            if (completedInstantiation && recovery != nullptr)
                recovery->endOperation (operation);

            if (instrument == nullptr)
            {
                const auto message = "Could not load " + info.name
                                   + (! error.empty() ? ": " + error : std::string());
                if (completion != nullptr)
                    completion (false, message);
                emitError (message);
                emitState();
                return;
            }

            // The replacement tears down this part's card through the rack hook; remember it
            // so the card can come straight back without disturbing the rest of the stack.
            const bool editorWasHere = txt::contains (editorTargetIds, partId);

            const auto before=! edit.label.empty() && !historyLoad ? partHistorySnapshot(partId,edit.newPart,edit.replacesChain) : std::string();
            const auto* previous = rack->getPerformance().findPart(partId);
            const bool review = previous && ! previous->pluginCeId.empty() && previous->pluginCeId != info.ceId
                && ! edit.label.empty() && !edit.newPart && !stageLocked && !historyLoad && !isPlayer();
            const auto oldClass = review ? previous->pluginCeId : std::string();
            const auto oldName = review ? previous->pluginName : std::string();
            ParameterInventory oldInventory;
            if (review && partParameters.contains(partId)) oldInventory = *partParameters.at(partId).inventory;
            // An older load is refused here as well as by the rack's ticket, which can repeat
            // once a rack has been loaded in between (HostService.h, newestLoadAsked).
            const auto newest = newestLoadAsked.find (partId);
            if (newest == newestLoadAsked.end() || newest->second != asked
                || ! rack->commitLoad (partId, generation, std::move (instrument),
                                       { info.ceId, info.modulePath, info.name, info.vendor },
                                       primedState, statePrepared))
            {
                // Superseded by a newer selection, or the part left in the meantime — the
                // rack host's ticket refused it, which is the designed outcome, not a fault.
                if (completion != nullptr)
                    completion (false, "The load was superseded before it could commit.");
                emitState();
                return;
            }

            deliveredTunings.erase (partId);
            if (afterCommit != nullptr)
                if (auto* committed = rack->getInstrument (partId))
                    afterCommit (*committed);

            // The live instrument is here, so anything standing in for it steps aside. One
            // place, because every route that loads an instrument comes through this commit.
            handOffAudition (partId);

            attachParameters (partId);
            // A plug-in that brought a program list just put sounds into the library; the
            // browser only knows if it is told, and emitState does not carry the library.
            if (ingestProgramList (partId))
                emitLibrary (*libraryView);
            if (txt::equalsIgnoreCase (info.name, "TyrellN6") && txt::equalsIgnoreCase (info.vendor, "u-he"))
            {
                syncTyrellPresetName (partId);
                if (! checkedTyrellPresetLibrary && options.includeDefaultScanRoots)
                {
                    checkedTyrellPresetLibrary = true;
                    bool hasFiles = false;
                    for (const auto& record : library->allRecords())
                        if (record.targetCeId == info.ceId && record.sourceType == "h2p" && ! record.missing)
                        { hasFiles = true; break; }
                    if (! hasFiles) scanVstPresets();
                }
            }
            if (const auto* loadedPart = rack->getPerformance().findPart (partId);
                loadedPart != nullptr && loadedPart->microtuningEnabled
                    && rack->getPerformance().microtuning.enabled)
                sendMicrotuningToPart (partId, false);

            if (editorWasHere)
                showEditorFor (partId);

            recordPartHistory(before,edit.label+" · "+info.name);
            if (review)
                offerSwap(partId,oldClass,oldName,oldInventory,
                          ! before.empty() && !editHistory.undo.empty() ? editHistory.undo.back().time : -1);
            if (completion != nullptr)
                completion (true, {});
            savePerformance (markShowChanged);
            emitState();
            scheduleEditorPrewarm (partId);
        };

    if (preloaded != nullptr)
    {
        finishLoad (std::move (preloaded), {}, false);
        return;
    }

    // The callback can arrive after this service is gone (an async load racing shutdown);
    // the alive token is the same pattern the editor's bridge used for its update check.

    options.instantiate (descriptionXml, options.sampleRate, options.blockSize,
        [finishLoad = std::move (finishLoad)]
        (std::unique_ptr<cr::Processor> instrument, const std::string& error) mutable
        {
            finishLoad (std::move (instrument), error, true);
        });
}

void InstrumentHostService::requestEffect (
    const std::string& effectId, const std::string& ceId,
    std::function<void (bool, const std::string&)> completion,
    bool failoverAttempt, std::string historyLabel, bool newSlot,bool partOfChain)
{
    std::string descriptionXml, refusal;
    ClassInfoForCommit info;

    {
        const std::scoped_lock lock (catalogLock);
        const ModuleRecord* module = nullptr;
        const auto* record = findClass (ceId, &module);

        if (record == nullptr || module == nullptr)
            refusal = "Effect not in the catalogue: " + ceId;
        else if (const auto why = module->unavailableReason(); ! why.empty())
            refusal = "Module is " + why + ": " + module->path;
        else if (const auto blocked = safeModeRefusal (module->path); ! blocked.empty())
        {
            refusal = record->name + " was " + blocked;
            safeModeRefusals[module->path] = blocked;
        }
        else
        {
            descriptionXml = record->descriptionXml;
            info = { record->ceId, module->path, record->name, record->vendor };
        }
    }

    if (! refusal.empty())
    {
        if (completion != nullptr)
            completion (false, refusal);
        emitError (refusal);
        emitState();
        return;
    }

    auto* effectSlot = rack->getPerformance().findEffect (effectId);
    if (effectSlot == nullptr)
    {
        if (completion != nullptr)
            completion (false, "Unknown effect.");
        emitError ("Unknown effect.");
        return;
    }

    if (! failoverAttempt)
        failovers.erase (effectId);

    rack->primeEffectSlot (effectId, { info.ceId, info.modulePath, info.name, info.vendor },
                          effectSlot->stateBlobBase64);

    const auto generation = rack->beginEffectLoad (effectId);
    auto preloaded = generation != 0 ? takePreloadedProcessor (effectId, ceId, true)
                                     : std::unique_ptr<cr::Processor>();
    if (generation == 0 || (preloaded == nullptr && options.instantiate == nullptr))
    {
        const auto message = generation == 0 ? std::string ("Unknown effect.")
                                              : std::string ("No instrument instantiator is configured.");
        if (completion != nullptr)
            completion (false, message);
        emitError (message);
        return;
    }

    if (! restoringEditHistory && !partOfChain && historyLabel.empty()) editHistory.clear();
    ++historyPendingLoads;
    const auto asked = newestLoadAsked[effectId] = ++loadsAsked;
    emitState();
    const auto activeLoad = activeMarker && ! preloaded ? activeMarker->markActive (info.modulePath, info.name) : 0;
    const auto operation = recovery && ! preloaded ? recovery->beginOperation ("loadEffect", info.name) : 0;
    // Restored plug-ins can finish loading after the show starts tracking edits.
    const bool markShowChanged = showTracking && ! openingShow;
    auto finishLoad = [this, operation, activeLoad, markShowChanged, aliveToken = alive, effectId, generation, asked, info, historyLabel, newSlot, statePrepared = preloaded != nullptr,
                       completion = std::move (completion)]
        (std::unique_ptr<cr::Processor> effect, const std::string& error,
         bool completedInstantiation)
        {
            if (! aliveToken->load())
                return;
            --historyPendingLoads;
            const auto historyLoad = restoringEditHistory || historyRestorationPending;
            const ScopeGuard finishHistoryLoad { [this, historyLoad]
            {
                if (! historyLoad) return;
                editHistory.expectedModel = historyModel();
                if (historyPendingLoads == 0) historyRestorationPending = false;
                emitState();
            } };

            if (completedInstantiation && activeMarker != nullptr)
                activeMarker->clear (activeLoad);
            if (completedInstantiation && recovery != nullptr)
                recovery->endOperation (operation);

            if (effect == nullptr)
            {
                const auto message = "Could not load " + info.name
                                   + (! error.empty() ? ": " + error : std::string());
                if (completion != nullptr)
                    completion (false, message);
                emitError (message);
                emitState();
                return;
            }

            const bool editorWasHere = txt::contains (editorTargetIds, effectId);

            const auto before = ! historyLabel.empty() && ! historyLoad
                              ? effectHistorySnapshot (effectId, newSlot) : std::string();

            // As for an instrument: the rack's ticket can repeat after a rack was loaded.
            const auto newest = newestLoadAsked.find (effectId);
            if (newest == newestLoadAsked.end() || newest->second != asked
                || ! rack->commitEffectLoad (effectId, generation, std::move (effect),
                                             { info.ceId, info.modulePath, info.name, info.vendor }, statePrepared))
            {
                if (completion != nullptr)
                    completion (false, "The load was superseded before it could commit.");
                emitState();   // superseded or the slot left — the ticket's designed refusal
                return;
            }

            attachParameters (effectId);
            if (ingestProgramList (effectId)) emitLibrary (*libraryView);

            if (editorWasHere)
                showEditorForEffect (effectId);

            if (completion != nullptr)
                completion (true, {});
            recordPartHistory (before, historyLabel + " · " + info.name);
            savePerformance (markShowChanged);
            emitState();
            scheduleEditorPrewarm (effectId);
        };

    if (preloaded != nullptr)
    {
        finishLoad (std::move (preloaded), {}, false);
        return;
    }


    options.instantiate (descriptionXml, options.sampleRate, options.blockSize,
        [finishLoad = std::move (finishLoad)]
        (std::unique_ptr<cr::Processor> effect, const std::string& error) mutable
        {
            finishLoad (std::move (effect), error, true);
        });
}

cr::Processor* InstrumentHostService::targetProcessor (const std::string& targetId) const
{
    if (auto* instrument = rack->getInstrument (targetId))
        return instrument;
    return rack->getEffect (targetId);
}

void InstrumentHostService::scheduleEditorPrewarm (const std::string& targetId)
{
    // attachParameters and emitState can leave delayed parameter snapshots and label requests
    // behind the load callback. Give that tail time to arrive, then require the control pipe to
    // have been quiet too. A retry is cheap and avoids making ordinary setup calls report busy
    // while a vendor GUI spends roughly half a second constructing on its message thread.
    auto attempt = std::make_shared<std::function<void()>>();
    const std::weak_ptr<std::function<void()>> weakAttempt = attempt;
    *attempt = [this, aliveToken = alive, targetId, weakAttempt]
    {
        if (! aliveToken->load())
            return;
        if (prewarmWorkerEditorIfIdle (targetProcessor (targetId), 500))
            return;
        if (auto next = weakAttempt.lock())
            postAfter (500, [next] { (*next)(); });
    };
    postAfter (2500, [attempt] { (*attempt)(); });
}

std::string InstrumentHostService::targetClassCeId (const std::string& targetId) const
{
    if (const auto* part = rack->getPerformance().findPart (targetId))
        return part->pluginCeId;
    if (const auto* slot = rack->getPerformance().findEffect (targetId))
        return slot->pluginCeId;
    return {};
}

std::string InstrumentHostService::targetDisplayName (const std::string& targetId) const
{
    if (const auto* part = rack->getPerformance().findPart (targetId))
        return part->hardware ? (! part->midiOutputName.empty() ? part->midiOutputName
                                                                   : std::string ("Hardware"))
                              : part->pluginName;
    if (const auto* slot = rack->getPerformance().findEffect (targetId))
        return slot->pluginName;
    if (rack->getPerformance().findMacro (targetId) != nullptr)
        return "Macro";
    return {};
}

void InstrumentHostService::beginEditorVisit(const std::string& id)
{
    if(editorVisits.contains(id) || restoringEditHistory || historyRestorationPending || ! historyBlockedReason().empty()) return;
    auto* processor=rack->getInstrument(id);
    if(!processor) processor=rack->getEffect(id);
    if(!processor) return;
    auto blob=rack->captureTargetBlob(id);
    if(!blob || blob->size()>(size_t) HostEditHistory::maxBytes) return;
    EditorVisit visit;
    visit.classId=targetClassCeId(id);
    visit.blob=std::move(*blob);
    if(const auto* part=rack->getPerformance().findPart(id))
    { visit.presetId=part->lastPresetRecordId; visit.presetName=part->lastPresetName; }
    for(auto* param:processorParameters(*processor)) visit.values.push_back(param->getValue());
    editorVisits.emplace(id,std::move(visit));
}

void InstrumentHostService::finishEditorVisit(const std::string& id)
{
    if(id.empty())
    {
        while(!editorVisits.empty()) finishEditorVisit(std::string(editorVisits.begin()->first));
        return;
    }
    auto it=editorVisits.find(id);
    if(it==editorVisits.end()) return;
    auto visit=std::move(it->second);
    editorVisits.erase(it);
    if(restoringEditHistory || ! historyBlockedReason().empty() || visit.classId!=targetClassCeId(id)) return;
    auto blob=rack->captureTargetBlob(id);
    if(!blob || *blob==visit.blob) return;
    auto model=rack->getPerformance();
    auto* processor=rack->getInstrument(id);
    if(auto* part=model.findPart(id))
    {
        part->stateBlobBase64=visit.blob;
        part->stateBlobHash=SessionRecovery::hashState(visit.blob);
        part->lastPresetRecordId=visit.presetId;
        part->lastPresetName=visit.presetName;
    }
    else if(auto* fx=model.findEffect(id))
    {
        fx->stateBlobBase64=visit.blob;
        fx->stateBlobHash=SessionRecovery::hashState(visit.blob);
        processor=rack->getEffect(id);
    }
    if(!processor) return;
    std::vector<std::string> changed;
    const auto params=processorParameters(*processor);
    for(size_t i=0;i<std::min(params.size(),visit.values.size());++i)
        if(std::abs(params[i]->getValue()-visit.values[i])>1.0e-6f)
            changed.push_back(params[i]->getName(48));
    auto label=processor->name()+" editor";
    if(!changed.empty()) label+=" · "+txt::join(changed,", ",0,2);
    if(changed.size()>2) label+=" and "+std::to_string(changed.size()-2)+" more";
    auto state=model.toVar();
    std::vector<cv::Value> unloaded;
    for(const auto& part:model.parts)
        if(! part.pluginCeId.empty() && !rack->partHasInstrument(part.partId)) unloaded.push_back(part.partId);
    objectOf (state)->set("historyUnloadedParts",unloaded);
    objectOf (state)->set("historyRestoreTarget",id);
    recordPartHistory(toJson(state),label);
}

void InstrumentHostService::showEditorForEffect (const std::string& effectId)
{
    auto* effect = rack->getEffect (effectId);
    const auto* slot = rack->getPerformance().findEffect (effectId);
    if (effect == nullptr || slot == nullptr)
    {
        hideEditor (effectId);
        return;
    }
    if (editorCannotBeShown (*effect) || showFloatingOnly (effectId, *effect))
        return;

    if (txt::contains (floatingEditorIds, effectId))
    {
        txt::removeString (floatingEditorIds, effectId);
        if (options.editorWindows.close != nullptr)
            options.editorWindows.close (effectId);
    }

    beginEditorVisit(effectId);
    txt::addIfNotAlreadyThere (editorTargetIds, effectId);
    if (options.editorPane.show != nullptr)
        options.editorPane.show (effectId, *effect,
                                 ! slot->pluginName.empty() ? slot->pluginName
                                                               : std::string ("Effect"));
}

void InstrumentHostService::applyMacroValue (const Macro& macro)
{
    // Macro-driven layer crossfades are audio gains in the rack, not parameter bindings.
    // Publish the value even when this macro has no ordinary fan-out targets.
    rack->setLayerMacroValue (macro.macroId, macro.value);

    // The same mapped write the page slots use — every fan-out target through the central
    // parameter path, unresolved ones skipped (and shown as such in state). Mixer and send
    // addresses ride the same fan-out; "@macro" is refused at assignment, so no loops.
    for (const auto& target : macro.targets)
        if (bindingResolves (target))
            writeMappedBinding (target, macro.value);
}

void InstrumentHostService::showEditorFor (const std::string& partId)
{
    const auto* part = rack->getPerformance().findPart (partId);
    auto* instrument = rack->getInstrument (partId);

    if (part == nullptr || instrument == nullptr)
    {
        hideEditor (partId);
        return;
    }
    if (editorCannotBeShown (*instrument) || showFloatingOnly (partId, *instrument))
        return;

    // Docking a floating part moves its one editor back into the stack; its window closes first.
    if (txt::contains (floatingEditorIds, partId))
    {
        txt::removeString (floatingEditorIds, partId);
        if (options.editorWindows.close != nullptr)
            options.editorWindows.close (partId);
    }

    beginEditorVisit(partId);
    txt::addIfNotAlreadyThere (editorTargetIds, partId);
    if (options.editorPane.show != nullptr)
        options.editorPane.show (partId, *instrument,
                                 ! part->pluginName.empty() ? part->pluginName
                                                               : std::string ("Instrument"));
}

bool InstrumentHostService::showFloatingOnly (const std::string& id, cr::Processor& processor)
{
    auto* proxy = dynamic_cast<IsolatedPluginProxy*> (&processor);
    if (! proxy || ! proxy->floatingEditorOnly()) return false;
    beginEditorVisit (id);
    txt::addIfNotAlreadyThere (floatingEditorIds, id);
    if (options.editorWindows.show) options.editorWindows.show (id, processor, processor.name());
    return true;
}

bool InstrumentHostService::editorCannotBeShown (cr::Processor& processor)
{
    if (builtin::isEffect (processor)) return true;   // set in the dock; it has no window
    const auto* proxy = dynamic_cast<IsolatedPluginProxy*> (&processor);
    if (proxy == nullptr || proxy->hasEditor() || proxy->editorNote().empty())
        return false;
    emitError (proxy->editorNote() + ".");
    return true;
}

void InstrumentHostService::hideEditor (const std::string& targetId)
{
    if (! targetId.empty())
    {
        if (! txt::contains (editorTargetIds, targetId))
            return;

        txt::removeString (editorTargetIds, targetId);
        if (options.editorPane.close != nullptr)
            options.editorPane.close (targetId);
        return;
    }

    forgetDockedEditorReopens();
    if (editorTargetIds.empty())
        return;

    editorTargetIds.clear();
    if (options.editorPane.closeAll != nullptr)
        options.editorPane.closeAll();
}

void InstrumentHostService::forgetDockedEditorReopens()
{
    for (auto& [targetId, retry] : failovers)
        if (retry.editor == EditorPlace::docked)
            retry.editor = EditorPlace::none;
    std::erase_if (performanceReplay.editors, [] (const auto& open) { return open.second == EditorPlace::docked; });
}

InstrumentHostService::EditorPlace InstrumentHostService::openEditorPlace (const std::string& targetId) const
{
    if (txt::contains (floatingEditorIds, targetId)) return EditorPlace::floating;
    if (txt::contains (editorTargetIds, targetId))   return EditorPlace::docked;
    return EditorPlace::none;
}

bool InstrumentHostService::floatEditorFor (const std::string& targetId)
{
    cr::Processor* processor = rack->getInstrument (targetId);
    std::string title;
    if (processor != nullptr)
    {
        const auto* part = rack->getPerformance().findPart (targetId);
        title = part != nullptr && ! part->pluginName.empty() ? part->pluginName
                                                                 : std::string ("Instrument");
    }
    else if (auto* effect = rack->getEffect (targetId))
    {
        processor = effect;
        const auto* slot = rack->getPerformance().findEffect (targetId);
        title = slot != nullptr && ! slot->pluginName.empty() ? slot->pluginName
                                                                 : std::string ("Effect");
    }

    if (processor == nullptr)
        return false;
    if (editorCannotBeShown (*processor))
        return true;

    // A processor carries one live editor, so floating a docked target removes its card first.
    if (txt::contains (editorTargetIds, targetId))
        hideEditor (targetId);

    beginEditorVisit (targetId);
    txt::addIfNotAlreadyThere (floatingEditorIds, targetId);
    if (options.editorWindows.show != nullptr)
        options.editorWindows.show (targetId, *processor, title);
    return true;
}

void InstrumentHostService::reopenEditor (const std::string& targetId, EditorPlace place)
{
    // Open again already, in either place, is the user's doing: leave it where it is. Stage Lock
    // keeps the dock shut, so a docked editor stays closed there.
    if (place == EditorPlace::none || openEditorPlace (targetId) != EditorPlace::none
        || (place == EditorPlace::docked && stageLocked))
        return;
    if (place == EditorPlace::floating)
        floatEditorFor (targetId);
    else if (rack->getInstrument (targetId) != nullptr)
        showEditorFor (targetId);
    else if (rack->getEffect (targetId) != nullptr)
        showEditorForEffect (targetId);
}

// -- the device's callbacks, the player, and the device and MIDI helpers (range 4 additions) ----
//
// Ported: the old device manager ran every callback added to it on the open device, the first
// writing the outputs and the rest into a scratch buffer summed in after; a callback added to a
// running device was told it was starting, and one removed was told it had stopped. A
// ca::AudioDevice runs one callback, so the service's device runs this list, which does that.
struct InstrumentHostService::AudioCallbackList final : public ca::AudioCallback
{
    // The audio thread reads a fixed array of slots and never takes `guard`. A writer (main thread)
    // takes `guard` among writers, fills or clears a slot, and after clearing one waits until no
    // block is running, so a removed callback is never called once remove() returns.
    static constexpr int kSlots = 16;

    /** False when every slot is taken: the callback was not added, and will not be called. */
    bool add (ca::AudioCallback* callback)
    {
        if (callback == nullptr) return true;
        ca::StreamInfo info;
        bool start = false;
        {
            const std::scoped_lock lock (guard);
            for (auto& slot : slots)
                if (slot.load (std::memory_order_relaxed) == callback) return true;
            start = running;
            info = stream;
        }
        if (start) callback->aboutToStart (info);
        bool placed = false;
        {
        const std::scoped_lock lock (guard);
        // After the last used slot, so the order callbacks were added in is the order they run.
        int last = -1;
        for (int i = 0; i < kSlots; ++i)
            if (slots[(size_t) i].load (std::memory_order_relaxed) != nullptr) last = i;
        if (last + 1 >= kSlots && ! running)
            last = compactLocked() - 1;   // gaps closed only while no block can run
        if (last + 1 < kSlots)
        {
            slots[(size_t) (last + 1)].store (callback, std::memory_order_release);
            placed = true;
        }
        else
            for (auto& slot : slots)      // full while running: the first gap
                if (slot.load (std::memory_order_relaxed) == nullptr)
                { slot.store (callback, std::memory_order_release); placed = true; break; }
        }
        // No room: it was told it was starting and will never run, so it is told it has stopped,
        // and the caller hears that it was not added.
        if (! placed && start) callback->stopped();
        return placed;
    }

    void remove (ca::AudioCallback* callback)
    {
        bool wasRunning = false;
        {
            const std::scoped_lock lock (guard);
            bool found = false;
            for (auto& slot : slots)
                if (slot.load (std::memory_order_relaxed) == callback) { slot.store (nullptr); found = true; }   // seq_cst: pairs with process()
            if (! found) return;
            wasRunning = running;
        }
        while (inProcess.load())   // seq_cst on both sides: a block that began before the slot was
            std::this_thread::yield();   // cleared is seen here, one that began after cannot see it
        if (wasRunning) callback->stopped();
    }

    void aboutToStart (const ca::StreamInfo& info) override
    {
        std::vector<ca::AudioCallback*> now;
        {
            const std::scoped_lock lock (guard);
            stream = info;
            running = true;
            const auto frames = (size_t) std::max (info.bufferSize, 4096);
            scratch.assign (std::max<size_t> (1, info.activeOutputs.size()), std::vector<float> (frames, 0.0f));
            scratchChannels.clear();
            for (auto& channel : scratch) scratchChannels.push_back (channel.data());
            now = snapshotLocked();
        }
        for (auto* callback : now) callback->aboutToStart (info);
    }

    void process (const float* const* in, int numIn, float* const* out, int numOut, int numFrames) override
    {
        inProcess.store (true);
        struct Leave { std::atomic<bool>& flag; ~Leave() { flag.store (false); } } leave { inProcess };
        bool first = true;
        for (auto& slot : slots)
        {
            auto* callback = slot.load();
            if (callback == nullptr) continue;
            if (first)
            {
                callback->process (in, numIn, out, numOut, numFrames);
                first = false;
                continue;
            }
            if (numOut > (int) scratchChannels.size() || numFrames > (int) scratch.front().size())
                continue;   // never in practice: the device keeps to the size it started with
            for (int ch = 0; ch < numOut; ++ch)
                std::fill (scratchChannels[(size_t) ch], scratchChannels[(size_t) ch] + numFrames, 0.0f);
            callback->process (in, numIn, scratchChannels.data(), numOut, numFrames);
            for (int ch = 0; ch < numOut; ++ch)
                if (out[ch] != nullptr)
                    for (int i = 0; i < numFrames; ++i)
                        out[ch][i] += scratchChannels[(size_t) ch][i];
        }
        if (first)
            for (int ch = 0; ch < numOut; ++ch)
                if (out[ch] != nullptr) std::fill (out[ch], out[ch] + numFrames, 0.0f);
    }

    void stopped() override
    {
        std::vector<ca::AudioCallback*> now;
        {
            const std::scoped_lock lock (guard);
            if (! running) return;
            running = false;
            now = snapshotLocked();
        }
        for (auto* callback : now) callback->stopped();
    }

    std::vector<ca::AudioCallback*> snapshotLocked() const
    {
        std::vector<ca::AudioCallback*> now;
        for (auto& slot : slots)
            if (auto* callback = slot.load (std::memory_order_relaxed)) now.push_back (callback);
        return now;
    }

    // Closes the gaps removals left, keeping the order; only while the device is not running.
    // Returns how many slots are used.
    int compactLocked()
    {
        auto now = snapshotLocked();
        for (int i = 0; i < kSlots; ++i)
            slots[(size_t) i].store (i < (int) now.size() ? now[(size_t) i] : nullptr, std::memory_order_release);
        return (int) now.size();
    }

    std::mutex guard;
    std::array<std::atomic<ca::AudioCallback*>, kSlots> slots {};
    std::atomic<bool> inProcess { false };
    ca::StreamInfo stream;
    bool running = false;
    std::vector<std::vector<float>> scratch;
    std::vector<float*> scratchChannels;
};

namespace
{
/** The old framework's player, for what HoSTage asked of it: the rack's graph, run on the
    device's blocks with the MIDI its collector gathered. aboutToStart prepares the graph and
    resets the collector, as the old player did when its device started. */
class RackPlayer final : public ca::AudioCallback
{
public:
    void setGraph (cr::Graph* next) { graph.store (next); }
    MidiMessageCollector& collector() { return messageCollector; }

    void aboutToStart (const ca::StreamInfo& info) override
    {
        messageCollector.reset (info.sampleRate);
        sampleRate = info.sampleRate > 0 ? info.sampleRate : 48000.0;
        smoothedLoad.store (0.0, std::memory_order_relaxed);
        if (auto* g = graph.load())
            g->prepareToPlay (info.sampleRate, info.bufferSize, (int) info.activeInputs.size());
    }

    void process (const float* const* in, int numIn, float* const* out, int numOut, int numFrames) override
    {
        const auto began = std::chrono::steady_clock::now();
        const ScopedNoDenormals noDenormals;
        messageCollector.removeNextBlockOfMessages (midi, numFrames);
        if (auto* g = graph.load())
            g->process (in, numIn, out, numOut, midi, numFrames);
        else
            for (int ch = 0; ch < numOut; ++ch)
                if (out[ch] != nullptr) std::fill (out[ch], out[ch] + numFrames, 0.0f);

        // The DSP load: time spent on this block against the time the block lasts, smoothed so
        // the readout does not jump with every block (about a fifth of a second to settle).
        if (numFrames > 0)
        {
            const auto spent = std::chrono::duration<double> (std::chrono::steady_clock::now() - began).count();
            const auto lasts = numFrames / sampleRate;
            const auto now = spent / lasts;
            const auto weight = std::min (1.0, lasts / 0.2);
            const auto previous = smoothedLoad.load (std::memory_order_relaxed);
            smoothedLoad.store (previous + (now - previous) * weight, std::memory_order_relaxed);
        }
    }

    double load() const noexcept { return smoothedLoad.load (std::memory_order_relaxed); }

private:
    double sampleRate = 48000.0;
    std::atomic<double> smoothedLoad { 0.0 };
    std::atomic<cr::Graph*> graph { nullptr };
    MidiMessageCollector messageCollector;
    cr::MidiEvents midi = MidiMessageCollector::makeBlockEvents();
};

/** Whether the system names its inputs and outputs apart (ported: the old device type's
    hasSeparateInputsAndOutputs). Every system ca has does. */
bool separateInputsAndOutputs (const ca::AudioSystem* system)
{
    return system == nullptr || system->name() != "CoreAudio";
}

const ca::DeviceInfo* findDevice (const std::vector<ca::DeviceInfo>& devices, const std::string& id, const std::string& name)
{
    for (const auto& device : devices)
        if (! id.empty() && device.id == id) return &device;
    for (const auto& device : devices)
        if (! name.empty() && device.name == name) return &device;
    return nullptr;
}

bool hasChannel (const std::vector<int>& channels, int channel)
{
    return std::find (channels.begin(), channels.end(), channel) != channels.end();
}

/** Channels 0..count-1 added to `channels`, kept ascending (ported: BigInteger::setRange). */
void addChannelRange (std::vector<int>& channels, int count)
{
    for (int ch = 0; ch < count; ++ch)
        if (! hasChannel (channels, ch)) channels.push_back (ch);
    std::sort (channels.begin(), channels.end());
}

std::vector<int> firstChannels (int count)
{
    std::vector<int> channels;
    addChannelRange (channels, count);
    return channels;
}
} // namespace

std::unique_ptr<ca::AudioCallback> makeRackPlayer()
{
    return std::make_unique<RackPlayer>();
}

void setPlayerGraph (ca::AudioCallback& player, cr::Graph* graph)
{
    if (auto* rackPlayer = dynamic_cast<RackPlayer*> (&player))
        rackPlayer->setGraph (graph);
}

double playerLoad (const ca::AudioCallback& player)
{
    if (auto* rackPlayer = dynamic_cast<const RackPlayer*> (&player))
        return rackPlayer->load();
    return 0.0;
}

MidiMessageCollector& playerMidiCollector (ca::AudioCallback& player)
{
    if (auto* rackPlayer = dynamic_cast<RackPlayer*> (&player))
        return rackPlayer->collector();
    static MidiMessageCollector nowhere;   // a player that is not ours collects nothing
    return nowhere;
}

void InstrumentHostService::addAudioCallback (ca::AudioCallback* callback)
{
    if (audioCallbacks == nullptr) audioCallbacks = std::make_shared<AudioCallbackList>();
    if (! audioCallbacks->add (callback))
        emitError ("Too many audio checks are running at once. Stop one and try again.");
}

void InstrumentHostService::removeAudioCallback (ca::AudioCallback* callback)
{
    if (audioCallbacks != nullptr) audioCallbacks->remove (callback);
}

ca::AudioSystem* InstrumentHostService::audioSystem()
{
    if (deviceManager == nullptr)
    {
        if (! expectedAudioType.empty())
            deviceManager = ca::AudioSystem::create (expectedAudioType);
        if (deviceManager == nullptr)
            for (const auto& name : ca::AudioSystem::names())
                if ((deviceManager = ca::AudioSystem::create (name)) != nullptr)
                    break;
    }
    return deviceManager.get();
}

std::string InstrumentHostService::currentAudioDeviceType() const
{
    return deviceManager != nullptr ? deviceManager->name() : std::string();
}

ca::AudioSetup InstrumentHostService::currentAudioSetup() const
{
    return audioDevice != nullptr ? audioDevice->setup() : ca::AudioSetup();
}

ca::AudioDevice* InstrumentHostService::currentAudioDevice() const
{
    return audioDevice != nullptr && ! audioDevice->isLost() ? audioDevice.get() : nullptr;
}

std::string InstrumentHostService::currentAudioDeviceName() const
{
    if (audioDevice == nullptr) return {};
    const auto& setup = audioDevice->setup();
    if (! setup.outputName.empty()) return setup.outputName;
    if (! setup.outputDevice.empty()) return setup.outputDevice;
    return ! setup.inputName.empty() ? setup.inputName : setup.inputDevice;
}

int InstrumentHostService::deviceInputChannelCount() const
{
    if (audioDevice == nullptr || deviceManager == nullptr) return 0;
    const auto& setup = audioDevice->setup();
    if (setup.inputDevice.empty() && setup.inputName.empty()) return 0;
    const auto devices = deviceManager->devices();
    const auto* found = findDevice (devices, setup.inputDevice, setup.inputName);
    return found != nullptr ? found->inputChannels : (int) audioDevice->info().activeInputs.size();
}

int InstrumentHostService::deviceOutputChannelCount() const
{
    if (audioDevice == nullptr || deviceManager == nullptr) return 0;
    const auto& setup = audioDevice->setup();
    const auto devices = deviceManager->devices();
    const auto* found = findDevice (devices, setup.outputDevice, setup.outputName);
    return found != nullptr ? found->outputChannels : (int) audioDevice->info().activeOutputs.size();
}

void InstrumentHostService::closeAudioDevice()
{
    if (audioDevice == nullptr) return;
    audioDevice->stop();
    if (audioCallbacks != nullptr) audioCallbacks->stopped();
    audioDevice->close();
    audioDevice.reset();
}

std::string InstrumentHostService::setAudioDeviceSetup (const ca::AudioSetup& setup)
{
    auto* system = audioSystem();
    if (system == nullptr) return "No audio system is available.";
    closeAudioDevice();
    std::string error;
    auto device = system->open (setup, error);
    if (device == nullptr)
        return ! error.empty() ? error : std::string ("The audio device could not be opened.");
    if (audioCallbacks == nullptr) audioCallbacks = std::make_shared<AudioCallbackList>();
    // The device keeps the list it runs alive until it is gone, whatever order the members
    // holding the two are let go in.
    device->onLost = [keep = audioCallbacks] (const std::string&) {};
    if (const auto why = device->start (*audioCallbacks); ! why.empty())
    {
        device->close();
        return why;
    }
    audioDevice = std::move (device);
    return {};
}

std::string InstrumentHostService::startAudioDevice()
{
    if (audioDevice == nullptr) return {};
    if (audioCallbacks == nullptr) audioCallbacks = std::make_shared<AudioCallbackList>();
    // The whole list, as setAudioDeviceSetup starts it: the gate is one callback among the
    // probes (line check, input learn, loopback), and a device started on the gate alone
    // would leave the rest unheard.
    return audioDevice->start (*audioCallbacks);
}

cm::MidiSystem* InstrumentHostService::midiDevices()
{
    if (midiSystem == nullptr)
    {
        cm::MidiSystem::Callbacks callbacks;
        // Notifications arrive off the message thread. Recheck the identity behind
        // each live handle before reusing it, even when no clock output is selected.
        callbacks.inputsChanged = [this, aliveToken = alive]
        {
            post ([this, aliveToken]
            {
                if (! aliveToken->load()) return;
                refreshHardwareInputs();
               #if defined (_WIN32) || defined (__APPLE__)
                if (! midiInputListener) return;
               #endif
                if (audioRunning) enableAvailableMidiInputs();
                emitAudioDevices();
            });
        };
        callbacks.outputsChanged = [this, aliveToken = alive]
        {
            post ([this, aliveToken]
            {
                if (! aliveToken->load()) return;
                refreshHardwarePorts (clockPortListener != nullptr);
                emitAudioDevices();
                emitState();
            });
        };
        std::string problem;
        midiSystem = cm::MidiSystem::native() (cm::MidiSystem::defaultApi(), "HoSTage", std::move (callbacks), problem);
    }
    return midiSystem.get();
}

std::vector<MidiSource> InstrumentHostService::availableMidiInputs()
{
    std::vector<MidiSource> inputs;
    if (auto* system = midiDevices())
        for (const auto& port : system->inputs())
            inputs.push_back ({ port.name.displayName, port.handle });
    return inputs;
}

bool InstrumentHostService::isMidiInputDeviceEnabled (const std::string& identifier) const
{
    return enabledMidiInputs.count (identifier) > 0;
}

void InstrumentHostService::setMidiInputDeviceEnabled (const std::string& identifier, bool enabled)
{
    if (! enabled)
    {
        enabledInputNames.erase (identifier);
        enabledMidiInputs.erase (identifier);
        return;
    }
    if (isMidiInputDeviceEnabled (identifier)) return;
    auto* system = midiDevices();
    if (system == nullptr) return;
    for (const auto& port : system->inputs())
        if (port.handle == identifier)
        {
            // Each message reaches the player's gate, then the observer, as the old device
            // manager's two input callbacks did, in the order they were added.
            const MidiSource source { port.name.displayName, port.handle };
            std::string detail;
            auto input = system->openInput (port, [this, source] (std::vector<std::uint8_t>&& bytes)
            {
                if (bytes.empty()) return;
                const cm::MidiMessage message (std::move (bytes), cb::counterMs() / 1000.0);
                playerGate.handleIncomingMidiMessage (&source, message);
                midiObserver.handleIncomingMidiMessage (&source, message);
            }, detail);
            if (input != nullptr)
            {
                enabledInputNames[identifier] = source.name;
                enabledMidiInputs[identifier] = std::move (input);
            }
            return;
        }
}

void InstrumentHostService::emitLineCheck()
{
    if (options.emit) options.emit("instrumentHostLineCheck",lineCheck.state());
}

void InstrumentHostService::endLineCheck()
{
    if (!lineCheck.active) return;
    watchLineMidi.store(false);
    if (watchingLineAudio) removeAudioCallback(&*lineCheckProbe);
    watchingLineAudio=false;
    lineCheck.active=false;
    emitLineCheck();
}

void InstrumentHostService::startLineCheck()
{
    endLineCheck();
    lineCheck={};
    auto* device=currentAudioDevice();
    // ported: the active channels were bit masks; ca gives the device channel of each.
    const auto active=device ? device->info().activeInputs : std::vector<int>{};
    const auto outputs=device ? device->info().activeOutputs : std::vector<int>{};
    const auto& show=rack->getPerformance();
    for (const auto& p:show.parts)
        if (p.liveInput || (p.hardware && (! p.inputConnection.empty() || p.audioReturnChannel>=0)))
        {
            LineCheckRow row;
            row.kind="Input";row.name=p.inputConnection.empty() ? "Input "+std::to_string(p.audioReturnChannel+1) : p.inputConnection;
            row.channel=p.audioReturnChannel;row.width=p.audioReturnStereo?2:1;
            row.mapped=row.channel>=0 && hasChannel(active,row.channel) && (row.width==1 || hasChannel(active,row.channel+1));
            lineCheck.addRoute (std::move (row));
        }
    for (int slot=0;slot<show.outputPairs;++slot)
    {
        LineCheckRow row;
        row.kind="Output";row.name=show.outputNames[(size_t)slot];
        if (row.name.empty()) row.name=slot==0?"Main":"Output "+std::to_string(2*slot+1)+"/"+std::to_string(2*slot+2);
        row.channel=rack->physicalOutputPair(slot);
        row.mapped=row.channel>=0 && hasChannel(outputs,2*row.channel) && hasChannel(outputs,2*row.channel+1);
        lineCheck.addRoute (std::move (row));
    }
    const auto ports=listMidiOutputsNow();
    lastLinePortCheck = cb::counterMs();
    for (const auto& p:show.parts)
        if (p.hardware)
        {
            LineCheckRow row;
            row.kind="MIDI";row.name=! p.midiConnection.empty()?p.midiConnection:p.midiOutputName;
            if (row.name.empty()) row.name="Hardware "+std::to_string(show.indexOfPart(p.partId)+1);
            if (auto found=resolvedHardwareOutputs.find(p.partId);found!=resolvedHardwareOutputs.end())
            {
                row.portId = found->second;
                const auto port = ports.find (row.portId);
                row.portName = port != ports.end() ? port->second : std::string();
                row.mapped = port != ports.end();
            }
            lineCheck.addRoute (std::move (row));
        }
    lineMidiSources.clear();
    for (const auto& input:availableMidiInputs()) lineMidiSources[input.identifier]=input.name;
    {std::scoped_lock lock(lineMidiLock);pendingLineMidi.clear();pendingLineMidi.reserve(64);}
    lineCheck.active=true;
    lineCheck.clearResults();
    watchLineMidi.store(true);
    if (audioRunning && device)
    {
        lineCheckProbe->arm({},1);
        addAudioCallback(&*lineCheckProbe);
        watchingLineAudio=true;
    }
    emitLineCheck();
}

void InstrumentHostService::pollLineCheck()
{
    if (!lineCheck.active) return;
    if (stageLocked) {endLineCheck();return;}
    const auto now=cb::counterMs();
    if (now-lastLineUpdate<100) return;
    lastLineUpdate=now;
    bool change=false;
    if (now - lastLinePortCheck >= 1000)
    {
        lastLinePortCheck = now;
        change = lineCheck.refreshMidiPorts (listMidiOutputsNow());
    }
    for (auto& r:lineCheck.rows)
        if (r.kind=="Input" && r.peak>0) {r.peak=0;change=true;}
    if (watchingLineAudio)
        for (int ch=0;ch<64;++ch)
        {
            const float peak=lineCheckProbe->takePeak(ch);
            if (peak>0.0001f) {lineCheck.observeInput(ch,peak);change=true;}
        }
    {
        std::scoped_lock lock(lineMidiLock);
        for (const auto& port:pendingLineMidi)
        {
            int duplicates=0;
            for (const auto& [id,name]:lineMidiSources) if (name==port.name) ++duplicates;
            int sameOutput=0;
            for (const auto& r:lineCheck.rows) if (r.kind=="MIDI" && r.portName==port.name) ++sameOutput;
            lineCheck.observeMidi(port.id,port.name,duplicates==1 && sameOutput==1);
            change=true;
        }
        pendingLineMidi.clear();
    }
    if (change) emitLineCheck();
}

void InstrumentHostService::lineCheckAction(const cv::Value& payload)
{
    auto action=textOf (prop (payload, "action"));
    if (action=="close") {endLineCheck();return;}
    if (!lineCheck.active || action=="restart") {startLineCheck();if(action=="restart") return;}
    auto* row=lineCheck.current();
    if (!row) return;
    if (action=="select") lineCheck.select(intOf (prop (payload, "index")));
    else if (action=="next") lineCheck.select(lineCheck.index+1);
    else if (action=="retry") {row->result=row->mapped?"Pending":"Not mapped";row->peak=0;row->identified=false;lineCheck.confirmMain=false;}
    else if (action=="skip") {row->result="Skipped";lineCheck.select(lineCheck.index+1);}
    else if (action=="ident" && row->kind=="Output" && row->mapped)
    {
        if (row->channel==rack->physicalOutputPair(0) && !lineCheck.confirmMain) lineCheck.confirmMain=true;
        else
        {
            lineCheck.confirmMain=false;
            row->identified=rack->identifyOutput(row->channel);
        }
    }
    else if (action=="ok")
    {
        if (row->kind=="Output" && row->mapped && row->identified) row->result="OK";
        if (row->result=="OK") lineCheck.select(lineCheck.index+1);
    }
    emitLineCheck();
}

void InstrumentHostService::beginInputLearn (const std::string& id, const std::string& name)
{
    endInputLearn();
    auto* device = currentAudioDevice();
    const auto* part = rack->getPerformance().findPart (id);
    if (!audioRunning || !device || !part || (!part->liveInput && !part->hardware) || name.empty()
        || txt::characterCount (name) > 96 || beforeProbe || inputInterfaceKey().empty())
    { emitError ("Select an input device and a connection name before learning."); return; }
    const int available = std::min (64,deviceInputChannelCount());
    const int width = part->audioReturnStereo ? 2 : 1;
    std::array<bool,64> allowed {};
    for (int ch=0; ch+width<=available; ch+=width)
    {
        allowed[(size_t)ch] = true;
        for (const auto& other : rack->getPerformance().parts)
            if (other.partId != id && other.inputConnection != name && other.audioReturnChannel >= 0
                && ch < other.audioReturnChannel + (other.audioReturnStereo ? 2 : 1) && other.audioReturnChannel < ch+width)
                allowed[(size_t)ch] = false;
    }
    if (std::none_of (allowed.begin(),allowed.end(),[] (bool bit) {return bit;}))
    { emitError ("No unused input is available for this connection."); return; }
    beforeInputLearn.emplace (currentAudioSetup());
    auto setup = beforeInputLearn->get();
    setup.inputChannels = firstChannels (available);
    learningDevice = inputInterfaceKey();
    const auto error = setAudioDeviceSetup (setup);
    device = currentAudioDevice();
    if (! error.empty() || !device || device->info().activeInputs != setup.inputChannels)
    {
        endInputLearn();
        emitError (error.empty() ? std::string ("The interface could not open its inputs for mapping.") : error);
        return;
    }
    inputSignalProbe->arm (allowed,width);
    learningPart=id;
    learningName=name;
    learningStarted=cb::counterMs();
    addAudioCallback (&*inputSignalProbe);
    admitExpectedAudio();
}

void InstrumentHostService::endInputLearn()
{
    if (!beforeInputLearn) return;
    const auto previous = beforeInputLearn->get();
    beforeInputLearn.reset();
    if (! learningPart.empty()) removeAudioCallback (&*inputSignalProbe);
    learningPart.clear();
    learningName.clear();
    if (currentAudioDevice() && inputInterfaceKey() == learningDevice)
    {
        const auto error = setAudioDeviceSetup (previous);
        if (! error.empty()) emitError ("Could not restore the input setup: " + error);
    }
    admitExpectedAudio();
    if (options.emit) options.emit ("instrumentHostInputLearn", cv::Value (cv::Object()));
}

void InstrumentHostService::pollInputLearn()
{
    if (!beforeInputLearn) return;
    auto* dev = currentAudioDevice();
    if (stageLocked || !dev || learningDevice != inputInterfaceKey() || !rack->getPerformance().findPart (learningPart)
        || cb::counterMs() - learningStarted >= 30000)
    { endInputLearn(); return; }
    const int hit = inputSignalProbe->detected();
    if (hit >= 0)
    {
        cv::Object cmd;
        cmd.set ("cmd","mapNamedInput");
        cmd.set ("partId",learningPart);
        cmd.set ("name",learningName);
        cmd.set ("channel",hit);
        endInputLearn();
        handleCommand (cv::Value (std::move (cmd)));
        return;
    }
    if (options.emit)
    {
        cv::Array levels;
        for (int ch=0;ch<std::min (64,deviceInputChannelCount());++ch)
            levels.push_back ((double) inputSignalProbe->takePeak(ch));
        cv::Object state;
        state.set ("partId",learningPart);
        state.set ("levels",levels);
        options.emit ("instrumentHostInputLearn", cv::Value (std::move (state)));
    }
}

std::string InstrumentHostService::outputInterfaceKey() const
{
    // ported: the device's name where the old setup had it; its id when the system gave none.
    const auto setup = currentAudioSetup();
    return InterfaceChannelMap::deviceKey (currentAudioDeviceType(),
                                          ! setup.outputName.empty() ? setup.outputName : setup.outputDevice);
}

bool InstrumentHostService::saveOutputConnections (const InterfaceChannelMap& next)
{
    if (options.dataDirectory == fs::path()) return false;
    createDirectoryQuietly (options.dataDirectory);
    // ported: output-connections.json, the map as JSON (it was output-connections.xml).
    if (!writeTextAtomically (options.dataDirectory / "output-connections.json",toJson (next.toValue())))
    { emitError ("Could not save this interface’s output mappings."); return false; }
    outputConnections=next;
    return true;
}

void InstrumentHostService::applyOutputConnections()
{
    const auto key = outputInterfaceKey();
    auto* device = currentAudioDevice();
    const int available = device ? std::min (8,deviceOutputChannelCount()/2) : 0;
    const auto& show = rack->getPerformance();
    auto next=outputConnections;
    bool migrate=false;
    for (int slot=0;slot<show.outputPairs;++slot)
        if (show.outputNames[(size_t)slot].empty() && ! key.empty() && available>0)
        {
            const auto name = slot==0 ? std::string ("Main") : "Output " + std::to_string (slot*2+1)+"/"+std::to_string(slot*2+2);
            if (slot<available && next.resolve(key,name,1,8)<0) next.set(key,name,slot);
            migrate=true;
        }
    if (migrate && !saveOutputConnections(next)) return;
    for (int slot=0;slot<show.outputPairs;++slot)
    {
        auto name=show.outputNames[(size_t)slot];
        if (name.empty())
        {
            if (!migrate) continue;
            name=slot==0 ? std::string ("Main") : "Output " + std::to_string(slot*2+1)+"/"+std::to_string(slot*2+2);
        }
        rack->bindOutputConnection(slot,name,outputConnections.resolve(key,name,1,available));
    }
    if (migrate) schedulePerformanceSave();
}

std::string InstrumentHostService::inputInterfaceKey() const
{
    const auto setup = currentAudioSetup();
    // With no input channels open the old framework could leave the input name empty on duplex drivers.
    auto name = ! setup.inputName.empty() ? setup.inputName : setup.inputDevice;
    if (name.empty() && ! separateInputsAndOutputs (deviceManager.get()))
        name = ! setup.outputName.empty() ? setup.outputName : setup.outputDevice;
    return InterfaceChannelMap::deviceKey (currentAudioDeviceType(), name);
}

bool InstrumentHostService::saveInputConnections (const InterfaceChannelMap& next)
{
    if (options.dataDirectory == fs::path()) return false;
    createDirectoryQuietly (options.dataDirectory);
    // ported: input-connections.json (it was input-connections.xml).
    if (!writeTextAtomically (options.dataDirectory / "input-connections.json", toJson (next.toValue())))
    {
        emitError ("Could not save this interface’s input connections.");
        return false;
    }
    inputConnections = next;
    return true;
}

void InstrumentHostService::applyInputConnections()
{
    auto* device = currentAudioDevice();
    const auto key = inputInterfaceKey();
    const int available = device ? deviceInputChannelCount() : 0;
    // Promote legacy numeric routes only after their originating interface is known.
    if (! key.empty() && available > 0)
    {
        auto next = inputConnections;
        std::map<std::string,std::string> converted;
        for (const auto& part : rack->getPerformance().parts)
        {
            if ((!part.liveInput && !part.hardware) || ! part.inputConnection.empty()
                || part.audioReturnChannel < 0) continue;
            auto base = (part.hardware && ! part.midiOutputName.empty()) ? part.midiOutputName
                      : ! part.pluginName.empty() ? part.pluginName
                      : "Input " + std::to_string (part.audioReturnChannel + 1);
            base = txt::fromCodePoints (txt::codePoints (txt::trim (base)), 0, 80);
            auto name = base;
            for (int suffix = 2; ; ++suffix)
            {
                const auto existing = next.resolve (key,name,1,64);
                if (existing < 0 || existing == part.audioReturnChannel) break;
                name = base + " (" + std::to_string (suffix) + ")";
            }
            next.set (key,name,part.audioReturnChannel);
            converted[part.partId] = name;
        }
        if (!converted.empty() && saveInputConnections (next))
        {
            for (const auto& [id,name] : converted)
                rack->bindInputConnection (id,name,rack->getPerformance().findPart (id)->audioReturnChannel);
            schedulePerformanceSave();
        }
    }
    for (const auto& part : rack->getPerformance().parts)
        if (! part.inputConnection.empty())
            rack->bindInputConnection (part.partId, part.inputConnection,
                inputConnections.resolve (key, part.inputConnection, part.audioReturnStereo ? 2 : 1, available));
}

void InstrumentHostService::endFeedbackFinder()
{
    if (! feedbackTarget.empty()) rack->stopFeedbackCapture();
    feedbackTarget.clear();
    feedbackRack.clear();
    feedbackPair = -1;
    feedbackHz=0;
}

bool InstrumentHostService::pollFeedbackFinder()
{
    if (feedbackTarget.empty()) return false;
    auto* tap=rack->feedbackTap(feedbackTarget);
    if (!tap || !tap->isListening() || feedbackRack!=rack->getPerformance().performanceId)
    { endFeedbackFinder(); return true; }
    const auto slot = feedbackTarget == "@master" ? 0 : rack->getPerformance().findReturn (feedbackTarget)->outputPair;
    if (rack->physicalOutputPair (slot) != feedbackPair) { endFeedbackFinder(); return true; }
    const int hz=feedbackFinder->poll(*tap,cb::counterMs());
    if ((hz==0 && feedbackHz!=0) || (hz!=0 && std::abs(hz-feedbackHz)>std::max(1,hz/200)))
    { feedbackHz=hz; return true; }
    return false;
}

int InstrumentHostService::selectedTalkInput() const
{
    const auto it=talkChannelByInput.find (inputInterfaceKey());
    return it==talkChannelByInput.end() ? -1 : it->second;
}

void InstrumentHostService::holdTalkback (const std::string& returnId,const std::string& owner,bool down)
{
    if (!down)
    {
        if (talkOwner != owner) return;
        talkOwner.clear();
        rack->endTalkback();
    }
    else
    {
        auto* device=currentAudioDevice();
        const int input=selectedTalkInput();
        if (!device || waitingForInterface || input<0 || !hasChannel (device->info().activeInputs, input))
        { emitError ("Choose a talkback input in Audio & MIDI."); return; }
        if (!rack->beginTalkback (input,returnId))
        { emitError ("Choose an available monitor output separate from Main."); return; }
        talkOwner=owner;
    }
    emitState();
}

int InstrumentHostService::neededInputChannels() const
{
    // Open the channels needed by input parts and managed hardware returns.
    int needed = selectedTalkInput()+1;
    for (const auto& part : rack->getPerformance().parts)
        if ((part.hardware || part.liveInput) && part.audioReturnChannel >= 0)
            needed = std::max (needed, part.audioReturnChannel
                                           + (part.audioReturnStereo ? 2 : 1));
    return needed;
}

#if defined (__linux__)
bool InstrumentHostService::isCtrl49PlayingInput (const std::string& name)
{
    return name == "CTRL49 MIDI 1" || name == "CTRL49 MIDI 2" || name == "CTRL49 MIDI 4";
}

void InstrumentHostService::reopenCtrl49PlayingInputs()
{
    if (! audioRunning) return;

    // ALSA tears down subscriptions on unplug. The old framework could still report the old
    // input enabled, even when the returning device gets the very same address.
    for (const auto& id : openedCtrl49Inputs)
        setMidiInputDeviceEnabled (id, false);
    openedCtrl49Inputs.clear();
    for (const auto& device : availableMidiInputs())
        if (isCtrl49PlayingInput (device.name) && ! txt::contains (disabledCtrl49Inputs, device.name))
        {
            setMidiInputDeviceEnabled (device.identifier, true);
            openedCtrl49Inputs.push_back (device.identifier);
        }
}
#endif

int InstrumentHostService::activeAuxPair (const std::map<std::string,int>& routes) const
{
    auto* device = currentAudioDevice();
    if (device == nullptr) return -1;
    const auto key = currentAudioDeviceType() + "/" + currentAudioDeviceName();
    const auto found = routes.find (key);
    if (found == routes.end() || found->second < 1 || found->second > 7 || found->second == rack->physicalOutputPair(0)) return -1;
    const auto mask = device->info().activeOutputs;
    for (int ch = 0; ch < 2 * (found->second + 1); ++ch)
        if (! hasChannel (mask, ch)) return -1;
    return found->second;
}

void InstrumentHostService::saveAudioPreferences()
{
    if (options.dataDirectory == fs::path()) return;
    // ported: audio-devices.json, which was audio-devices.xml (the old device manager's state
    // with HoSTage's MIDI preferences inside). Now { "setup": the ca::AudioSetup as JSON,
    // "midiPreferences": { talkInputs, listenOutputs, clickOutputs, disabled, controllers } }.
    const auto file = options.dataDirectory / "audio-devices.json";
    // A MIDI switch can change while the interface is absent. Preserve the selected
    // interface even if the system has temporarily opened a different device.
    cv::Value setup;
    if (waitingForInterface || (audioRunning && !matchesExpectedAudio()))
    {
        if (! fileExists (file)) return;
        const auto saved = fromJson (loadFileAsString (file));
        if (! saved.isObject()) return;
        setup = prop (saved, "setup");
    }
    else
    {
        auto current = currentAudioSetup();
        if (current.system.empty()) current.system = currentAudioDeviceType();
        setup = ca::toValue (current);
    }
    cv::Object midi;
    cv::Array talk, listen, click, disabled;
    for (const auto& [device, channel] : talkChannelByInput)
        talk.push_back (cv::Object { { "device", device }, { "channel", channel } });
    for (const auto& [device, pair] : listenPairByOutput)
        listen.push_back (cv::Object { { "device", device }, { "pair", pair } });
    for (const auto& [device, pair] : clickPairByOutput)
        click.push_back (cv::Object { { "device", device }, { "pair", pair } });
    for (const auto& id : disabledMidiIds)
    {
        cv::Object entry;
        entry.set ("id", id);
        if (auto it=midiDisabledAt.find(id);it!=midiDisabledAt.end()) entry.set ("at", it->second);
        disabled.push_back (cv::Value (std::move (entry)));
    }
    midi.set ("talkInputs", talk);
    midi.set ("listenOutputs", listen);
    midi.set ("clickOutputs", click);
    midi.set ("disabled", disabled);
   #if defined (__linux__)
    midi.set ("controllers", list (disabledCtrl49Inputs));
   #endif
    cv::Object state;
    state.set ("setup", setup);
    state.set ("midiPreferences", cv::Value (std::move (midi)));
    createDirectoryQuietly (options.dataDirectory);
    if (! writeTextAtomically (file, toJson (cv::Value (std::move (state)))))
        emitError ("Could not save Audio & MIDI settings.");
}

bool InstrumentHostService::matchesExpectedAudio() const
{
    auto* d=currentAudioDevice();
    if (!d || !d->isRunning()) return false;
    const auto setup=currentAudioSetup();
    const auto sameDevice = [] (const std::string& expectedName, const std::string& expectedId,
                                const std::string& name, const std::string& id)
    {
        if (expectedName.empty() && expectedId.empty()) return true;
        return ! expectedName.empty() ? name == expectedName : id == expectedId;
    };
    return (expectedAudioType.empty() || expectedAudioType==currentAudioDeviceType())
        && sameDevice (expectedAudioSetup->outputName, expectedAudioSetup->outputDevice, setup.outputName, setup.outputDevice)
        && sameDevice (expectedAudioSetup->inputName, expectedAudioSetup->inputDevice, setup.inputName, setup.inputDevice);
}

void InstrumentHostService::rememberCurrentAudio()
{
    auto* device = currentAudioDevice();
    if (! device) return;
    const auto info = device->info();
    rack->getEngine().getTransport().setLinkLatency (roundToInt (
        1000000.0 * info.outputLatency / std::max (1.0, info.sampleRate)));
    expectedAudioType=currentAudioDeviceType();
    *expectedAudioSetup=currentAudioSetup();
}

void InstrumentHostService::admitExpectedAudio()
{
    if (waitingForInterface || deviceGate->isOpen() || !matchesExpectedAudio()) return;
    auto* device=currentAudioDevice();
    if (!device) return;
    // The player resets its MIDI collector when it starts. Carry pending note-offs over the switch.
    const auto info=device->info();
    const auto rate=info.sampleRate;
    std::lock_guard lock(midiIngress);
    auto& collector=playerMidiCollector(*player);
    cm::MidiBuffer pending;
    if (collectorReady) collector.removeNextBlockOfMessages(pending,std::max(1,info.bufferSize));
    if (deviceGate->admit(device)) collectorReady=true;
    const auto now=cb::counterMs()/1000;
    for (const auto& event:pending)
    {
        auto m=event.getMessage();
        m.setTimeStamp(now + event.samplePosition/std::max(1.0,rate));
        collector.addMessageToQueue(m);
    }
}

void InstrumentHostService::resumeExpectedAudio()
{
    auto* d=currentAudioDevice();
    if (!d || !matchesExpectedAudio()) return;
    silentClock->stop();
    for (const auto& p:rack->getPerformance().parts)
        if (p.liveInput || (p.hardware && p.audioReturnChannel>=0)) rack->setMute(p.partId,true);
    applyInputConnections();
    openRequiredOutputPairs();
    d=currentAudioDevice();
    if (!d) {waitingForInterface=false;return;}
    const auto info=d->info();
    rack->prepare(info.sampleRate,info.bufferSize,(int)info.activeInputs.size());
    rack->setPracticeClickPair(activeAuxPair(clickPairByOutput));
    refreshListenRoute();
    setPlayerGraph(*player,&rack->getGraph());
    addAudioCallback(&*deviceGate);
    waitingForInterface=false;
    admitExpectedAudio();
    refreshHardwarePorts();
    emitState();emitAudioDevices();
}

void InstrumentHostService::rememberListenDevice(const std::string& name)
{
    listenDeviceName=name;
    if (options.dataDirectory==fs::path()) return;
    createDirectoryQuietly (options.dataDirectory);
    if (!writeTextAtomically(options.dataDirectory / "headphone-device.txt",name))
        emitError("The headphone selection could not be saved for next time.");
}

void InstrumentHostService::refreshListenRoute()
{
    auto* main=currentAudioDevice();
    listenDeviceReady=options.listenDevice && options.listenDevice->select(listenDeviceName,
        main && !waitingForInterface ? roundToInt(main->info().sampleRate) : 0);
    rack->setListenPair(listenDeviceName.empty() ? activeAuxPair(listenPairByOutput) : -1, listenDeviceReady);
}

void InstrumentHostService::pollAudioConnection()
{
    if (!audioRunning || beforeProbe || beforeInputLearn) return;
    if (!waitingForInterface && deviceGate->isOpen() && matchesExpectedAudio()) return;
    const auto now=cb::counterMs();
    if (!waitingForInterface)
    {
        endLineCheck();
        removeAudioCallback(&*deviceGate);
        setPlayerGraph(*player,nullptr);
        rack->setPracticeClickPair(-1);rack->setListenPair(-1);rack->clearOutputIdent();
        const double rate=expectedAudioSetup->sampleRate>0 ? expectedAudioSetup->sampleRate : options.sampleRate;
        const int size=expectedAudioSetup->bufferSize>0 ? expectedAudioSetup->bufferSize : options.blockSize;
        rack->prepare(rate,size,0);
        if (!collectorReady)
        {
            std::lock_guard lock(midiIngress);
            playerMidiCollector(*player).reset(rate);
            collectorReady=true;
        }
        silentClock->start(rack->getGraph(),playerMidiCollector(*player),rate,size);
        waitingForInterface=true;
        lastAudioRetry=now-2000;
        emitState();
    }
    if (now-lastAudioRetry < 2000) return;
    lastAudioRetry=now;
    if (matchesExpectedAudio()) {resumeExpectedAudio();return;}
    // ported: a lost device never comes back (ca::AudioDevice::isLost); let it go before
    // anything is opened in its place.
    if (audioDevice != nullptr && audioDevice->isLost()) closeAudioDevice();
    if (expectedAudioSetup->outputName.empty() && expectedAudioSetup->outputDevice.empty())
    {
        // ported: the old initialise() with no saved state: the system's default devices, with
        // the channels the rack needs.
        auto* system=audioSystem();
        if (system==nullptr) return;
        ca::AudioSetup setup;
        setup.system=system->name();
        const auto inputs=neededInputChannels();
        for (const auto& device:system->devices())
        {
            if (device.isDefaultOutput && setup.outputDevice.empty()) {setup.outputDevice=device.id;setup.outputName=device.name;}
            if (inputs>0 && device.isDefaultInput && setup.inputDevice.empty()) {setup.inputDevice=device.id;setup.inputName=device.name;}
        }
        setup.outputChannels=firstChannels(2*rack->requiredOutputPairs());
        if (inputs>0) setup.inputChannels=firstChannels(inputs);
        const auto error=setAudioDeviceSetup(setup);
        if (error.empty() && matchesExpectedAudio()) {rememberCurrentAudio();resumeExpectedAudio();}
        return;
    }
    if (! expectedAudioType.empty() && currentAudioDeviceType()!=expectedAudioType)
    {
        closeAudioDevice();
        deviceManager.reset();   // audioSystem() makes the expected one
    }
    auto* system=audioSystem();
    if (system==nullptr) return;
    const auto devices=system->devices();
    const auto* output=findDevice(devices,expectedAudioSetup->outputDevice,expectedAudioSetup->outputName);
    if (output==nullptr || output->outputChannels<=0) return;
    if (! expectedAudioSetup->inputName.empty() || ! expectedAudioSetup->inputDevice.empty())
    {
        const auto* input=findDevice(devices,expectedAudioSetup->inputDevice,expectedAudioSetup->inputName);
        if (input==nullptr || input->inputChannels<=0) return;
    }
    if (setAudioDeviceSetup(*expectedAudioSetup).empty() && matchesExpectedAudio())
        resumeExpectedAudio();
}

void InstrumentHostService::enableAvailableMidiInputs()
{
    for (const auto& input : availableMidiInputs())
    {
       #if defined (__APPLE__)
        if (conspire::ctrl49::isCtrl49MacControlInput (input.identifier))
        {
            // The surface broker's own input. It may have been opened for playing while the
            // keyboard's four ports were still appearing one by one.
            setMidiInputDeviceEnabled (input.identifier, false);
            continue;
        }
       #endif
       #if defined (__linux__)
        // The surface broker reads the VIP controls and screen replies on USB cable 2.
        if (input.name == "CTRL49 MIDI 3" || txt::contains (disabledCtrl49Inputs, input.name))
            continue;
        if (isCtrl49PlayingInput (input.name)) txt::addIfNotAlreadyThere (openedCtrl49Inputs, input.identifier);
       #endif
        setMidiInputDeviceEnabled (input.identifier, ! txt::contains (disabledMidiIds, input.identifier));
    }
}

void InstrumentHostService::startAudio()
{
    // ported: audio-timing.json and midi-clock.json, which were audio-timing.xml and
    // midi-clock.xml: { "roundTrips": [ { "setup", "ms" } ] } and { "port": id }.
    if (options.dataDirectory != fs::path())
    {
        const auto timings = fromJson (loadFileAsString (options.dataDirectory / "audio-timing.json"));
        if (const auto* rows = arrayOf (prop (timings, "roundTrips")))
            for (const auto& row : *rows)
            {
                const auto value = hasProp (row, "ms") ? doubleOf (prop (row, "ms")) : -1.0;
                if (value >= 0 && value <= 1500.0) measuredRoundTrips[textOf (prop (row, "setup"))] = value;
            }
    }
    if (options.dataDirectory != fs::path())
    {
        const auto saved = fromJson (loadFileAsString (options.dataDirectory / "midi-clock.json"));
        if (saved.isObject())
            clockOutputId = textOf (prop (saved, "port"));
    }
    const auto file = options.dataDirectory / "audio-devices.json";
    auto settings = options.dataDirectory != fs::path() && fileExists (file)
                  ? fromJson (loadFileAsString (file)) : cv::Value();
    if (! settings.isObject()) settings = cv::Value();
    if (const auto& midi = prop (settings, "midiPreferences"); midi.isObject())
    {
        talkChannelByInput.clear();
        if (const auto* rows = arrayOf (prop (midi, "talkInputs")))
            for (const auto& item : *rows)
                talkChannelByInput[textOf (prop (item, "device"))] = clampTo (-1, 255, intOf (propOr (item, "channel", -1)));
        listenPairByOutput.clear();
        if (const auto* rows = arrayOf (prop (midi, "listenOutputs")))
            for (const auto& item : *rows)
                listenPairByOutput[textOf (prop (item, "device"))] = intOf (propOr (item, "pair", -1));
        clickPairByOutput.clear();
        if (const auto* rows = arrayOf (prop (midi, "clickOutputs")))
            for (const auto& item : *rows)
                clickPairByOutput[textOf (prop (item, "device"))] = intOf (propOr (item, "pair", -1));
        disabledMidiIds.clear();
        midiDisabledAt.clear();
        if (const auto* rows = arrayOf (prop (midi, "disabled")))
            for (const auto& item : *rows)
            {
                auto id=textOf (prop (item, "id"));
                txt::addIfNotAlreadyThere (disabledMidiIds, id);
                if (hasProp (item, "at")) midiDisabledAt[id]=textOf (prop (item, "at"));
            }
       #if defined (__linux__)
        disabledCtrl49Inputs.clear();
        for (const auto& name : stringsOf (prop (midi, "controllers")))
            txt::addIfNotAlreadyThere (disabledCtrl49Inputs, name);
       #endif
    }
    const bool haveSettings = hasProp (settings, "setup");
    if (haveSettings)
    {
        *expectedAudioSetup=ca::setupFromValue (prop (settings, "setup"));
        expectedAudioType=expectedAudioSetup->system;
    }
    const auto inputCount = neededInputChannels();
    auto opening = *expectedAudioSetup;
    if (haveSettings && inputCount > 0 && ! opening.inputChannels.empty())
        addChannelRange (opening.inputChannels, inputCount);
    const int outputCount = 2 * rack->getPerformance().outputPairs;
    // ported: the old initialise (inputs, outputs, saved state, default on failure only when there
    // was no saved state): the saved setup when there is one, else the system's default devices.
    std::string error;
    if (haveSettings && (! opening.outputDevice.empty() || ! opening.outputName.empty()))
    {
        if (! expectedAudioType.empty() && currentAudioDeviceType() != expectedAudioType)
        {
            closeAudioDevice();
            deviceManager.reset();
        }
        error = setAudioDeviceSetup (opening);
    }
    else if (auto* system = audioSystem())
    {
        ca::AudioSetup setup;
        setup.system = system->name();
        for (const auto& device : system->devices())
        {
            if (device.isDefaultOutput && setup.outputDevice.empty()) { setup.outputDevice = device.id; setup.outputName = device.name; }
            if (inputCount > 0 && device.isDefaultInput && setup.inputDevice.empty()) { setup.inputDevice = device.id; setup.inputName = device.name; }
        }
        setup.outputChannels = firstChannels (outputCount);
        if (inputCount > 0) setup.inputChannels = firstChannels (inputCount);
        error = setup.outputDevice.empty() ? std::string ("No audio output device was found.")
                                           : setAudioDeviceSetup (setup);
    }
    else
        error = "No audio system is available.";
    applyInputConnections();
    openRequiredOutputPairs();
    rack->setPracticeClickPair (activeAuxPair (clickPairByOutput));
    refreshListenRoute();

    // The graph must know the real device shape before the wiring against the input node is
    // rebuilt — prepare runs the rewire.
    if (auto* device = currentAudioDevice())
    {
        const auto info = device->info();
        rack->prepare (info.sampleRate, info.bufferSize, (int) info.activeInputs.size());
    }

    setPlayerGraph (*player, &rack->getGraph());
    addAudioCallback (&*deviceGate);
    admitExpectedAudio();
    // ported: the MIDI inputs' two callbacks (playerGate, then midiObserver) are wired where
    // each input is opened (setMidiInputDeviceEnabled).
   #if defined (_WIN32) || defined (__APPLE__)
    // WinRT enumerates paired MIDI devices asynchronously. A pedal can also wake after startup,
    // and on a Mac a keyboard plugged in later would otherwise stay switched off.
    // ported: midiDevices() answers the system's input changes while this token is held.
    midiInputListener = std::make_shared<int> (0);
   #endif
    enableAvailableMidiInputs();

    audioRunning = true;
    if (matchesExpectedAudio()) rememberCurrentAudio();
    admitExpectedAudio();
    refreshHardwarePorts();

    if (! error.empty())
        emitError ("Audio device: " + error);
}

void InstrumentHostService::openRequiredOutputPairs()
{
    auto* device = currentAudioDevice();
    if (!device) return;
    const auto key = currentAudioDeviceType() + "/" + currentAudioDeviceName();
    applyOutputConnections();
    int desired = rack->requiredOutputPairs();
    for (const auto* routes : { &clickPairByOutput, &listenPairByOutput })
        if (auto it = routes->find (key); it != routes->end() && it->second > 0 && it->second <= 7)
            desired = std::max (desired, it->second + 1);
    const auto needed = std::min (desired * 2, deviceOutputChannelCount());
    const auto info = device->info();
    const auto active = info.activeOutputs;
    auto channels = active;
    addChannelRange (channels, needed);
    const auto inputs = info.activeInputs;
    auto requiredInputs = inputs;
    addChannelRange (requiredInputs, std::min (neededInputChannels(),deviceInputChannelCount()));
    if (channels == active && requiredInputs == inputs) return;
    const auto previous = currentAudioSetup();
    auto setup = previous;
    setup.outputChannels = channels;
    if (requiredInputs != inputs) setup.inputChannels = requiredInputs;
    const auto error = setAudioDeviceSetup (setup);
    if (! error.empty())
    {
        setAudioDeviceSetup (previous);
        emitError ("Could not open the requested audio channels: " + error);
    }
    admitExpectedAudio();
}

void InstrumentHostService::restartAudioIfNeeded()
{
    if (! audioRunning)
        return;

    applyInputConnections();
    auto* device = currentAudioDevice();
    if (device && neededInputChannels() > (int) device->info().activeInputs.size())
    {
        stopAudio();
        startAudio();
    }
    else openRequiredOutputPairs();
}

std::string InstrumentHostService::audioTimingKey() const
{
    auto* device = currentAudioDevice();
    if (device == nullptr) return {};
    const auto setup = currentAudioSetup();
    const auto info = device->info();
    cv::Array key { currentAudioDeviceType(), setup.inputName,
        setup.outputName, info.sampleRate, info.bufferSize };
    return toJson (cv::Value (std::move (key)));
}

void InstrumentHostService::startLoopbackProbe()
{
    if(spareMuted->load()){emitError("The spare rig has muted outputs.");return;}
    endInputLearn();
    if (beforeProbe) return;
    auto* device = currentAudioDevice();
    if (! audioRunning || device == nullptr || deviceInputChannelCount() <= 0)
    {
        emitError ("Select an audio interface with an input and an output first.");
        return;
    }
    beforeProbe.emplace (currentAudioSetup());
    auto setup = beforeProbe->get();
    if (setup.inputName.empty() && setup.inputDevice.empty())
    {
        if (! separateInputsAndOutputs (deviceManager.get()))
        {
            setup.inputDevice = setup.outputDevice;
            setup.inputName = setup.outputName;
        }
        else
        {
            beforeProbe.reset();
            emitError ("Select a line input in Audio & MIDI first.");
            return;
        }
    }
    // ported: setBit (0) on channel masks that may have been "the default" before; an empty
    // list is "all of them" to ca, so an empty one becomes just channel 0.
    if (setup.inputChannels.empty()) setup.inputChannels = { 0 };
    else addChannelRange (setup.inputChannels, 1);
    if (setup.outputChannels.empty()) setup.outputChannels = { 0 };
    else addChannelRange (setup.outputChannels, 1);
    rack->panicAll();
    removeAudioCallback (&*deviceGate);
    const auto error = setAudioDeviceSetup (setup);
    device = currentAudioDevice();
    if (! error.empty() || device == nullptr)
    {
        finishLoopbackProbe (true);
        emitError (! error.empty() ? error : "The loopback ports could not be opened.");
        return;
    }
    probeTimingKey = audioTimingKey();
    probeRate = device->info().sampleRate;
    roundTripMs = -1.0;
    probeStatus = "Listening on input 1";
    loopbackProbe->reset (probeRate);
    probeDeadline = cb::counterMs() + 3500.0;
    addAudioCallback (&*loopbackProbe);
    emitAudioDevices();
}

void InstrumentHostService::finishLoopbackProbe (bool cancelled)
{
    if (! beforeProbe) return;
    const auto samples = loopbackProbe->samples();
    removeAudioCallback (&*loopbackProbe);
    probeStatus = cancelled ? "Cancelled" : samples >= 0 ? "Measured"
        : samples == AudioLoopbackProbe::deviceStopped ? "Audio interface stopped"
        : "No return detected. Check the cable and interface gain.";
    roundTripMs = ! cancelled && samples >= 0 && probeRate > 0 ? 1000.0 * samples / probeRate : -1.0;
    const auto previous = beforeProbe->get();
    beforeProbe.reset();
    const auto error = setAudioDeviceSetup (previous);
    addAudioCallback (&*deviceGate);
    admitExpectedAudio();
    if (! error.empty()) emitError ("Restoring audio after measurement: " + error);
    if (roundTripMs >= 0 && ! probeTimingKey.empty())
    {
        measuredRoundTrips[probeTimingKey] = roundTripMs;
        if (options.dataDirectory != fs::path())
        {
            cv::Array rows;
            for (const auto& [key, value] : measuredRoundTrips)
                rows.push_back (cv::Object { { "setup", key }, { "ms", value } });
            createDirectoryQuietly (options.dataDirectory);
            if (! writeTextAtomically (options.dataDirectory / "audio-timing.json",
                                       toJson (cv::Value (cv::Object { { "roundTrips", std::move (rows) } }))))
                emitError ("Could not save the measured round-trip latency.");
        }
    }
    emitAudioDevices();
}

void InstrumentHostService::emitAudioDevices()
{
    cv::Array outputs, inputs, types, rates, buffers;
    // ported: the systems this build has (ca::AudioSystem::names()); a system that cannot be used
    // here says so through unavailable(), as the old check for the JACK library did.
    for (const auto& name : ca::AudioSystem::names())
    {
        if (name != currentAudioDeviceType())
            if (const auto probe = ca::AudioSystem::create (name); probe == nullptr || ! probe->unavailable().empty())
                continue;
        types.push_back (name);
    }
    std::vector<ca::DeviceInfo> devices;
    if (auto* system = audioSystem())
    {
        devices = system->devices();
        const bool separate = separateInputsAndOutputs (system);
        for (const auto& device : devices)
        {
            if (separate && device.inputChannels > 0) inputs.push_back (device.name);
            if (device.outputChannels > 0) outputs.push_back (device.name);
        }
    }

    cv::Array midiInputs;
    for (const auto& input : availableMidiInputs())
    {
        cv::Object device;
        device.set ("id", input.identifier);
        device.set ("name", input.name);
        device.set ("enabled", isMidiInputDeviceEnabled (input.identifier));
        if (auto found=midiDisabledAt.find(input.identifier); found!=midiDisabledAt.end())
            device.set("disabledAt",found->second);
        midiInputs.push_back (cv::Value (std::move (device)));
    }

    // MIDI outputs ride the same on-demand answer: hardware parts pick their port here.
    cv::Array midiOutputs;
    for (const auto& [id, name] : listMidiOutputsNow())
        midiOutputs.push_back (cv::Object { { "id", id }, { "name", name } });

    auto* current = currentAudioDevice();
    const auto setupNow = currentAudioSetup();
    cv::Object obj;
    if (current != nullptr)
    {
        const auto info = current->info();
        if (const auto* shown = findDevice (devices, setupNow.outputDevice, setupNow.outputName))
        {
            for (auto rate : shown->sampleRates) rates.push_back (rate);
            for (auto size : shown->bufferSizes) buffers.push_back (size);
        }
        obj.set ("sampleRate", info.sampleRate);
        obj.set ("bufferSize", info.bufferSize);
    }
    obj.set ("probeActive", beforeProbe.has_value());
    const auto timingKey = audioTimingKey();
    const auto measured = measuredRoundTrips.find (timingKey);
    const bool currentProbe = beforeProbe || timingKey == probeTimingKey;
    const bool saved = (!currentProbe || probeStatus.empty()) && measured != measuredRoundTrips.end();
    obj.set ("probeStatus", saved ? std::string ("Last measured") : (currentProbe ? probeStatus : std::string()));
    obj.set ("roundTripMs", saved ? measured->second : (currentProbe ? roundTripMs : -1.0));
    obj.set ("deviceTypes", types);
    obj.set ("deviceType", currentAudioDeviceType());
    obj.set ("sampleRates", rates);
    obj.set ("bufferSizes", buffers);
    obj.set ("inputs", inputs);
    obj.set ("inputName", setupNow.inputName);
    obj.set ("outputs", outputs);
    obj.set ("current", current != nullptr ? currentAudioDeviceName() : std::string());
    obj.set ("midiInputs", midiInputs);
    obj.set ("midiOutputs", midiOutputs);
    obj.set ("oscOutputs", oscOutputs());
    obj.set ("clockOutput", clockOutputId);
    obj.set ("clockOutputReady", ! activeClockOutputId.empty());
    // The Mackie section: whether HoSTage reads it, and which inputs it would read — so the
    // setting can say what it is about, or that nothing connected has one.
    obj.set ("mackieSection", mackieSection.load());
    cv::Array mackiePorts;
    for (const auto& input : availableMidiInputs())
        if (mackie::isMackiePort (input.name))
            mackiePorts.push_back (input.name);
    obj.set ("mackiePorts", mackiePorts);
    obj.set ("talkbackInput",selectedTalkInput());
    cv::Array listenDevices;
    for(const auto& [name,label]:listenOutputs)
        listenDevices.push_back (cv::Object { { "name", name }, { "label", label } });
    obj.set("listenDevices",listenDevices);
    obj.set("listenDevice",listenDeviceName);
    obj.set("listenReady",listenDeviceReady);
    obj.set ("listenPair", activeAuxPair (listenPairByOutput));
    obj.set ("clickPair", activeAuxPair (clickPairByOutput));
    obj.set ("availableOutputPairs", current != nullptr ? std::min (8, deviceOutputChannelCount() / 2) : 0);
    obj.set ("availableInputs", current != nullptr ? deviceInputChannelCount() : 0);
    obj.set ("inputChannels", current != nullptr ? (int) current->info().activeInputs.size() : 0);

    if (options.emit != nullptr)
        options.emit ("instrumentHostAudioDevices", cv::Value (std::move (obj)));
}

std::map<std::string, std::string> InstrumentHostService::listMidiOutputsNow() const
{
    if (options.listMidiOutputs != nullptr)
        return options.listMidiOutputs();

    std::map<std::string, std::string> out;
    // ported: the MIDI system is opened on first use; listing is a read, so the const is cast off.
    if (auto* system = const_cast<InstrumentHostService*> (this)->midiDevices())
        for (const auto& port : system->outputs())
            out[port.handle] = port.name.displayName;
    return out;
}

// Clock and notes can address the same hardware, including exclusive-access Windows ports.
std::shared_ptr<cm::MidiSystem::Output> InstrumentHostService::sharedMidiPort (const std::string& id)
{
    auto* system = midiDevices();
    if (system == nullptr) return {};
    for (const auto& port : system->outputs())
        if (port.handle == id)
        {
            std::string detail;
            if (openMidiPortNames[id] == port.name.displayName)
                if (auto existing = openMidiPorts[id].lock()) return existing;
            openMidiPorts.erase (id);
            openMidiPortNames[id] = port.name.displayName;
            std::shared_ptr<cm::MidiSystem::Output> output = system->openOutput (port, detail);
            if (output) openMidiPorts[id] = output;
            return output;
        }
    return {};
}

MidiSink InstrumentHostService::openMidiOutputNow (const std::string& deviceId,
                                                                  std::string& errorOut)
{
    if (options.openMidiOutput != nullptr)
    {
        auto sink=options.openMidiOutput(deviceId,errorOut);
        if(!sink) return {};
        return [sink=std::move(sink),muted=spareMuted](const cm::MidiBuffer& messages){if(!muted->load()) sink(messages);};
    }

    auto shared = sharedMidiPort (deviceId);
    if (shared == nullptr)
    {
        errorOut = "Cannot open MIDI output.";
        return {};
    }

    // Sending from the audio thread is the pragmatic choice for a live rig's note
    // traffic — MIDI ports drain far faster than a block lasts; the shared_ptr keeps the
    // device alive as long as any sender still holds the sink.
    return [shared,muted=spareMuted] (const cm::MidiBuffer& messages)
    {
        if(muted->load()) return;
        for (const auto& metadata : messages)
        {
            const auto& message = metadata.getMessage();
            shared->send (std::span<const std::uint8_t> (message.getRawData(), (size_t) message.getRawDataSize()));
        }
    };
}

std::string InstrumentHostService::midiInterfaceKey() const
{
    const auto key=outputInterfaceKey();
    return key.empty() ? std::string ("MIDI only") : key;
}

bool InstrumentHostService::saveMidiConnections (const InterfaceMidiMap& next)
{
    if (options.dataDirectory == fs::path()) return false;
    createDirectoryQuietly (options.dataDirectory);
    // ported: midi-connections.json (it was midi-connections.xml).
    if (!writeTextAtomically(options.dataDirectory / "midi-connections.json",toJson (next.toValue())))
    {emitError("Could not save MIDI port mappings.");return false;}
    midiConnections=next;
    return true;
}

void InstrumentHostService::observeMidiEndpoint (const std::string& id,const std::string& name,const cm::MidiMessage& message)
{
    if (message.isSysEx()) discovery->receive(id,message);
    if (message.isSysEx() && readingProfile.load())
    {
        std::scoped_lock lock (profileReadLock);
        const auto bytes = (size_t)message.getRawDataSize();
        if (id == readEndpoint && (readEndpointName.empty() || name == readEndpointName)
            && readBytes + bytes <= 1024 * 1024 && readMessages.size() < 128)
        {
            readMessages.push_back (message);
            readBytes += bytes;
        }
    }
    if (panelListening.load() && message.getRawDataSize() <= 1024 * 1024)
    {
        std::scoped_lock lock (panelMidiLock);
        if (id == panelInput && name == panelInputName && panelMidi.size() < 128) panelMidi.push_back (message);
    }
    if (!message.isNoteOn() && !message.isController()) return;
    if (watchLineMidi.load())
    {
        std::scoped_lock lock(lineMidiLock);
        if (pendingLineMidi.size()<64 && std::none_of(pendingLineMidi.begin(),pendingLineMidi.end(),
            [&](const auto& port){return port.id==id;})) pendingLineMidi.push_back({id,name});
    }
    if (!midiPortLearnArmed.load()) return;
    std::scoped_lock lock(midiPortLearnLock);
    if (midiPortLearnArmed.exchange(false))
    {
        receivedPortId=id;
        receivedPortName=name;
    }
}

void InstrumentHostService::stopMidiPortLearn (const std::string& result)
{
    midiPortLearnArmed.store(false);
    if (midiLearnPart.empty()) return;
    if (options.emit)
    {
        cv::Object state;
        state.set("partId",midiLearnPart);
        state.set("listening",false);
        state.set("result",result);
        options.emit("instrumentHostMidiPortLearn",cv::Value(std::move(state)));
    }
    midiLearnPart.clear();
    midiLearnConnection.clear();
}

void InstrumentHostService::pollMidiPortLearn()
{
    if (midiLearnPart.empty()) return;
    if (stageLocked || !rack->getPerformance().findPart(midiLearnPart) || midiLearnInterface!=midiInterfaceKey()
        || cb::counterMs()>midiLearnDeadline)
    { stopMidiPortLearn("Learning ended."); return; }
    if (midiPortLearnArmed.load()) return;
    std::string id,name;
    {
        std::scoped_lock lock(midiPortLearnLock);
        id=receivedPortId; name=receivedPortName;
    }
    const auto outputs=listMidiOutputsNow();
    if (outputs.find(id)==outputs.end())
    {
        std::vector<std::string> matches;
        for (const auto& [key,portName] : outputs) if (portName==name) matches.push_back(key);
        if (matches.size()!=1)
        {
            stopMidiPortLearn("Heard "+name+" ("+id+"). Choose its output port from the list.");
            return;
        }
        id=matches[0];
    }
    cv::Object cmd;
    cmd.set("cmd","mapNamedMidi");
    cmd.set("partId",midiLearnPart);
    cmd.set("name",midiLearnConnection);
    cmd.set("port",id);
    stopMidiPortLearn("Heard "+name+" ("+id+").");
    handleCommand(cv::Value(std::move(cmd)));
}

} // namespace conspire::host
