#include "Library.h"

#include "AtomicFileWrite.h"

#include <algorithm>
#include <cstring>
#include <deque>
#include <limits>
#include <map>
#include <mutex>
#include <optional>
#include <utility>

namespace conspire::host
{

bool LibraryChanges::isEmpty() const
{
    return records.empty() && usage.empty() && removedRecords.empty()
             && smartCollections.empty() && removedSmartCollections.empty();
}

void LibraryChanges::absorb (LibraryChanges later)
{
    for (const auto& id : later.removedRecords)
    {
        records.erase (id);
        usage.erase (id);
        removedRecords.insert (id);
    }
    for (const auto& [id, fields] : later.records)
    {
        records[id] |= fields;
        removedRecords.erase (id);
    }
    for (const auto& [id, delta] : later.usage)
    {
        auto& into = usage[id];
        into.loads += delta.loads;
        into.auditions += delta.auditions;
        into.lastLoadedAtMs = std::max (into.lastLoadedAtMs, delta.lastLoadedAtMs);
    }
    for (const auto& id : later.removedSmartCollections)
    {
        smartCollections.erase (id);
        removedSmartCollections.insert (id);
    }
    for (const auto& id : later.smartCollections)
    {
        smartCollections.insert (id);
        removedSmartCollections.erase (id);
    }
}

const LibraryRecord* Library::find (const juce::String& recordId) const
{
    for (const auto& record : records)
        if (record.recordId == recordId)
            return &record;
    return nullptr;
}

LibraryRecord* Library::edit (const juce::String& recordId, juce::uint32 fields)
{
    for (auto& record : records)
        if (record.recordId == recordId)
        {
            noteChanged (recordId, fields);
            return &record;
        }
    return nullptr;
}

void Library::noteChanged (const juce::String& recordId, juce::uint32 fields)
{
    if (fields != 0)
        changes.records[recordId] |= fields;
}

LibraryChanges Library::takePendingChanges()
{
    return std::exchange (changes, {});
}

void Library::restorePendingChanges (LibraryChanges unwritten)
{
    unwritten.absorb (std::exchange (changes, {}));
    changes = std::move (unwritten);

    // A record removed in the meantime was dropped from the journal by removeRecord, but the
    // put-back journal still names it. Writing it would bring back a record that is gone from
    // memory, so anything no longer here is forgotten — unless it is a removal, which must land.
    std::set<juce::String> present;
    for (const auto& record : records)
        present.insert (record.recordId);
    for (auto it = changes.records.begin(); it != changes.records.end();)
        it = present.count (it->first) == 0 ? changes.records.erase (it) : std::next (it);
    for (auto it = changes.usage.begin(); it != changes.usage.end();)
        it = present.count (it->first) == 0 ? changes.usage.erase (it) : std::next (it);
}

juce::String Library::addCapturedRecord (LibraryRecord record)
{
    record.recordId = juce::Uuid().toDashedString();
    record.factory = false;
    record.missing = false;
    if (record.addedAtMs <= 0)
        record.addedAtMs = juce::Time::currentTimeMillis();
    const auto id = record.recordId;
    records.add (std::move (record));
    changes.records[id] = LibraryChanges::created;
    return id;
}

bool Library::adoptRecord (LibraryRecord record)
{
    if (record.recordId.isEmpty() || find (record.recordId) != nullptr)
        return false;
    if (record.addedAtMs <= 0)
        record.addedAtMs = juce::Time::currentTimeMillis();
    const auto id = record.recordId;
    records.add (std::move (record));
    changes.records[id] = LibraryChanges::created;
    return true;
}

bool Library::removeRecord (const juce::String& recordIdToRemove)
{
    // Copied, because callers pass `record->recordId` — a reference into the element this is
    // about to destroy — and the journal needs the id after it is gone.
    const auto recordId = recordIdToRemove;
    for (int i = 0; i < records.size(); ++i)
        if (records.getReference (i).recordId == recordId)
        {
            records.remove (i);

            // A record that was never written needs no tombstone: forgetting it is the whole
            // removal. That is the failed-capture path, where a record added a moment ago is
            // taken back because the store could not write it.
            const auto pending = changes.records.find (recordId);
            const bool neverWritten = pending != changes.records.end()
                                        && (pending->second & LibraryChanges::created) != 0;
            changes.records.erase (recordId);
            changes.usage.erase (recordId);
            if (! neverWritten)
                changes.removedRecords.insert (recordId);
            return true;
        }
    return false;
}

juce::String Library::putSmartCollection (SmartCollection collection)
{
    if (collection.collectionId.isEmpty())
        collection.collectionId = juce::Uuid().toDashedString();

    const auto id = collection.collectionId;
    changes.smartCollections.insert (id);
    changes.removedSmartCollections.erase (id);

    for (auto& existing : smartCollections)
        if (existing.collectionId == id)
        {
            existing = std::move (collection);
            return id;
        }

    smartCollections.add (std::move (collection));
    return id;
}

bool Library::removeSmartCollection (const juce::String& collectionIdToRemove)
{
    const auto collectionId = collectionIdToRemove;   // see removeRecord
    for (int i = 0; i < smartCollections.size(); ++i)
        if (smartCollections.getReference (i).collectionId == collectionId)
        {
            smartCollections.remove (i);
            changes.smartCollections.erase (collectionId);
            changes.removedSmartCollections.insert (collectionId);
            return true;
        }
    return false;
}

void Library::mergeVendorScan (const juce::String& sourceType, juce::Array<LibraryRecord> scanned,
                               const juce::String& locatorScope)
{
    // Three-pass identity match, and the first pass is what keeps twins honest. Two files
    // with identical bytes have identical fingerprints — not a corner case: a user who copies
    // a preset into a second folder has made one — and a fingerprint-first claim then hands
    // whichever record the filesystem happens to list first to whichever file arrives first.
    // That is how a rescan on NTFS stole a missing record's identity while the same code
    // passed on ext4: the outcome depended on directory enumeration order (§18.6.6 — identity
    // is fingerprint AND source, never either alone).
    //
    //   1. Same content at its own path — a file that has not moved claims itself.
    //   2. Same content elsewhere      — a renamed or moved file keeps its record, preferring
    //                                    a record that was PRESENT until now: after pass 1,
    //                                    an unclaimed present record is one whose file
    //                                    vanished in this very scan, which is exactly what a
    //                                    rename looks like. A long-missing twin is the rename
    //                                    candidate of last resort, not the first.
    //   3. Same path, changed content  — an edited file keeps its record.
    //
    // Anything unmatched is genuinely new.
    juce::Array<LibraryRecord*> existing;
    for (auto& record : records)
        if (record.sourceType == sourceType
            && (locatorScope.isEmpty() || record.sourceLocator.startsWith (locatorScope)))
            existing.add (&record);

    juce::Array<bool> matched;
    matched.insertMultiple (0, false, existing.size());

    const auto claim = [&] (LibraryRecord& incoming, auto predicate) -> bool
    {
        for (int i = 0; i < existing.size(); ++i)
        {
            if (matched[i] || ! predicate (*existing[i]))
                continue;

            // A rescan refreshes what the VENDOR says and nothing else. Everything CONspire or
            // the user put on the record outlives it — the same rule §18.6.5 states for
            // favourites, and for the same reason: a rescan is not an event that should be able
            // to destroy work. The measurements cost an hour of listening, the saves are
            // somebody's history, and the captured parts are what a substitution is computed
            // from; all three used to go silently when a plug-in was simply loaded again.
            auto& record = *existing[i];
            const auto before = record;
            const auto keepId = record.recordId;
            // When it first arrived is a fact about this record, not about the vendor's file —
            // and a rescan that restamped it would make the whole library look new every time
            // somebody pointed the scanner at it again, which is the opposite of what an
            // arrival time is for.
            const auto keepAddedAtMs = record.addedAtMs;
            // Folded stays folded. Without this the next scan un-hides every duplicate somebody
            // tidied away, which is exactly how deleting them failed.
            const auto keepHidden = record.hidden;
            // How often somebody reached for this sound is a fact about them, not about the
            // vendor's file. A rescan that reset it would quietly make a well-played library
            // look untouched — the same class of loss the ratings are kept for.
            const auto keepLoadCount = record.loadCount;
            const auto keepLastLoadedAtMs = record.lastLoadedAtMs;
            const auto keepAuditionCount = record.auditionCount;
            const auto keepUser = record.user;
            const auto keepSonic = record.sonic;
            const auto keepSonicFingerprint = record.sonicFingerprint;
            const auto keepSonicRefusal = record.sonicRefusal;
            const auto keepVersions = record.versions;
            const auto keepBranchedFrom = record.branchedFromRecordId;
            const auto keepParts = record.parts;
            record = incoming;
            record.recordId = keepId;
            record.addedAtMs = keepAddedAtMs;
            record.hidden = keepHidden;
            record.loadCount = keepLoadCount;
            record.lastLoadedAtMs = keepLastLoadedAtMs;
            record.auditionCount = keepAuditionCount;
            record.user = keepUser;
            record.sonic = keepSonic;
            record.sonicFingerprint = keepSonicFingerprint;
            record.sonicRefusal = keepSonicRefusal;
            record.versions = keepVersions;
            record.branchedFromRecordId = keepBranchedFrom;
            record.parts = keepParts;
            record.missing = false;
            matched.set (i, true);

            // Journal only what the rescan actually moved. A scan of an unchanged folder finds
            // twelve thousand records exactly as they were, and writing them all back would be
            // twelve thousand row updates that every other open CONspire then reads again.
            juce::uint32 moved = 0;
            if (record.type != before.type || record.sourceType != before.sourceType
                || record.sourceLocator != before.sourceLocator || record.name != before.name
                || record.manufacturer != before.manufacturer || record.instrument != before.instrument
                || record.targetCeId != before.targetCeId || record.category != before.category
                || record.rackManifestJson != before.rackManifestJson
                || record.classIdHex != before.classIdHex || record.fingerprint != before.fingerprint
                || record.factory != before.factory)
                moved |= LibraryChanges::identity;
            if (record.stateBlobBase64 != before.stateBlobBase64)
                moved |= LibraryChanges::state;
            if (before.missing)
                moved |= LibraryChanges::missing;
            noteChanged (keepId, moved);
            return true;
        }
        return false;
    };

    // Pass 1 runs over EVERY incoming file before pass 2 sees any of them, deliberately:
    // per-file cascading would let an early arrival take a later file's record by fingerprint
    // before that file had the chance to claim itself by path.
    juce::Array<LibraryRecord*> pending;
    for (auto& incoming : scanned)
        if (! claim (incoming, [&] (const LibraryRecord& r) { return r.fingerprint == incoming.fingerprint
                                                                  && r.sourceLocator.isNotEmpty()
                                                                  && r.sourceLocator == incoming.sourceLocator; }))
            pending.add (&incoming);

    juce::Array<LibraryRecord> fresh;
    for (auto* incomingPtr : pending)
    {
        auto& incoming = *incomingPtr;
        if (claim (incoming, [&] (const LibraryRecord& r) { return r.fingerprint == incoming.fingerprint
                                                                 && ! r.missing; }))
            continue;
        if (claim (incoming, [&] (const LibraryRecord& r) { return r.fingerprint == incoming.fingerprint; }))
            continue;
        if (claim (incoming, [&] (const LibraryRecord& r) { return r.sourceLocator.isNotEmpty()
                                                                && r.sourceLocator == incoming.sourceLocator; }))
            continue;

        incoming.recordId = juce::Uuid().toDashedString();
        incoming.missing = false;
        fresh.add (std::move (incoming));
    }

    // Unclaimed vendor records lost their source: marked, kept, repairable — favourites and
    // notes are the user's, not the rescan's (baseline §18.6.5).
    for (int i = 0; i < existing.size(); ++i)
        if (! matched[i] && ! existing[i]->missing)
        {
            existing[i]->missing = true;
            noteChanged (existing[i]->recordId, LibraryChanges::missing);
        }

    // `fresh` is what survived all three identity passes unclaimed, which the comment at the
    // top of this function calls genuinely new — so this is the one moment a scanned preset
    // has ever been new, and the only place to say when.
    const auto arrivedAtMs = juce::Time::currentTimeMillis();
    for (auto& record : fresh)
    {
        record.addedAtMs = arrivedAtMs;
        changes.records[record.recordId] = LibraryChanges::created;
        records.add (std::move (record));
    }
}

bool Library::setUserMetadata (const juce::String& recordId, const LibraryRecord::UserMetadata& user)
{
    // Field by field, because the caller hands over the whole block even when one star moved,
    // and the store must write the star alone: another process may be editing the notes.
    if (auto* record = edit (recordId, 0))
    {
        juce::uint32 moved = 0;
        if (record->user.favourite != user.favourite)     moved |= LibraryChanges::favourite;
        if (record->user.rating != user.rating)           moved |= LibraryChanges::rating;
        if (record->user.notes != user.notes)             moved |= LibraryChanges::notes;
        if (record->user.tags != user.tags)               moved |= LibraryChanges::tags;
        if (record->user.collections != user.collections) moved |= LibraryChanges::collections;
        record->user = user;
        noteChanged (recordId, moved);
        return true;
    }
    return false;
}

bool Library::noteRecordUsed (const juce::String& recordId, bool audition, juce::int64 nowMs)
{
    auto* record = edit (recordId, 0);
    if (record == nullptr)
        return false;

    auto& delta = changes.usage[recordId];
    if (audition)
    {
        ++record->auditionCount;
        ++delta.auditions;
        return true;
    }

    ++record->loadCount;
    record->lastLoadedAtMs = nowMs;
    ++delta.loads;
    delta.lastLoadedAtMs = std::max (delta.lastLoadedAtMs, nowMs);
    return true;
}

bool Library::setRecordHidden (const juce::String& recordId, bool hidden)
{
    if (auto* record = edit (recordId, 0))
    {
        if (record->hidden != hidden)
            noteChanged (recordId, LibraryChanges::hidden);
        record->hidden = hidden;
        return true;
    }
    return false;
}

juce::var capturedPartsToVar (const juce::Array<CapturedPart>& parts)
{
    juce::Array<juce::var> partVars;
    for (const auto& part : parts)
    {
        auto* pv = new juce::DynamicObject();
        pv->setProperty ("partId",     part.partId);
        pv->setProperty ("pluginCeId", part.pluginCeId);
        pv->setProperty ("pluginName", part.pluginName);
        pv->setProperty ("presetName", part.presetName);
        if (part.sonic.measured)
        {
            auto* m = new juce::DynamicObject();
            m->setProperty ("brightness", part.sonic.brightness);
            m->setProperty ("attack",     part.sonic.attack);
            m->setProperty ("tail",       part.sonic.tail);
            m->setProperty ("width",      part.sonic.width);
            m->setProperty ("noisiness",  part.sonic.noisiness);
            m->setProperty ("dynamics",   part.sonic.dynamics);
            pv->setProperty ("sonic", juce::var (m));
        }
        partVars.add (juce::var (pv));
    }
    return partVars;
}

juce::Array<CapturedPart> capturedPartsFromVar (const juce::var& stored)
{
    juce::Array<CapturedPart> parts;
    if (const auto* storedParts = stored.getArray())
        for (const auto& pv : *storedParts)
        {
            CapturedPart part;
            part.partId     = pv.getProperty ("partId", {}).toString();
            part.pluginCeId = pv.getProperty ("pluginCeId", {}).toString();
            part.pluginName = pv.getProperty ("pluginName", {}).toString();
            part.presetName = pv.getProperty ("presetName", {}).toString();
            if (const auto m = pv.getProperty ("sonic", {}); m.isObject())
            {
                part.sonic.measured   = true;
                part.sonic.brightness = (float) (double) m.getProperty ("brightness", 0.0);
                part.sonic.attack     = (float) (double) m.getProperty ("attack", 0.0);
                part.sonic.tail       = (float) (double) m.getProperty ("tail", 0.0);
                part.sonic.width      = (float) (double) m.getProperty ("width", 0.0);
                part.sonic.noisiness  = (float) (double) m.getProperty ("noisiness", 0.0);
                part.sonic.dynamics   = (float) (double) m.getProperty ("dynamics", 0.0);
            }
            parts.add (std::move (part));
        }
    return parts;
}

juce::var Library::toVar() const
{
    juce::Array<juce::var> recordVars;
    for (const auto& record : records)
    {
        auto* u = new juce::DynamicObject();
        u->setProperty ("favourite",   record.user.favourite);
        u->setProperty ("rating",      record.user.rating);
        u->setProperty ("notes",       record.user.notes);
        u->setProperty ("tags",        [&] { juce::Array<juce::var> a;
                                             for (const auto& t : record.user.tags) a.add (t);
                                             return a; }());
        u->setProperty ("collections", [&] { juce::Array<juce::var> a;
                                             for (const auto& c : record.user.collections) a.add (c);
                                             return a; }());

        auto* r = new juce::DynamicObject();
        r->setProperty ("recordId",        record.recordId);
        if (record.addedAtMs > 0)
            r->setProperty ("addedAtMs",   (double) record.addedAtMs);
        if (record.hidden)
            r->setProperty ("hidden",      true);
        // Written only when there is something to write: a library of twelve thousand records
        // that has never been played should not grow three zeroes per row on disk.
        if (record.loadCount > 0)
            r->setProperty ("loadCount",   record.loadCount);
        if (record.lastLoadedAtMs > 0)
            r->setProperty ("lastLoadedAtMs", (double) record.lastLoadedAtMs);
        if (record.auditionCount > 0)
            r->setProperty ("auditionCount", record.auditionCount);
        r->setProperty ("type",            record.type);
        r->setProperty ("sourceType",      record.sourceType);
        r->setProperty ("sourceLocator",   record.sourceLocator);
        r->setProperty ("name",            record.name);
        r->setProperty ("manufacturer",    record.manufacturer);
        r->setProperty ("instrument",      record.instrument);
        r->setProperty ("targetCeId",      record.targetCeId);
        r->setProperty ("category",        record.category);
        r->setProperty ("stateBlob",       record.stateBlobBase64);
        r->setProperty ("rackManifest",    record.rackManifestJson);
        r->setProperty ("classIdHex",      record.classIdHex);
        r->setProperty ("fingerprint",     record.fingerprint);
        r->setProperty ("factory",         record.factory);
        r->setProperty ("missing",         record.missing);
        r->setProperty ("user",            juce::var (u));

        if (record.sonic.measured)
        {
            auto* m = new juce::DynamicObject();
            m->setProperty ("silent",     record.sonic.silent);
            m->setProperty ("brightness", record.sonic.brightness);
            m->setProperty ("centroidHz", record.sonic.centroidHz);
            m->setProperty ("attack",     record.sonic.attack);
            m->setProperty ("attackSeconds", record.sonic.attackSeconds);
            m->setProperty ("tail",       record.sonic.tail);
            m->setProperty ("tailSeconds", record.sonic.tailSeconds);
            m->setProperty ("width",      record.sonic.width);
            m->setProperty ("noisiness",  record.sonic.noisiness);
            m->setProperty ("dynamics",   record.sonic.dynamics);
            m->setProperty ("peak",       record.sonic.peak);
            m->setProperty ("cost",       record.sonic.cost);
            m->setProperty ("costPercent", record.sonic.costPercent);
            m->setProperty ("latencySamples", record.sonic.latencySamples);
            m->setProperty ("envelope", [&record] { juce::Array<juce::var> a;
                                                    for (auto v : record.sonic.envelope) a.add (v);
                                                    return a; }());
            r->setProperty ("sonic", juce::var (m));
        }

        // Outside the block above on purpose: this is the fingerprint of the last ATTEMPT, and
        // an attempt that produced no measurement is exactly the case that has to be
        // remembered — otherwise the auditioner walks into the same crashing preset every run.
        if (record.sonicFingerprint.isNotEmpty())
            r->setProperty ("sonicFingerprint", record.sonicFingerprint);
        if (record.sonicRefusal.isNotEmpty())
            r->setProperty ("sonicRefusal", record.sonicRefusal);

        if (! record.versions.isEmpty())
        {
            juce::Array<juce::var> versionVars;
            for (const auto& version : record.versions)
            {
                auto* v = new juce::DynamicObject();
                v->setProperty ("versionId", version.versionId);
                v->setProperty ("label",     version.label);
                v->setProperty ("savedAtMs", version.savedAtMs);
                v->setProperty ("stateBlob", version.stateBlobBase64);
                v->setProperty ("origin",    version.origin);
                versionVars.add (juce::var (v));
            }
            r->setProperty ("versions", versionVars);
        }
        if (record.branchedFromRecordId.isNotEmpty())
            r->setProperty ("branchedFrom", record.branchedFromRecordId);

        if (! record.parts.isEmpty())
            r->setProperty ("parts", capturedPartsToVar (record.parts));
        recordVars.add (juce::var (r));
    }

    juce::Array<juce::var> collectionVars;
    for (const auto& collection : smartCollections)
    {
        auto* c = new juce::DynamicObject();
        c->setProperty ("collectionId", collection.collectionId);
        c->setProperty ("name",         collection.name);
        c->setProperty ("query",        libraryQueryToVar (collection.query));
        collectionVars.add (juce::var (c));
    }

    auto* root = new juce::DynamicObject();
    root->setProperty ("records", recordVars);
    root->setProperty ("smartCollections", collectionVars);
    return juce::var (root);
}

Library Library::fromVar (const juce::var& stored)
{
    Library library;

    if (const auto* collections = stored.getProperty ("smartCollections", {}).getArray())
        for (const auto& c : *collections)
        {
            SmartCollection collection;
            collection.collectionId = c.getProperty ("collectionId", {}).toString();
            collection.name         = c.getProperty ("name", {}).toString();
            collection.query        = libraryQueryFromVar (c.getProperty ("query", {}));
            if (collection.collectionId.isNotEmpty())
                library.smartCollections.add (std::move (collection));
        }

    const auto* array = stored.getProperty ("records", {}).getArray();
    if (array == nullptr)
        return library;

    for (const auto& r : *array)
    {
        LibraryRecord record;
        record.recordId = r.getProperty ("recordId", {}).toString();
        // Absent on every record written before the field existed, and zero is right for them:
        // a library that has always been there is not new.
        record.addedAtMs = (juce::int64) (double) r.getProperty ("addedAtMs", 0.0);
        record.hidden = (bool) r.getProperty ("hidden", false);
        record.loadCount = juce::jmax (0, (int) r.getProperty ("loadCount", 0));
        record.lastLoadedAtMs = (juce::int64) (double) r.getProperty ("lastLoadedAtMs", 0.0);
        record.auditionCount = juce::jmax (0, (int) r.getProperty ("auditionCount", 0));
        if (record.recordId.isEmpty())
            continue;   // damaged row; keep loading the rest

        record.type            = r.getProperty ("type", {}).toString();
        record.sourceType      = r.getProperty ("sourceType", {}).toString();
        record.sourceLocator   = r.getProperty ("sourceLocator", {}).toString();
        record.name            = r.getProperty ("name", {}).toString();
        record.manufacturer    = r.getProperty ("manufacturer", {}).toString();
        record.instrument      = r.getProperty ("instrument", {}).toString();
        record.targetCeId      = r.getProperty ("targetCeId", {}).toString();
        record.category        = r.getProperty ("category", {}).toString();
        record.stateBlobBase64 = r.getProperty ("stateBlob", {}).toString();
        record.rackManifestJson= r.getProperty ("rackManifest", {}).toString();
        record.classIdHex      = r.getProperty ("classIdHex", {}).toString();
        record.fingerprint     = r.getProperty ("fingerprint", {}).toString();
        record.factory         = (bool) r.getProperty ("factory", false);
        record.missing         = (bool) r.getProperty ("missing", false);

        if (const auto m = r.getProperty ("sonic", {}); m.isObject())
        {
            auto& sonic = record.sonic;
            sonic.measured   = true;
            sonic.silent     = (bool) m.getProperty ("silent", false);
            sonic.brightness = (float) (double) m.getProperty ("brightness", 0.0);
            sonic.centroidHz = (float) (double) m.getProperty ("centroidHz", 0.0);
            sonic.attack     = (float) (double) m.getProperty ("attack", 0.0);
            sonic.attackSeconds = (float) (double) m.getProperty ("attackSeconds", 0.0);
            sonic.tail       = (float) (double) m.getProperty ("tail", 0.0);
            sonic.tailSeconds = (float) (double) m.getProperty ("tailSeconds", 0.0);
            sonic.width      = (float) (double) m.getProperty ("width", 0.0);
            sonic.noisiness  = (float) (double) m.getProperty ("noisiness", 0.0);
            sonic.dynamics   = (float) (double) m.getProperty ("dynamics", 0.0);
            sonic.peak       = (float) (double) m.getProperty ("peak", 0.0);
            sonic.cost       = (float) (double) m.getProperty ("cost", 0.0);
            sonic.costPercent = (float) (double) m.getProperty ("costPercent", 0.0);
            sonic.latencySamples = (int) m.getProperty ("latencySamples", 0);
            if (const auto* envelope = m.getProperty ("envelope", {}).getArray())
                for (const auto& v : *envelope)
                    sonic.envelope.add (juce::jlimit (0.0f, 1.0f, (float) (double) v));
        }

        record.sonicFingerprint = r.getProperty ("sonicFingerprint", {}).toString();
        record.sonicRefusal     = r.getProperty ("sonicRefusal", {}).toString();

        if (const auto* stored = r.getProperty ("versions", {}).getArray())
            for (const auto& v : *stored)
            {
                LibraryVersion version;
                version.versionId = v.getProperty ("versionId", {}).toString();
                version.label = v.getProperty ("label", {}).toString();
                version.savedAtMs = (juce::int64) (double) v.getProperty ("savedAtMs", 0.0);
                version.stateBlobBase64 = v.getProperty ("stateBlob", {}).toString();
                version.origin = (bool) v.getProperty ("origin", false);
                if (version.versionId.isNotEmpty())
                    record.versions.add (std::move (version));
            }
        record.branchedFromRecordId = r.getProperty ("branchedFrom", {}).toString();

        record.parts = capturedPartsFromVar (r.getProperty ("parts", {}));

        const auto u = r.getProperty ("user", {});
        record.user.favourite = (bool) u.getProperty ("favourite", false);
        record.user.rating    = juce::jlimit (0, 5, (int) u.getProperty ("rating", 0));
        record.user.notes     = u.getProperty ("notes", {}).toString();
        if (const auto* tags = u.getProperty ("tags", {}).getArray())
            for (const auto& t : *tags)
                record.user.tags.add (t.toString());
        if (const auto* collections = u.getProperty ("collections", {}).getArray())
            for (const auto& c : *collections)
                record.user.collections.add (c.toString());

        library.records.add (std::move (record));
    }

    return library;
}

Library::LoadResult Library::loadFrom (const juce::File& file)
{
    *this = Library();

    if (! file.existsAsFile())
        return LoadResult::absent;

    // Everything below this line is the same question asked three ways: did we actually READ
    // the library? An empty string is what a locked or unreadable file gives back (JUCE reports
    // no error for it), a parse failure is a truncated or corrupted document, and a document
    // that is not an object is not this format at all. None of them is an empty library, and
    // the difference matters because whoever called this is about to act on the answer: the
    // import into the database would otherwise start an empty library in its place.
    const auto text = file.loadFileAsString();
    juce::var parsed;

    if (text.isEmpty()
        || juce::JSON::parse (text, parsed).failed()
        || parsed.getDynamicObject() == nullptr)
    {
        saveBlocked = true;
        return LoadResult::unreadable;
    }

    *this = fromVar (parsed);
    return LoadResult::loaded;
}

bool Library::saveTo (const juce::File& file) const
{
    // The refusal is the point. After a failed read this object is empty because the read
    // failed, not because the library is empty, and writing it out is how a disk hiccup turns
    // into deleted curation.
    if (saveBlocked)
    {
        saveFailure = SaveFailure::unreadableSource;
        return false;
    }

    // An export that wrote a version left on disk would write it empty, and nothing would say so.
    for (const auto& record : records)
        for (const auto& version : record.versions)
            if (! version.stateLoaded)
            {
                saveFailure = SaveFailure::statesNotLoaded;
                return false;
            }

    // Compact, with floats to seven places: a float carries no more than that, and the old
    // pretty-printed form spent a third of the file on indentation and half of every measured
    // record on the fifteen-digit tails of 48 envelope points.
    const auto text = juce::JSON::toString (toVar(), juce::JSON::FormatOptions{}
                                                         .withSpacing (juce::JSON::Spacing::none)
                                                         .withMaxDecimalPlaces (7));
    if (! writeTextAtomically (file, text))
    {
        saveFailure = SaveFailure::writeFailed;
        return false;
    }

    saveFailure = SaveFailure::none;
    return true;
}

juce::File quarantineUnreadableLibrary (const juce::File& file)
{
    if (! file.existsAsFile())
        return {};

    const auto stamp = juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S");

    for (int attempt = 0; attempt < 100; ++attempt)
    {
        const auto suffix = attempt == 0 ? juce::String() : "-" + juce::String (attempt + 1);
        const auto parked = file.getSiblingFile (file.getFileName() + ".unreadable-" + stamp + suffix);

        if (parked.exists())
            continue;

        if (file.moveFileTo (parked))
            return parked;

        return {};
    }

    return {};
}

juce::Array<const LibraryRecord*> searchLibrary (const Library& library,
                                                 const juce::String& query,
                                                 const juce::String& type)
{
    const auto q = query.trim().toLowerCase();
    juce::Array<const LibraryRecord*> out;

    for (const auto& record : library.allRecords())
    {
        if (type.isNotEmpty() && record.type != type)
            continue;

        if (q.isNotEmpty())
        {
            const auto matches = record.name.toLowerCase().contains (q)
                              || record.instrument.toLowerCase().contains (q)
                              || record.manufacturer.toLowerCase().contains (q)
                              || record.category.toLowerCase().contains (q)
                              || [&] { for (const auto& tag : record.user.tags)
                                           if (tag.toLowerCase().contains (q)) return true;
                                       return false; }();
            if (! matches)
                continue;
        }

        out.add (&record);
    }

    return out;
}

juce::Array<LibraryVersion> pruneLibraryVersions (juce::Array<LibraryVersion> versions,
                                                  juce::int64 nowMs)
{
    if (versions.size() < 2)
        return versions;

    // Oldest first, so "the newest" is the last and one-a-day keeps the last of each day.
    std::stable_sort (versions.begin(), versions.end(),
                      [] (const LibraryVersion& a, const LibraryVersion& b)
                      { return a.savedAtMs < b.savedAtMs; });

    constexpr juce::int64 day = 24ll * 60 * 60 * 1000;
    const auto recent = nowMs - 30 * day;
    const auto ancient = nowMs - 365 * day;

    juce::Array<LibraryVersion> kept;
    juce::int64 lastKeptDay = std::numeric_limits<juce::int64>::min();

    for (int i = 0; i < versions.size(); ++i)
    {
        const auto& version = versions.getReference (i);
        const auto isNewest = (i == versions.size() - 1);

        // Never dropped, whatever their age: named, newest, and the origin the diff measures
        // everything against.
        if (isNewest || version.origin || version.label.isNotEmpty())
        {
            kept.add (version);
            lastKeptDay = version.savedAtMs / day;
            continue;
        }

        if (version.savedAtMs >= recent)
        {
            kept.add (version);
            lastKeptDay = version.savedAtMs / day;
            continue;
        }

        if (version.savedAtMs < ancient)
            continue;   // older than a year and unnamed

        // One a day. Sorted oldest first, so this keeps the LAST save of each day — the one you
        // finished on rather than the one you started with.
        const auto thisDay = version.savedAtMs / day;
        const auto nextIsSameDay = i + 1 < versions.size()
                                     && versions.getReference (i + 1).savedAtMs / day == thisDay;
        if (nextIsSameDay)
            continue;

        if (thisDay != lastKeptDay)
        {
            kept.add (version);
            lastKeptDay = thisDay;
        }
    }

    return kept;
}

float sonicDistance (const SonicProfile& a, const SonicProfile& b, bool includeDynamics)
{
    // Nothing to compare is not "identical", and saying so is what keeps a half-probed library
    // from claiming matches it cannot support.
    if (! a.measured || ! b.measured)
        return 1.0f;

    // Weighted, because the axes are not equally telling. Brightness and attack are most of what
    // somebody means by "like this one"; how loud it happened to be is not.
    const std::pair<float, float> axes[] {
        { a.brightness - b.brightness, 1.00f },
        { a.attack     - b.attack,     0.85f },
        { a.tail       - b.tail,       0.55f },
        { a.width      - b.width,      0.40f },
        { a.noisiness  - b.noisiness,  0.45f },
        { a.dynamics   - b.dynamics,   includeDynamics ? 0.25f : 0.0f },
    };

    float sum = 0.0f, weights = 0.0f;
    for (const auto& [delta, weight] : axes)
    {
        sum += weight * delta * delta;
        weights += weight;
    }

    return juce::jlimit (0.0f, 1.0f, std::sqrt (sum / weights));
}

juce::Array<SonicAxisDelta> sonicDifferences (const SonicProfile& a, const SonicProfile& b, bool includeDynamics)
{
    juce::Array<SonicAxisDelta> out;
    out.add ({ "brightness", b.brightness - a.brightness });
    out.add ({ "attack",     b.attack     - a.attack });
    out.add ({ "tail",       b.tail       - a.tail });
    out.add ({ "width",      b.width      - a.width });
    out.add ({ "noisiness",  b.noisiness  - a.noisiness });
    if (includeDynamics) out.add ({ "dynamics",   b.dynamics   - a.dynamics });

    std::stable_sort (out.begin(), out.end(),
                      [] (const SonicAxisDelta& x, const SonicAxisDelta& y)
                      { return std::abs (x.delta) < std::abs (y.delta); });
    return out;
}

SonicProfile habitualProfile (const Library& library, int minimumRecords)
{
    SonicProfile centre;

    double weight = 0.0;
    int contributors = 0;
    double brightness = 0, attack = 0, tail = 0, width = 0, noisiness = 0, dynamics = 0;
    double centroidHz = 0, attackSeconds = 0, tailSeconds = 0, peak = 0, cost = 0;

    for (const auto& record : library.allRecords())
    {
        // Hidden records are folded duplicates of something still here, so counting them would
        // weigh one sound twice. A silent measurement is a measurement of nothing and says
        // nothing about taste.
        if (record.hidden || record.loadCount <= 0 || ! record.sonic.measured || record.sonic.silent)
            continue;

        // Weighted by how often it was reached for: a pad loaded fifty times says more about a
        // habit than one loaded once, and an unweighted mean would let a single curious click
        // count as much as a year of playing.
        const auto w = (double) record.loadCount;
        weight += w;
        ++contributors;

        brightness    += w * record.sonic.brightness;
        centroidHz    += w * record.sonic.centroidHz;
        attack        += w * record.sonic.attack;
        attackSeconds += w * record.sonic.attackSeconds;
        tail          += w * record.sonic.tail;
        tailSeconds   += w * record.sonic.tailSeconds;
        width         += w * record.sonic.width;
        noisiness     += w * record.sonic.noisiness;
        dynamics      += w * record.sonic.dynamics;
        peak          += w * record.sonic.peak;
        cost          += w * record.sonic.cost;
    }

    // DISTINCT RECORDS, not total loads. One pad opened fifty times is one data point about
    // taste repeated, and letting it clear the bar on its own would build a recommendation out
    // of a single sound — confident nonsense, which is the one result that stops anybody
    // trusting this again.
    if (contributors < juce::jmax (1, minimumRecords) || weight <= 0.0)
        return centre;   // unmeasured: "not enough to go on", which the caller must respect

    centre.measured = true;
    centre.brightness    = (float) (brightness / weight);
    centre.centroidHz    = (float) (centroidHz / weight);
    centre.attack        = (float) (attack / weight);
    centre.attackSeconds = (float) (attackSeconds / weight);
    centre.tail          = (float) (tail / weight);
    centre.tailSeconds   = (float) (tailSeconds / weight);
    centre.width         = (float) (width / weight);
    centre.noisiness     = (float) (noisiness / weight);
    centre.dynamics      = (float) (dynamics / weight);
    centre.peak          = (float) (peak / weight);
    centre.cost          = (float) (cost / weight);
    return centre;
}

juce::Array<SoundMatch> unplayedLikeHabits (const Library& library, int count,
                                            const LibraryAvailability& isAvailable,
                                            int minimumRecords)
{
    juce::Array<SoundMatch> matches;
    const auto centre = habitualProfile (library, minimumRecords);
    if (! centre.measured || count <= 0)
        return matches;

    for (const auto& record : library.allRecords())
    {
        // Never opened is the whole question. A record that has been loaded once is not a
        // discovery, and a folded duplicate is a sound you already have under another name.
        if (record.loadCount > 0 || record.hidden)
            continue;
        if (! record.sonic.measured || record.sonic.silent)
            continue;

        const auto available = isAvailable ? isAvailable (record) : ! record.missing;
        if (! available)
            continue;

        matches.add ({ &record, sonicDistance (centre, record.sonic) });
    }

    std::stable_sort (matches.begin(), matches.end(),
                      [] (const SoundMatch& x, const SoundMatch& y)
                      { return x.distance < y.distance; });

    if (matches.size() > count)
        matches.removeRange (count, matches.size() - count);
    return matches;
}

juce::Array<SoundMatch> nearestSounds (const Library& library, const SonicProfile& to, int count,
                                       const LibraryAvailability& isAvailable,
                                       const juce::String& excludeRecordId, bool includeDynamics)
{
    juce::Array<SoundMatch> matches;
    if (! to.measured || count <= 0)
        return matches;

    for (const auto& record : library.allRecords())
    {
        if (record.recordId == excludeRecordId || ! record.sonic.measured || record.sonic.silent)
            continue;

        // Offering something that cannot be loaded is worse than offering nothing: the whole
        // point of a substitute is that you can play it now.
        const auto available = isAvailable ? isAvailable (record) : ! record.missing;
        if (! available)
            continue;

        matches.add ({ &record, sonicDistance (to, record.sonic, includeDynamics) });
    }

    std::stable_sort (matches.begin(), matches.end(),
                      [] (const SoundMatch& x, const SoundMatch& y)
                      { return x.distance < y.distance; });

    if (matches.size() > count)
        matches.removeRange (count, matches.size() - count);
    return matches;
}

bool LibraryFacetSelection::admits (const juce::StringArray& values) const
{
    for (const auto& value : values)
        if (exclude.contains (value, true))
            return false;

    if (include.isEmpty())
        return true;

    for (const auto& value : values)
        if (include.contains (value, true))
            return true;

    return false;
}

LibraryRecord::UserMetadata mergedDuplicateMetadata (const Library& library,
                                                     const LibraryDuplicateSet& set)
{
    LibraryRecord::UserMetadata merged;
    const auto* key = library.find (set.keyRecordId);
    if (key != nullptr)
        merged = key->user;

    juce::StringArray noteParts;
    if (key != nullptr && key->user.notes.isNotEmpty())
        noteParts.add (key->user.notes);

    for (const auto& id : set.recordIds)
    {
        if (id == set.keyRecordId)
            continue;
        const auto* other = library.find (id);
        if (other == nullptr)
            continue;

        merged.favourite = merged.favourite || other->user.favourite;
        merged.rating = juce::jmax (merged.rating, other->user.rating);

        for (const auto& tag : other->user.tags)
            merged.tags.addIfNotAlreadyThere (tag);
        for (const auto& collection : other->user.collections)
            merged.collections.addIfNotAlreadyThere (collection);

        // A note is a sentence somebody wrote. Merging them without saying which sound each came
        // from turns two useful notes into one confusing one, so the source is named.
        if (other->user.notes.isNotEmpty())
            noteParts.add (other->name + ": " + other->user.notes);
    }

    merged.notes = noteParts.joinIntoString ("\n");
    return merged;
}

RecordFamily recordFamily (const Library& library, const juce::String& recordId,
                           int maxNodes, int maxDepth)
{
    RecordFamily family;
    const auto* start = library.find (recordId);
    if (start == nullptr)
        return family;

    maxNodes = juce::jmax (1, maxNodes);
    maxDepth = juce::jmax (0, maxDepth);

    // Climb. `seen` is what makes a malformed file a truncated answer instead of a hang.
    juce::StringArray seen { start->recordId };
    const LibraryRecord* root = start;
    for (int step = 0; step < maxDepth; ++step)
    {
        if (root->branchedFromRecordId.isEmpty())
            break;
        const auto* parent = library.find (root->branchedFromRecordId);
        if (parent == nullptr)
            break;                       // a parent that is gone: this is the root we can name
        if (seen.contains (parent->recordId))
        {
            family.truncated = true;     // a cycle, which only a hand-edited file can produce
            break;
        }
        seen.add (parent->recordId);
        root = parent;
    }
    // The climb running out of steps is truncation too, and saying so is the whole point of the
    // flag: a family that still has ancestors above the one shown must not read as complete.
    if (root->branchedFromRecordId.isNotEmpty()
        && library.find (root->branchedFromRecordId) != nullptr
        && ! seen.contains (root->branchedFromRecordId))
        family.truncated = true;
    family.rootRecordId = root->recordId;

    // One pass to index children by parent, rather than rescanning the library per node.
    std::map<juce::String, juce::Array<const LibraryRecord*>> childrenOf;
    for (const auto& record : library.allRecords())
        if (record.branchedFromRecordId.isNotEmpty())
            childrenOf[record.branchedFromRecordId].add (&record);

    // Descend breadth-first so a parent always precedes its children in `nodes`.
    struct Pending { const LibraryRecord* record; juce::String parentId; int depth; };
    std::deque<Pending> queue { { root, {}, 0 } };
    juce::StringArray placed;

    while (! queue.empty())
    {
        const auto pending = queue.front();
        queue.pop_front();

        if (placed.contains (pending.record->recordId))
        {
            family.truncated = true;     // reachable twice: malformed, and reported as such
            continue;
        }
        if (family.nodes.size() >= maxNodes)
        {
            family.truncated = true;
            break;
        }

        placed.add (pending.record->recordId);
        family.nodes.add ({ pending.record->recordId, pending.record->name,
                            pending.parentId, pending.depth });

        if (pending.depth >= maxDepth)
        {
            if (childrenOf.count (pending.record->recordId) != 0)
                family.truncated = true;
            continue;
        }

        const auto found = childrenOf.find (pending.record->recordId);
        if (found == childrenOf.end())
            continue;
        for (const auto* child : found->second)
            queue.push_back ({ child, pending.record->recordId, pending.depth + 1 });
    }

    return family;
}

bool recordAddedWithin (const LibraryRecord& record, int withinDays, juce::int64 nowMs)
{
    if (withinDays <= 0)
        return true;                       // the filter is off
    if (record.addedAtMs <= 0)
        return false;                      // never counted: not new, not a guess

    const auto window = (juce::int64) withinDays * 24LL * 60LL * 60LL * 1000LL;
    const auto age = nowMs - record.addedAtMs;
    return age <= window;                  // a negative age is a future stamp, and still recent
}

namespace
{

/** The record's values for one facet. A record has exactly one category, instrument,
    manufacturer, source type and record type, and any number of tags — so the facet test is
    written once against an array and the single-valued facets pass an array of one. */
juce::StringArray facetValues (const LibraryRecord& record, const juce::String& facet)
{
    juce::StringArray values;
    if (facet == "tags")               values = record.user.tags;
    else if (facet == "categories")    values.add (record.category);
    else if (facet == "instruments")   values.add (record.instrument);
    else if (facet == "manufacturers") values.add (record.manufacturer);
    else if (facet == "sources")       values.add (record.sourceType);
    else if (facet == "types")         values.add (record.type);

    values.removeEmptyStrings();
    values.removeDuplicates (true);
    return values;
}

bool matchesText (const LibraryRecord& record, const juce::String& lowered)
{
    if (lowered.isEmpty())
        return true;

    if (record.name.toLowerCase().contains (lowered)
        || record.instrument.toLowerCase().contains (lowered)
        || record.manufacturer.toLowerCase().contains (lowered)
        || record.category.toLowerCase().contains (lowered))
        return true;

    for (const auto& tag : record.user.tags)
        if (tag.toLowerCase().contains (lowered))
            return true;

    return false;
}

/** One record against one query. */
bool matchesQuery (const LibraryRecord& record, const LibraryQuery& query,
                   const juce::String& lowered, const LibraryAvailability& isAvailable)
{
    if (record.hidden && ! query.includeHidden)
        return false;

    if (query.neverLoadedOnly && record.loadCount > 0)
        return false;

    if (query.type.isNotEmpty() && record.type != query.type)
        return false;

    if (query.favouritesOnly && ! record.user.favourite)
        return false;

    if (query.minRating > 0 && record.user.rating < query.minRating)
        return false;

    if (query.collection.isNotEmpty() && ! record.user.collections.contains (query.collection, true))
        return false;

    // Read the clock here rather than threading it through every caller: the RULE is pure and
    // tested (recordAddedWithin), and this is the one place that has to say what "now" is.
    if (query.addedWithinDays > 0
        && ! recordAddedWithin (record, query.addedWithinDays, juce::Time::currentTimeMillis()))
        return false;

    if (query.availableOnly)
    {
        const auto available = isAvailable ? isAvailable (record) : ! record.missing;
        if (! available)
            return false;
    }

    // The measured half. An active range refuses anything the auditioner has not reached, because
    // an unknown brightness is not a dark one.
    if (query.measuredOnly && ! record.sonic.measured)
        return false;

    const std::pair<const LibraryRange*, float> ranges[] {
        { &query.brightness, record.sonic.brightness },
        { &query.attack,     record.sonic.attack },
        { &query.tail,       record.sonic.tail },
        { &query.width,      record.sonic.width },
        { &query.cost,       record.sonic.cost },
    };

    for (const auto& [range, value] : ranges)
        if (range->active && ! (record.sonic.measured && range->admits (value)))
            return false;

    const std::pair<const char*, const LibraryFacetSelection*> facets[] {
        { "categories",    &query.categories },
        { "tags",          &query.tags },
        { "instruments",   &query.instruments },
        { "manufacturers", &query.manufacturers },
        { "sources",       &query.sources },
    };

    for (const auto& [name, selection] : facets)
        if (! selection->admits (facetValues (record, name)))
            return false;

    return matchesText (record, lowered);
}

/** The facet's own selection inside a query, so a pass can lift it. The type facet is the odd
    one out — its selection is the query's own `type` field rather than a facet — and returns
    null, which the caller reads as "clear the type instead". */
LibraryFacetSelection* selectionFor (LibraryQuery& query, const juce::String& facet)
{
    if (facet == "categories")    return &query.categories;
    if (facet == "tags")          return &query.tags;
    if (facet == "instruments")   return &query.instruments;
    if (facet == "manufacturers") return &query.manufacturers;
    if (facet == "sources")       return &query.sources;
    return nullptr;
}

void tally (juce::Array<LibraryFacetValue>& into, const Library& library,
            const LibraryQuery& query, const juce::String& lowered,
            const LibraryAvailability& isAvailable, const juce::String& facet,
            const LibraryFacetSelection& selection)
{
    // The base pass lifts this facet's KEEP list and leaves its refusals in force, because
    // clicking an unchosen chip adds it to the OR group and changes nothing else. A count
    // taken this way is exactly what that click would give you.
    auto base = query;
    if (auto* own = selectionFor (base, facet))
        own->include.clear();
    else
        base.type = {};

    std::map<juce::String, int> counts;
    for (const auto& value : selection.include)
        counts[value];

    for (const auto& record : library.allRecords())
        if (matchesQuery (record, base, lowered, isAvailable))
            for (const auto& value : facetValues (record, facet))
                ++counts[value];

    // A refused value counts nothing in that pass, by construction — and zero is not what its
    // chip offers. The click a refused chip offers is "take the refusal off", so its number is
    // what THAT would give you, and it gets a pass of its own. There are only ever a handful.
    for (const auto& refused : selection.exclude)
    {
        auto lifted = base;
        if (auto* own = selectionFor (lifted, facet))
            own->exclude.removeString (refused);

        int count = 0;
        for (const auto& record : library.allRecords())
            if (matchesQuery (record, lifted, lowered, isAvailable)
                && facetValues (record, facet).contains (refused, true))
                ++count;

        counts[refused] = count;
    }

    for (const auto& [value, count] : counts)
        into.add ({ value, count, selection.include.contains (value, true),
                    selection.exclude.contains (value, true) });

    // Most first, then alphabetically, so the list is stable while you type.
    std::stable_sort (into.begin(), into.end(),
                      [] (const LibraryFacetValue& a, const LibraryFacetValue& b)
                      {
                          if (a.count != b.count) return a.count > b.count;
                          return a.value.compareIgnoreCase (b.value) < 0;
                      });
}

juce::var selectionToVar (const LibraryFacetSelection& selection)
{
    auto toArray = [] (const juce::StringArray& values)
    {
        juce::Array<juce::var> out;
        for (const auto& value : values) out.add (value);
        return out;
    };

    auto* o = new juce::DynamicObject();
    o->setProperty ("include", toArray (selection.include));
    o->setProperty ("exclude", toArray (selection.exclude));
    return juce::var (o);
}

LibraryFacetSelection selectionFromVar (const juce::var& stored)
{
    LibraryFacetSelection selection;
    auto read = [&stored] (const char* key, juce::StringArray& into)
    {
        if (const auto* array = stored.getProperty (key, {}).getArray())
            for (const auto& value : *array)
            {
                const auto text = value.toString();
                if (text.isNotEmpty())
                    into.addIfNotAlreadyThere (text);
            }
    };
    read ("include", selection.include);
    read ("exclude", selection.exclude);
    return selection;
}

} // namespace

juce::Array<const LibraryRecord*> searchLibrary (const Library& library, const LibraryQuery& query,
                                                 const LibraryAvailability& isAvailable)
{
    const auto lowered = query.text.trim().toLowerCase();
    juce::Array<const LibraryRecord*> out;

    for (const auto& record : library.allRecords())
        if (matchesQuery (record, query, lowered, isAvailable))
            out.add (&record);

    if (query.sort.isNotEmpty())
        sortLibraryResults (out, query.sort, query.sortDescending);
    return out;
}

void sortLibraryResults (juce::Array<const LibraryRecord*>& results, const juce::String& key,
                         bool descending)
{
    // A number per record, or nothing when the record has no value for the key. Text keys
    // compare separately below.
    const auto number = [&key] (const LibraryRecord& r) -> std::optional<double>
    {
        if (key == "rating")     return r.user.rating > 0 ? std::optional<double> (r.user.rating) : std::nullopt;
        if (key == "recent")     return r.lastLoadedAtMs > 0 ? std::optional<double> ((double) r.lastLoadedAtMs) : std::nullopt;
        if (key == "loads")      return r.loadCount > 0 ? std::optional<double> (r.loadCount) : std::nullopt;
        if (key == "added")      return r.addedAtMs > 0 ? std::optional<double> ((double) r.addedAtMs) : std::nullopt;
        if (! r.sonic.measured)  return std::nullopt;
        if (key == "brightness") return r.sonic.brightness;
        if (key == "attack")     return r.sonic.attack;
        if (key == "tail")       return r.sonic.tail;
        if (key == "width")      return r.sonic.width;
        return std::nullopt;
    };
    const auto text = [&key] (const LibraryRecord& r) -> const juce::String&
    {
        if (key == "instrument") return r.instrument;
        if (key == "category")   return r.category;
        return r.name;
    };
    const bool textual = key == "name" || key == "instrument" || key == "category";
    if (! textual && key != "rating" && key != "recent" && key != "loads" && key != "added"
        && key != "brightness" && key != "attack" && key != "tail" && key != "width")
        return;   // an unknown key keeps library order rather than guessing

    std::stable_sort (results.begin(), results.end(),
                      [&] (const LibraryRecord* a, const LibraryRecord* b)
                      {
                          if (textual)
                          {
                              const auto& ta = text (*a);
                              const auto& tb = text (*b);
                              // An empty category or instrument is an unknown too: last.
                              if (ta.isEmpty() != tb.isEmpty()) return tb.isEmpty();
                              const auto c = ta.compareNatural (tb);
                              if (c != 0) return descending ? c > 0 : c < 0;
                              return a->name.compareNatural (b->name) < 0;
                          }
                          const auto na = number (*a), nb = number (*b);
                          if (na.has_value() != nb.has_value()) return na.has_value();
                          if (na.has_value() && *na != *nb) return descending ? *na > *nb : *na < *nb;
                          return a->name.compareNatural (b->name) < 0;
                      });
}

LibraryFacets libraryFacets (const Library& library, const LibraryQuery& query,
                             const LibraryAvailability& isAvailable)
{
    const auto lowered = query.text.trim().toLowerCase();
    LibraryFacets facets;

    // The type facet's selection is the query's own `type` field; tally() knows to lift that
    // one rather than a facet, so it only needs telling what is currently chosen.
    LibraryFacetSelection typeSelection;
    if (query.type.isNotEmpty())
        typeSelection.include.add (query.type);
    tally (facets.types, library, query, lowered, isAvailable, "types", typeSelection);

    tally (facets.categories,    library, query, lowered, isAvailable, "categories",    query.categories);
    tally (facets.tags,          library, query, lowered, isAvailable, "tags",          query.tags);
    tally (facets.instruments,   library, query, lowered, isAvailable, "instruments",   query.instruments);
    tally (facets.manufacturers, library, query, lowered, isAvailable, "manufacturers", query.manufacturers);
    tally (facets.sources,       library, query, lowered, isAvailable, "sources",       query.sources);
    return facets;
}

juce::var libraryQueryToVar (const LibraryQuery& query)
{
    auto* facets = new juce::DynamicObject();
    facets->setProperty ("categories",    selectionToVar (query.categories));
    facets->setProperty ("tags",          selectionToVar (query.tags));
    facets->setProperty ("instruments",   selectionToVar (query.instruments));
    facets->setProperty ("manufacturers", selectionToVar (query.manufacturers));
    facets->setProperty ("sources",       selectionToVar (query.sources));

    auto* o = new juce::DynamicObject();
    o->setProperty ("text",           query.text);
    o->setProperty ("type",           query.type);
    o->setProperty ("collection",     query.collection);
    o->setProperty ("favouritesOnly", query.favouritesOnly);
    o->setProperty ("minRating",      query.minRating);
    o->setProperty ("addedWithinDays", query.addedWithinDays);
    o->setProperty ("includeHidden",  query.includeHidden);
    o->setProperty ("neverLoadedOnly", query.neverLoadedOnly);
    o->setProperty ("availableOnly",  query.availableOnly);
    o->setProperty ("measuredOnly",   query.measuredOnly);
    o->setProperty ("sort",           query.sort);
    o->setProperty ("sortDescending", query.sortDescending);
    o->setProperty ("facets",         juce::var (facets));

    auto* ranges = new juce::DynamicObject();
    const std::pair<const char*, const LibraryRange*> named[] {
        { "brightness", &query.brightness }, { "attack", &query.attack },
        { "tail", &query.tail }, { "width", &query.width }, { "cost", &query.cost },
    };
    for (const auto& [name, range] : named)
    {
        auto* r = new juce::DynamicObject();
        r->setProperty ("min",    range->min);
        r->setProperty ("max",    range->max);
        r->setProperty ("active", range->active);
        ranges->setProperty (name, juce::var (r));
    }
    o->setProperty ("ranges", juce::var (ranges));
    return juce::var (o);
}

LibraryQuery libraryQueryFromVar (const juce::var& stored)
{
    LibraryQuery query;

    // `query` is what the command surface has always called the text box, and the WebView still
    // sends it; `text` is what this structure calls it. Reading both means the older payload and
    // a saved collection are the same shape to everything downstream.
    query.text = stored.getProperty ("text", stored.getProperty ("query", {})).toString();
    query.type = stored.getProperty ("type", {}).toString();
    query.collection = stored.getProperty ("collection", {}).toString();
    query.favouritesOnly = (bool) stored.getProperty ("favouritesOnly", false);
    query.minRating = juce::jlimit (0, 5, (int) stored.getProperty ("minRating", 0));
    // Capped at a year: beyond that "recently" has stopped meaning anything and the filter is
    // just a slower way of showing everything.
    query.addedWithinDays = juce::jlimit (0, 365, (int) stored.getProperty ("addedWithinDays", 0));
    query.includeHidden = (bool) stored.getProperty ("includeHidden", false);
    query.neverLoadedOnly = (bool) stored.getProperty ("neverLoadedOnly", false);
    query.availableOnly = (bool) stored.getProperty ("availableOnly", false);
    query.measuredOnly = (bool) stored.getProperty ("measuredOnly", false);
    query.sort = stored.getProperty ("sort", {}).toString();
    query.sortDescending = (bool) stored.getProperty ("sortDescending", false);

    const auto ranges = stored.getProperty ("ranges", {});
    const std::pair<const char*, LibraryRange*> named[] {
        { "brightness", &query.brightness }, { "attack", &query.attack },
        { "tail", &query.tail }, { "width", &query.width }, { "cost", &query.cost },
    };
    for (const auto& [name, range] : named)
    {
        const auto stored2 = ranges.getProperty (name, {});
        range->min = juce::jlimit (0.0f, 1.0f, (float) (double) stored2.getProperty ("min", 0.0));
        range->max = juce::jlimit (0.0f, 1.0f, (float) (double) stored2.getProperty ("max", 1.0));
        range->active = (bool) stored2.getProperty ("active", false);
        if (range->min > range->max)
            std::swap (range->min, range->max);
    }

    const auto facets = stored.getProperty ("facets", {});
    query.categories    = selectionFromVar (facets.getProperty ("categories", {}));
    query.tags          = selectionFromVar (facets.getProperty ("tags", {}));
    query.instruments   = selectionFromVar (facets.getProperty ("instruments", {}));
    query.manufacturers = selectionFromVar (facets.getProperty ("manufacturers", {}));
    query.sources       = selectionFromVar (facets.getProperty ("sources", {}));
    return query;
}

juce::Array<LibraryDuplicateSet> libraryDuplicates (const Library& library, float tolerance)
{
    const auto& records = library.allRecords();
    juce::Array<LibraryDuplicateSet> sets;
    juce::StringArray claimed;

    // Whichever member carries user metadata is the one to keep, because folding must never be
    // the thing that loses somebody's rating. A tie goes to the first, which is library order.
    const auto weight = [] (const LibraryRecord& r)
    {
        return (r.user.favourite ? 4 : 0) + (r.user.rating > 0 ? 3 : 0)
             + (r.user.notes.isNotEmpty() ? 2 : 0) + (r.user.tags.isEmpty() ? 0 : 2)
             + (r.user.collections.isEmpty() ? 0 : 1) + (r.factory ? 0 : 1);
    };

    for (int i = 0; i < records.size(); ++i)
    {
        const auto& a = records.getReference (i);
        // A folded member is not a duplicate any more — it is the fold. Counting it would leave
        // the set on screen after somebody tidied it, which is the one outcome that would make
        // folding feel broken.
        if (a.hidden || claimed.contains (a.recordId))
            continue;

        LibraryDuplicateSet set;
        set.recordIds.add (a.recordId);
        bool anyByFingerprint = false;

        for (int j = i + 1; j < records.size(); ++j)
        {
            const auto& b = records.getReference (j);
            if (b.hidden || claimed.contains (b.recordId))
                continue;

            const auto sameBytes = a.fingerprint.isNotEmpty() && a.fingerprint == b.fingerprint;

            // Forty plug-ins each shipping an "Init" is forty different sounds with one name, so
            // a measured match has to agree about the plug-in as well as about the sound.
            const auto sameSound = ! sameBytes
                                    && a.name.equalsIgnoreCase (b.name)
                                    && a.targetCeId.isNotEmpty() && a.targetCeId == b.targetCeId
                                    && a.sonic.measured && b.sonic.measured
                                    && sonicDistance (a.sonic, b.sonic) <= tolerance;

            if (! sameBytes && ! sameSound)
                continue;

            anyByFingerprint = anyByFingerprint || sameBytes;
            set.recordIds.add (b.recordId);
            claimed.add (b.recordId);
        }

        if (set.recordIds.size() < 2)
            continue;

        claimed.add (a.recordId);
        set.identical = anyByFingerprint;

        int best = -1;
        for (const auto& id : set.recordIds)
            if (const auto* record = library.find (id); record != nullptr)
                if (const auto w = weight (*record); w > best)
                {
                    best = w;
                    set.keyRecordId = id;
                }

        sets.add (std::move (set));
    }

    return sets;
}

VstPresetHeader parseVstPresetHeader (const void* data, size_t size)
{
    VstPresetHeader header;
    if (data == nullptr || size < 48)
        return header;

    const auto* bytes = static_cast<const char*> (data);
    if (std::memcmp (bytes, "VST3", 4) != 0)
        return header;

    juce::String classId;
    for (int i = 0; i < 32; ++i)
    {
        const auto c = bytes[8 + i];
        const auto isHex = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f');
        if (! isHex)
            return header;
        classId << juce::String::charToString ((juce::juce_wchar) (c >= 'a' ? c - 32 : c));
    }

    header.classIdHex = classId;
    header.valid = true;
    return header;
}

// -- why a sound could not be heard --------------------------------------------------------------

RefusalCause refusalCause (const juce::String& refusal)
{
    const auto text = refusal.trim();
    if (text.isEmpty())
        return RefusalCause::other;

    // Whole sentences first, then the three that append ": <name>" and must match on their stem.
    // Order matters only in that a stem must not be a prefix of another entry's stem; none is.
    struct Entry { const char* stem; RefusalCause cause; };
    static constexpr Entry table[]
    {
        { "The plug-in crashed while playing this sound.",        RefusalCause::crashed },
        { "The plug-in stopped responding while playing this sound.", RefusalCause::crashed },
        { "That saved state could not be read back.",             RefusalCause::unreadable },
        { "The captured state for",                               RefusalCause::unreadable },
        { "The vendor preset could not be read:",                 RefusalCause::unreadable },
        { "The plug-in refused this preset:",                     RefusalCause::mismatch },
        { "The plug-in no longer has this program:",              RefusalCause::mismatch },
        { "Vendor preset loading is not available in this build.", RefusalCause::unsupported },
    };

    for (const auto& entry : table)
        if (text.startsWith (entry.stem))
            return entry.cause;

    return RefusalCause::other;
}

juce::String refusalCauseId (RefusalCause cause)
{
    switch (cause)
    {
        case RefusalCause::crashed:     return "crashed";
        case RefusalCause::unreadable:  return "unreadable";
        case RefusalCause::mismatch:    return "mismatch";
        case RefusalCause::unsupported: return "unsupported";
        case RefusalCause::other:       break;
    }
    return "other";
}

} // namespace conspire::host
