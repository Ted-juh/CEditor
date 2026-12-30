#include "Library.h"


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

namespace
{

/** Case-insensitive membership (ASCII letters), as the old string list's contains (s, true). */
bool containsIgnoringCase (const StringList& list, std::string_view value)
{
    return txt::indexOfIgnoreCase (list, value) >= 0;
}

/** The first of each value, comparing case-insensitively. */
void removeDuplicatesIgnoringCase (StringList& list)
{
    StringList out;
    for (auto& s : list)
        if (! containsIgnoringCase (out, s))
            out.push_back (std::move (s));
    list = std::move (out);
}

/** Natural order: case-insensitive, and a run of digits compares as the number it spells, so
    "Pad 2" comes before "Pad 10". Ours (ported: the old string's compareNatural). */
int compareNatural (std::string_view a, std::string_view b)
{
    std::size_t i = 0, j = 0;
    while (i < a.size() && j < b.size())
    {
        const auto ca = a[i], cb = b[j];
        if (txt::isDigit ((unsigned char) ca) && txt::isDigit ((unsigned char) cb))
        {
            auto si = i, sj = j;
            while (si < a.size() && a[si] == '0') ++si;
            while (sj < b.size() && b[sj] == '0') ++sj;
            auto ei = si, ej = sj;
            while (ei < a.size() && txt::isDigit ((unsigned char) a[ei])) ++ei;
            while (ej < b.size() && txt::isDigit ((unsigned char) b[ej])) ++ej;
            if (ei - si != ej - sj) return ei - si < ej - sj ? -1 : 1;
            for (std::size_t k = 0; k < ei - si; ++k)
                if (a[si + k] != b[sj + k]) return a[si + k] < b[sj + k] ? -1 : 1;
            i = ei;
            j = ej;
            continue;
        }
        const auto la = txt::lowerAscii (ca), lb = txt::lowerAscii (cb);
        if (la != lb) return (unsigned char) la < (unsigned char) lb ? -1 : 1;
        ++i;
        ++j;
    }
    if (i < a.size()) return 1;
    if (j < b.size()) return -1;
    return 0;
}

/** Every decimal number held to seven places, for the compact JSON form (saveTo). */
cv::Value roundedToSevenPlaces (cv::Value v)
{
    if (v.isDouble())
    {
        const auto d = v.asDouble();
        return std::isfinite (d) ? cv::Value (std::round (d * 1.0e7) / 1.0e7) : v;
    }
    if (auto* a = arrayOf (v))
        for (auto& item : *a) item = roundedToSevenPlaces (std::move (item));
    if (auto* o = objectOf (v))
        for (auto& member : *o) member.second = roundedToSevenPlaces (std::move (member.second));
    return v;
}

} // namespace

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

const LibraryRecord* Library::find (const std::string& recordId) const
{
    for (const auto& record : records)
        if (record.recordId == recordId)
            return &record;
    return nullptr;
}

LibraryRecord* Library::edit (const std::string& recordId, std::uint32_t fields)
{
    for (auto& record : records)
        if (record.recordId == recordId)
        {
            noteChanged (recordId, fields);
            return &record;
        }
    return nullptr;
}

void Library::noteChanged (const std::string& recordId, std::uint32_t fields)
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
    std::set<std::string> present;
    for (const auto& record : records)
        present.insert (record.recordId);
    for (auto it = changes.records.begin(); it != changes.records.end();)
        it = present.count (it->first) == 0 ? changes.records.erase (it) : std::next (it);
    for (auto it = changes.usage.begin(); it != changes.usage.end();)
        it = present.count (it->first) == 0 ? changes.usage.erase (it) : std::next (it);
}

std::string Library::addCapturedRecord (LibraryRecord record)
{
    record.recordId = cb::uuid();
    record.factory = false;
    record.missing = false;
    if (record.addedAtMs <= 0)
        record.addedAtMs = cb::nowMs();
    const auto id = record.recordId;
    records.push_back (std::move (record));
    changes.records[id] = LibraryChanges::created;
    return id;
}

bool Library::adoptRecord (LibraryRecord record)
{
    if (record.recordId.empty() || find (record.recordId) != nullptr)
        return false;
    if (record.addedAtMs <= 0)
        record.addedAtMs = cb::nowMs();
    const auto id = record.recordId;
    records.push_back (std::move (record));
    // The same id may have been removed since the last sync. Its removal must not outlive this:
    // the store writes records first and removals after, so it would delete the row again.
    // A removal that was waiting also says the store has this record's row. Then this is every
    // field of that row changed and not a new row: marked created, a record taken out again
    // before the next write was "never written" (removeRecord), no removal was noted, and the
    // row came back at the next read.
    const bool rowInStore = changes.removedRecords.erase (id) != 0;
    changes.records[id] = rowInStore ? LibraryChanges::everything : LibraryChanges::created;
    return true;
}

bool Library::removeRecord (const std::string& recordIdToRemove)
{
    // Copied, because callers pass `record->recordId` — a reference into the element this is
    // about to destroy — and the journal needs the id after it is gone.
    const auto recordId = recordIdToRemove;
    for (int i = 0; i < (int) records.size(); ++i)
        if (records[i].recordId == recordId)
        {
            records.erase (records.begin() + i);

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

std::string Library::putSmartCollection (SmartCollection collection)
{
    if (collection.collectionId.empty())
        collection.collectionId = cb::uuid();

    const auto id = collection.collectionId;
    changes.smartCollections.insert (id);
    changes.removedSmartCollections.erase (id);

    for (auto& existing : smartCollections)
        if (existing.collectionId == id)
        {
            existing = std::move (collection);
            return id;
        }

    smartCollections.push_back (std::move (collection));
    return id;
}

bool Library::removeSmartCollection (const std::string& collectionIdToRemove)
{
    const auto collectionId = collectionIdToRemove;   // see removeRecord
    for (int i = 0; i < (int) smartCollections.size(); ++i)
        if (smartCollections[i].collectionId == collectionId)
        {
            smartCollections.erase (smartCollections.begin() + i);
            changes.smartCollections.erase (collectionId);
            changes.removedSmartCollections.insert (collectionId);
            return true;
        }
    return false;
}

void Library::mergeVendorScan (const std::string& sourceType, std::vector<LibraryRecord> scanned,
                               const std::string& locatorScope)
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
    std::vector<LibraryRecord*> existing;
    for (auto& record : records)
        if (record.sourceType == sourceType
            && (locatorScope.empty() || txt::startsWith (record.sourceLocator, locatorScope)))
            existing.push_back (&record);

    std::vector<bool> matched (existing.size(), false);

    const auto claim = [&] (LibraryRecord& incoming, auto predicate) -> bool
    {
        for (int i = 0; i < (int) existing.size(); ++i)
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
            matched[(size_t) i] = true;

            // Journal only what the rescan actually moved. A scan of an unchanged folder finds
            // twelve thousand records exactly as they were, and writing them all back would be
            // twelve thousand row updates that every other open CONspire then reads again.
            std::uint32_t moved = 0;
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
    std::vector<LibraryRecord*> pending;
    for (auto& incoming : scanned)
        if (! claim (incoming, [&] (const LibraryRecord& r) { return r.fingerprint == incoming.fingerprint
                                                                  && ! r.sourceLocator.empty()
                                                                  && r.sourceLocator == incoming.sourceLocator; }))
            pending.push_back (&incoming);

    std::vector<LibraryRecord> fresh;
    for (auto* incomingPtr : pending)
    {
        auto& incoming = *incomingPtr;
        if (claim (incoming, [&] (const LibraryRecord& r) { return r.fingerprint == incoming.fingerprint
                                                                 && ! r.missing; }))
            continue;
        if (claim (incoming, [&] (const LibraryRecord& r) { return r.fingerprint == incoming.fingerprint; }))
            continue;
        if (claim (incoming, [&] (const LibraryRecord& r) { return ! r.sourceLocator.empty()
                                                                && r.sourceLocator == incoming.sourceLocator; }))
            continue;

        incoming.recordId = cb::uuid();
        incoming.missing = false;
        fresh.push_back (std::move (incoming));
    }

    // Unclaimed vendor records lost their source: marked, kept, repairable — favourites and
    // notes are the user's, not the rescan's (baseline §18.6.5).
    for (int i = 0; i < (int) existing.size(); ++i)
        if (! matched[i] && ! existing[i]->missing)
        {
            existing[i]->missing = true;
            noteChanged (existing[i]->recordId, LibraryChanges::missing);
        }

    // `fresh` is what survived all three identity passes unclaimed, which the comment at the
    // top of this function calls genuinely new — so this is the one moment a scanned preset
    // has ever been new, and the only place to say when.
    const auto arrivedAtMs = cb::nowMs();
    for (auto& record : fresh)
    {
        record.addedAtMs = arrivedAtMs;
        changes.records[record.recordId] = LibraryChanges::created;
        records.push_back (std::move (record));
    }
}

bool Library::setUserMetadata (const std::string& recordId, const LibraryRecord::UserMetadata& user)
{
    // Field by field, because the caller hands over the whole block even when one star moved,
    // and the store must write the star alone: another process may be editing the notes.
    if (auto* record = edit (recordId, 0))
    {
        std::uint32_t moved = 0;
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

bool Library::noteRecordUsed (const std::string& recordId, bool audition, std::int64_t nowMs)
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

bool Library::setRecordHidden (const std::string& recordId, bool hidden)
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

cv::Value capturedPartsToVar (const std::vector<CapturedPart>& parts)
{
    cv::Array partVars;
    for (const auto& part : parts)
    {
        cv::Object pv;
        pv.set ("partId",     part.partId);
        pv.set ("pluginCeId", part.pluginCeId);
        pv.set ("pluginName", part.pluginName);
        pv.set ("presetName", part.presetName);
        if (part.sonic.measured)
        {
            cv::Object m;
            m.set ("brightness", part.sonic.brightness);
            m.set ("attack",     part.sonic.attack);
            m.set ("tail",       part.sonic.tail);
            m.set ("width",      part.sonic.width);
            m.set ("noisiness",  part.sonic.noisiness);
            m.set ("dynamics",   part.sonic.dynamics);
            pv.set ("sonic", cv::Value (std::move (m)));
        }
        partVars.push_back (cv::Value (std::move (pv)));
    }
    return partVars;
}

std::vector<CapturedPart> capturedPartsFromVar (const cv::Value& stored)
{
    std::vector<CapturedPart> parts;
    if (const auto* storedParts = arrayOf (stored))
        for (const auto& pv : *storedParts)
        {
            CapturedPart part;
            part.partId     = textOf (prop (pv, "partId"));
            part.pluginCeId = textOf (prop (pv, "pluginCeId"));
            part.pluginName = textOf (prop (pv, "pluginName"));
            part.presetName = textOf (prop (pv, "presetName"));
            if (const auto m = prop (pv, "sonic"); m.isObject())
            {
                part.sonic.measured   = true;
                part.sonic.brightness = (float) doubleOf (prop (m, "brightness"));
                part.sonic.attack     = (float) doubleOf (prop (m, "attack"));
                part.sonic.tail       = (float) doubleOf (prop (m, "tail"));
                part.sonic.width      = (float) doubleOf (prop (m, "width"));
                part.sonic.noisiness  = (float) doubleOf (prop (m, "noisiness"));
                part.sonic.dynamics   = (float) doubleOf (prop (m, "dynamics"));
            }
            parts.push_back (std::move (part));
        }
    return parts;
}

cv::Value Library::toVar() const
{
    cv::Array recordVars;
    for (const auto& record : records)
    {
        cv::Object u;
        u.set ("favourite",   record.user.favourite);
        u.set ("rating",      record.user.rating);
        u.set ("notes",       record.user.notes);
        u.set ("tags",        [&] { cv::Array a;
                                             for (const auto& t : record.user.tags) a.push_back (t);
                                             return a; }());
        u.set ("collections", [&] { cv::Array a;
                                             for (const auto& c : record.user.collections) a.push_back (c);
                                             return a; }());

        cv::Object r;
        r.set ("recordId",        record.recordId);
        if (record.addedAtMs > 0)
            r.set ("addedAtMs",   (double) record.addedAtMs);
        if (record.hidden)
            r.set ("hidden",      true);
        // Written only when there is something to write: a library of twelve thousand records
        // that has never been played should not grow three zeroes per row on disk.
        if (record.loadCount > 0)
            r.set ("loadCount",   record.loadCount);
        if (record.lastLoadedAtMs > 0)
            r.set ("lastLoadedAtMs", (double) record.lastLoadedAtMs);
        if (record.auditionCount > 0)
            r.set ("auditionCount", record.auditionCount);
        r.set ("type",            record.type);
        r.set ("sourceType",      record.sourceType);
        r.set ("sourceLocator",   record.sourceLocator);
        r.set ("name",            record.name);
        r.set ("manufacturer",    record.manufacturer);
        r.set ("instrument",      record.instrument);
        r.set ("targetCeId",      record.targetCeId);
        r.set ("category",        record.category);
        r.set ("stateBlob",       record.stateBlobBase64);
        r.set ("rackManifest",    record.rackManifestJson);
        r.set ("classIdHex",      record.classIdHex);
        r.set ("fingerprint",     record.fingerprint);
        r.set ("factory",         record.factory);
        r.set ("missing",         record.missing);
        r.set ("user",            cv::Value (std::move (u)));

        if (record.sonic.measured)
        {
            cv::Object m;
            m.set ("silent",     record.sonic.silent);
            m.set ("brightness", record.sonic.brightness);
            m.set ("centroidHz", record.sonic.centroidHz);
            m.set ("attack",     record.sonic.attack);
            m.set ("attackSeconds", record.sonic.attackSeconds);
            m.set ("tail",       record.sonic.tail);
            m.set ("tailSeconds", record.sonic.tailSeconds);
            m.set ("width",      record.sonic.width);
            m.set ("noisiness",  record.sonic.noisiness);
            m.set ("dynamics",   record.sonic.dynamics);
            m.set ("peak",       record.sonic.peak);
            m.set ("cost",       record.sonic.cost);
            m.set ("costPercent", record.sonic.costPercent);
            m.set ("latencySamples", record.sonic.latencySamples);
            m.set ("envelope", [&record] { cv::Array a;
                                                    for (auto v : record.sonic.envelope) a.push_back (v);
                                                    return a; }());
            r.set ("sonic", cv::Value (std::move (m)));
        }

        // Outside the block above on purpose: this is the fingerprint of the last ATTEMPT, and
        // an attempt that produced no measurement is exactly the case that has to be
        // remembered — otherwise the auditioner walks into the same crashing preset every run.
        if (! record.sonicFingerprint.empty())
            r.set ("sonicFingerprint", record.sonicFingerprint);
        if (! record.sonicRefusal.empty())
            r.set ("sonicRefusal", record.sonicRefusal);

        if (! record.versions.empty())
        {
            cv::Array versionVars;
            for (const auto& version : record.versions)
            {
                cv::Object v;
                v.set ("versionId", version.versionId);
                v.set ("label",     version.label);
                v.set ("savedAtMs", version.savedAtMs);
                v.set ("stateBlob", version.stateBlobBase64);
                v.set ("origin",    version.origin);
                versionVars.push_back (cv::Value (std::move (v)));
            }
            r.set ("versions", versionVars);
        }
        if (! record.branchedFromRecordId.empty())
            r.set ("branchedFrom", record.branchedFromRecordId);

        if (! record.parts.empty())
            r.set ("parts", capturedPartsToVar (record.parts));
        recordVars.push_back (cv::Value (std::move (r)));
    }

    cv::Array collectionVars;
    for (const auto& collection : smartCollections)
    {
        cv::Object c;
        c.set ("collectionId", collection.collectionId);
        c.set ("name",         collection.name);
        c.set ("query",        libraryQueryToVar (collection.query));
        collectionVars.push_back (cv::Value (std::move (c)));
    }

    cv::Object root;
    root.set ("records", recordVars);
    root.set ("smartCollections", collectionVars);
    return cv::Value (std::move (root));
}

Library Library::fromVar (const cv::Value& stored)
{
    Library library;

    if (const auto* collections = arrayOf (prop (stored, "smartCollections")))
        for (const auto& c : *collections)
        {
            SmartCollection collection;
            collection.collectionId = textOf (prop (c, "collectionId"));
            collection.name         = textOf (prop (c, "name"));
            collection.query        = libraryQueryFromVar (prop (c, "query"));
            if (! collection.collectionId.empty())
                library.smartCollections.push_back (std::move (collection));
        }

    const auto* array = arrayOf (prop (stored, "records"));
    if (array == nullptr)
        return library;

    for (const auto& r : *array)
    {
        LibraryRecord record;
        record.recordId = textOf (prop (r, "recordId"));
        // Absent on every record written before the field existed, and zero is right for them:
        // a library that has always been there is not new.
        record.addedAtMs = (std::int64_t) doubleOf (prop (r, "addedAtMs"));
        record.hidden = boolOf (prop (r, "hidden"));
        record.loadCount = std::max (0, intOf (prop (r, "loadCount")));
        record.lastLoadedAtMs = (std::int64_t) doubleOf (prop (r, "lastLoadedAtMs"));
        record.auditionCount = std::max (0, intOf (prop (r, "auditionCount")));
        if (record.recordId.empty())
            continue;   // damaged row; keep loading the rest

        record.type            = textOf (prop (r, "type"));
        record.sourceType      = textOf (prop (r, "sourceType"));
        record.sourceLocator   = textOf (prop (r, "sourceLocator"));
        record.name            = textOf (prop (r, "name"));
        record.manufacturer    = textOf (prop (r, "manufacturer"));
        record.instrument      = textOf (prop (r, "instrument"));
        record.targetCeId      = textOf (prop (r, "targetCeId"));
        record.category        = textOf (prop (r, "category"));
        record.stateBlobBase64 = textOf (prop (r, "stateBlob"));
        record.rackManifestJson= textOf (prop (r, "rackManifest"));
        record.classIdHex      = textOf (prop (r, "classIdHex"));
        record.fingerprint     = textOf (prop (r, "fingerprint"));
        record.factory         = boolOf (prop (r, "factory"));
        record.missing         = boolOf (prop (r, "missing"));

        if (const auto m = prop (r, "sonic"); m.isObject())
        {
            auto& sonic = record.sonic;
            sonic.measured   = true;
            sonic.silent     = boolOf (prop (m, "silent"));
            sonic.brightness = (float) doubleOf (prop (m, "brightness"));
            sonic.centroidHz = (float) doubleOf (prop (m, "centroidHz"));
            sonic.attack     = (float) doubleOf (prop (m, "attack"));
            sonic.attackSeconds = (float) doubleOf (prop (m, "attackSeconds"));
            sonic.tail       = (float) doubleOf (prop (m, "tail"));
            sonic.tailSeconds = (float) doubleOf (prop (m, "tailSeconds"));
            sonic.width      = (float) doubleOf (prop (m, "width"));
            sonic.noisiness  = (float) doubleOf (prop (m, "noisiness"));
            sonic.dynamics   = (float) doubleOf (prop (m, "dynamics"));
            sonic.peak       = (float) doubleOf (prop (m, "peak"));
            sonic.cost       = (float) doubleOf (prop (m, "cost"));
            sonic.costPercent = (float) doubleOf (prop (m, "costPercent"));
            sonic.latencySamples = intOf (prop (m, "latencySamples"));
            if (const auto* envelope = arrayOf (prop (m, "envelope")))
                for (const auto& v : *envelope)
                    sonic.envelope.push_back (clampTo (0.0f, 1.0f, (float) doubleOf (v)));
        }

        record.sonicFingerprint = textOf (prop (r, "sonicFingerprint"));
        record.sonicRefusal     = textOf (prop (r, "sonicRefusal"));

        if (const auto* storedVersions = arrayOf (prop (r, "versions")))
            for (const auto& v : *storedVersions)
            {
                LibraryVersion version;
                version.versionId = textOf (prop (v, "versionId"));
                version.label = textOf (prop (v, "label"));
                version.savedAtMs = (std::int64_t) doubleOf (prop (v, "savedAtMs"));
                version.stateBlobBase64 = textOf (prop (v, "stateBlob"));
                version.origin = boolOf (prop (v, "origin"));
                if (! version.versionId.empty())
                    record.versions.push_back (std::move (version));
            }
        record.branchedFromRecordId = textOf (prop (r, "branchedFrom"));

        record.parts = capturedPartsFromVar (prop (r, "parts"));

        const auto u = prop (r, "user");
        record.user.favourite = boolOf (prop (u, "favourite"));
        record.user.rating    = clampTo (0, 5, intOf (prop (u, "rating")));
        record.user.notes     = textOf (prop (u, "notes"));
        if (const auto* tags = arrayOf (prop (u, "tags")))
            for (const auto& t : *tags)
                record.user.tags.push_back (textOf (t));
        if (const auto* collections = arrayOf (prop (u, "collections")))
            for (const auto& c : *collections)
                record.user.collections.push_back (textOf (c));

        library.records.push_back (std::move (record));
    }

    return library;
}

Library::LoadResult Library::loadFrom (const fs::path& file)
{
    *this = Library();

    if (! fileExists (file))
        return LoadResult::absent;

    // Everything below this line is the same question asked three ways: did we actually READ
    // the library? An empty string is what a locked or unreadable file gives back (the old framework
    // reported no error for it; ported: loadFileAsString keeps that answer), a parse failure is a truncated or corrupted document, and a document
    // that is not an object is not this format at all. None of them is an empty library, and
    // the difference matters because whoever called this is about to act on the answer: the
    // import into the database would otherwise start an empty library in its place.
    const auto text = loadFileAsString (file);
    cv::Value parsed;
    bool parsedOk = false;
    if (! text.empty())
    {
        try { parsed = cv::parse (text); parsedOk = true; }
        catch (const std::exception&) {}
    }

    if (text.empty()
        || ! parsedOk
        || objectOf (parsed) == nullptr)
    {
        saveBlocked = true;
        return LoadResult::unreadable;
    }

    *this = fromVar (parsed);
    return LoadResult::loaded;
}

bool Library::saveTo (const fs::path& file) const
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
    // ported: toJson writes compact; the seven places are roundedToSevenPlaces's.
    const auto text = toJson (roundedToSevenPlaces (toVar()));
    if (! writeTextAtomically (file, text))
    {
        saveFailure = SaveFailure::writeFailed;
        return false;
    }

    saveFailure = SaveFailure::none;
    return true;
}

fs::path quarantineUnreadableLibrary (const fs::path& file)
{
    if (! fileExists (file))
        return {};

    const auto stamp = cb::formatted (cb::nowMs(), "%Y%m%d-%H%M%S");

    for (int attempt = 0; attempt < 100; ++attempt)
    {
        const auto suffix = attempt == 0 ? std::string() : "-" + std::to_string (attempt + 1);
        const auto parked = file.parent_path() / cb::pathFromUtf8 (pathText (file.filename()) + ".unreadable-" + stamp + suffix);

        std::error_code error;
        if (fs::exists (parked, error))
            continue;

        fs::rename (file, parked, error);
        if (! error)
            return parked;

        return {};
    }

    return {};
}

std::vector<const LibraryRecord*> searchLibrary (const Library& library,
                                                 const std::string& query,
                                                 const std::string& type)
{
    const auto q = txt::toLowerCase (txt::trim (query));
    std::vector<const LibraryRecord*> out;

    for (const auto& record : library.allRecords())
    {
        if (! type.empty() && record.type != type)
            continue;

        if (! q.empty())
        {
            const auto matches = txt::contains (txt::toLowerCase (record.name), q)
                              || txt::contains (txt::toLowerCase (record.instrument), q)
                              || txt::contains (txt::toLowerCase (record.manufacturer), q)
                              || txt::contains (txt::toLowerCase (record.category), q)
                              || [&] { for (const auto& tag : record.user.tags)
                                           if (txt::contains (txt::toLowerCase (tag), q)) return true;
                                       return false; }();
            if (! matches)
                continue;
        }

        out.push_back (&record);
    }

    return out;
}

std::vector<LibraryVersion> pruneLibraryVersions (std::vector<LibraryVersion> versions,
                                                  std::int64_t nowMs)
{
    if (versions.size() < 2)
        return versions;

    // Oldest first, so "the newest" is the last and one-a-day keeps the last of each day.
    std::stable_sort (versions.begin(), versions.end(),
                      [] (const LibraryVersion& a, const LibraryVersion& b)
                      { return a.savedAtMs < b.savedAtMs; });

    constexpr std::int64_t day = 24ll * 60 * 60 * 1000;
    const auto recent = nowMs - 30 * day;
    const auto ancient = nowMs - 365 * day;

    std::vector<LibraryVersion> kept;
    std::int64_t lastKeptDay = std::numeric_limits<std::int64_t>::min();

    for (int i = 0; i < (int) versions.size(); ++i)
    {
        const auto& version = versions[i];
        const auto isNewest = (i == (int) versions.size() - 1);

        // Never dropped, whatever their age: named, newest, and the origin the diff measures
        // everything against.
        if (isNewest || version.origin || ! version.label.empty())
        {
            kept.push_back (version);
            lastKeptDay = version.savedAtMs / day;
            continue;
        }

        if (version.savedAtMs >= recent)
        {
            kept.push_back (version);
            lastKeptDay = version.savedAtMs / day;
            continue;
        }

        if (version.savedAtMs < ancient)
            continue;   // older than a year and unnamed

        // One a day. Sorted oldest first, so this keeps the LAST save of each day — the one you
        // finished on rather than the one you started with.
        const auto thisDay = version.savedAtMs / day;
        const auto nextIsSameDay = i + 1 < (int) versions.size()
                                     && versions[i + 1].savedAtMs / day == thisDay;
        if (nextIsSameDay)
            continue;

        if (thisDay != lastKeptDay)
        {
            kept.push_back (version);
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

    return clampTo (0.0f, 1.0f, std::sqrt (sum / weights));
}

std::vector<SonicAxisDelta> sonicDifferences (const SonicProfile& a, const SonicProfile& b, bool includeDynamics)
{
    std::vector<SonicAxisDelta> out;
    out.push_back ({ "brightness", b.brightness - a.brightness });
    out.push_back ({ "attack",     b.attack     - a.attack });
    out.push_back ({ "tail",       b.tail       - a.tail });
    out.push_back ({ "width",      b.width      - a.width });
    out.push_back ({ "noisiness",  b.noisiness  - a.noisiness });
    if (includeDynamics) out.push_back ({ "dynamics",   b.dynamics   - a.dynamics });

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
    if (contributors < std::max (1, minimumRecords) || weight <= 0.0)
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

std::vector<SoundMatch> unplayedLikeHabits (const Library& library, int count,
                                            const LibraryAvailability& isAvailable,
                                            int minimumRecords)
{
    std::vector<SoundMatch> matches;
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

        matches.push_back ({ &record, sonicDistance (centre, record.sonic) });
    }

    std::stable_sort (matches.begin(), matches.end(),
                      [] (const SoundMatch& x, const SoundMatch& y)
                      { return x.distance < y.distance; });

    if ((int) matches.size() > count)
        matches.resize ((size_t) count);
    return matches;
}

std::vector<SoundMatch> nearestSounds (const Library& library, const SonicProfile& to, int count,
                                       const LibraryAvailability& isAvailable,
                                       const std::string& excludeRecordId, bool includeDynamics)
{
    std::vector<SoundMatch> matches;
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

        matches.push_back ({ &record, sonicDistance (to, record.sonic, includeDynamics) });
    }

    std::stable_sort (matches.begin(), matches.end(),
                      [] (const SoundMatch& x, const SoundMatch& y)
                      { return x.distance < y.distance; });

    if ((int) matches.size() > count)
        matches.resize ((size_t) count);
    return matches;
}

bool LibraryFacetSelection::admits (const std::vector<std::string>& values) const
{
    for (const auto& value : values)
        if (containsIgnoringCase (exclude, value))
            return false;

    if (include.empty())
        return true;

    for (const auto& value : values)
        if (containsIgnoringCase (include, value))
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

    std::vector<std::string> noteParts;
    if (key != nullptr && ! key->user.notes.empty())
        noteParts.push_back (key->user.notes);

    for (const auto& id : set.recordIds)
    {
        if (id == set.keyRecordId)
            continue;
        const auto* other = library.find (id);
        if (other == nullptr)
            continue;

        merged.favourite = merged.favourite || other->user.favourite;
        merged.rating = std::max (merged.rating, other->user.rating);

        for (const auto& tag : other->user.tags)
            txt::addIfNotAlreadyThere (merged.tags, tag);
        for (const auto& collection : other->user.collections)
            txt::addIfNotAlreadyThere (merged.collections, collection);

        // A note is a sentence somebody wrote. Merging them without saying which sound each came
        // from turns two useful notes into one confusing one, so the source is named.
        if (! other->user.notes.empty())
            noteParts.push_back (other->name + ": " + other->user.notes);
    }

    merged.notes = txt::join (noteParts, "\n");
    return merged;
}

RecordFamily recordFamily (const Library& library, const std::string& recordId,
                           int maxNodes, int maxDepth)
{
    RecordFamily family;
    const auto* start = library.find (recordId);
    if (start == nullptr)
        return family;

    maxNodes = std::max (1, maxNodes);
    maxDepth = std::max (0, maxDepth);

    // Climb. `seen` is what makes a malformed file a truncated answer instead of a hang.
    std::vector<std::string> seen { start->recordId };
    const LibraryRecord* root = start;
    for (int step = 0; step < maxDepth; ++step)
    {
        if (root->branchedFromRecordId.empty())
            break;
        const auto* parent = library.find (root->branchedFromRecordId);
        if (parent == nullptr)
            break;                       // a parent that is gone: this is the root we can name
        if (txt::contains (seen, parent->recordId))
        {
            family.truncated = true;     // a cycle, which only a hand-edited file can produce
            break;
        }
        seen.push_back (parent->recordId);
        root = parent;
    }
    // The climb running out of steps is truncation too, and saying so is the whole point of the
    // flag: a family that still has ancestors above the one shown must not read as complete.
    if (! root->branchedFromRecordId.empty()
        && library.find (root->branchedFromRecordId) != nullptr
        && ! txt::contains (seen, root->branchedFromRecordId))
        family.truncated = true;
    family.rootRecordId = root->recordId;

    // One pass to index children by parent, rather than rescanning the library per node.
    std::map<std::string, std::vector<const LibraryRecord*>> childrenOf;
    for (const auto& record : library.allRecords())
        if (! record.branchedFromRecordId.empty())
            childrenOf[record.branchedFromRecordId].push_back (&record);

    // Descend breadth-first so a parent always precedes its children in `nodes`.
    struct Pending { const LibraryRecord* record; std::string parentId; int depth; };
    std::deque<Pending> queue { { root, {}, 0 } };
    std::vector<std::string> placed;

    while (! queue.empty())
    {
        const auto pending = queue.front();
        queue.pop_front();

        if (txt::contains (placed, pending.record->recordId))
        {
            family.truncated = true;     // reachable twice: malformed, and reported as such
            continue;
        }
        if ((int) family.nodes.size() >= maxNodes)
        {
            family.truncated = true;
            break;
        }

        placed.push_back (pending.record->recordId);
        family.nodes.push_back ({ pending.record->recordId, pending.record->name,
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

bool recordAddedWithin (const LibraryRecord& record, int withinDays, std::int64_t nowMs)
{
    if (withinDays <= 0)
        return true;                       // the filter is off
    if (record.addedAtMs <= 0)
        return false;                      // never counted: not new, not a guess

    const auto window = (std::int64_t) withinDays * 24LL * 60LL * 60LL * 1000LL;
    const auto age = nowMs - record.addedAtMs;
    return age <= window;                  // a negative age is a future stamp, and still recent
}

namespace
{

/** The record's values for one facet. A record has exactly one category, instrument,
    manufacturer, source type and record type, and any number of tags — so the facet test is
    written once against an array and the single-valued facets pass an array of one. */
std::vector<std::string> facetValues (const LibraryRecord& record, const std::string& facet)
{
    std::vector<std::string> values;
    if (facet == "tags")               values = record.user.tags;
    else if (facet == "categories")    values.push_back (record.category);
    else if (facet == "instruments")   values.push_back (record.instrument);
    else if (facet == "manufacturers") values.push_back (record.manufacturer);
    else if (facet == "sources")       values.push_back (record.sourceType);
    else if (facet == "types")         values.push_back (record.type);

    txt::removeEmptyStrings (values);
    removeDuplicatesIgnoringCase (values);
    return values;
}

bool matchesText (const LibraryRecord& record, const std::string& lowered)
{
    if (lowered.empty())
        return true;

    if (txt::contains (txt::toLowerCase (record.name), lowered)
        || txt::contains (txt::toLowerCase (record.instrument), lowered)
        || txt::contains (txt::toLowerCase (record.manufacturer), lowered)
        || txt::contains (txt::toLowerCase (record.category), lowered))
        return true;

    for (const auto& tag : record.user.tags)
        if (txt::contains (txt::toLowerCase (tag), lowered))
            return true;

    return false;
}

/** One record against one query. */
bool matchesQuery (const LibraryRecord& record, const LibraryQuery& query,
                   const std::string& lowered, const LibraryAvailability& isAvailable)
{
    if (record.hidden && ! query.includeHidden)
        return false;

    if (query.neverLoadedOnly && record.loadCount > 0)
        return false;

    if (! query.type.empty() && record.type != query.type)
        return false;

    if (query.favouritesOnly && ! record.user.favourite)
        return false;

    if (query.minRating > 0 && record.user.rating < query.minRating)
        return false;

    if (! query.collection.empty() && ! containsIgnoringCase (record.user.collections, query.collection))
        return false;

    // Read the clock here rather than threading it through every caller: the RULE is pure and
    // tested (recordAddedWithin), and this is the one place that has to say what "now" is.
    if (query.addedWithinDays > 0
        && ! recordAddedWithin (record, query.addedWithinDays, cb::nowMs()))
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
LibraryFacetSelection* selectionFor (LibraryQuery& query, const std::string& facet)
{
    if (facet == "categories")    return &query.categories;
    if (facet == "tags")          return &query.tags;
    if (facet == "instruments")   return &query.instruments;
    if (facet == "manufacturers") return &query.manufacturers;
    if (facet == "sources")       return &query.sources;
    return nullptr;
}

void tally (std::vector<LibraryFacetValue>& into, const Library& library,
            const LibraryQuery& query, const std::string& lowered,
            const LibraryAvailability& isAvailable, const std::string& facet,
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

    std::map<std::string, int> counts;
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
            txt::removeString (own->exclude, refused);

        int count = 0;
        for (const auto& record : library.allRecords())
            if (matchesQuery (record, lifted, lowered, isAvailable)
                && containsIgnoringCase (facetValues (record, facet), refused))
                ++count;

        counts[refused] = count;
    }

    for (const auto& [value, count] : counts)
        into.push_back ({ value, count, containsIgnoringCase (selection.include, value),
                    containsIgnoringCase (selection.exclude, value) });

    // Most first, then alphabetically, so the list is stable while you type.
    std::stable_sort (into.begin(), into.end(),
                      [] (const LibraryFacetValue& a, const LibraryFacetValue& b)
                      {
                          if (a.count != b.count) return a.count > b.count;
                          return txt::compareIgnoreCase (a.value, b.value) < 0;
                      });
}

cv::Value selectionToVar (const LibraryFacetSelection& selection)
{
    auto toArray = [] (const std::vector<std::string>& values)
    {
        cv::Array out;
        for (const auto& value : values) out.push_back (value);
        return out;
    };

    cv::Object o;
    o.set ("include", toArray (selection.include));
    o.set ("exclude", toArray (selection.exclude));
    return cv::Value (std::move (o));
}

LibraryFacetSelection selectionFromVar (const cv::Value& stored)
{
    LibraryFacetSelection selection;
    auto read = [&stored] (const char* key, std::vector<std::string>& into)
    {
        if (const auto* array = arrayOf (prop (stored, key)))
            for (const auto& value : *array)
            {
                const auto text = textOf (value);
                if (! text.empty())
                    txt::addIfNotAlreadyThere (into, text);
            }
    };
    read ("include", selection.include);
    read ("exclude", selection.exclude);
    return selection;
}

} // namespace

std::vector<const LibraryRecord*> searchLibrary (const Library& library, const LibraryQuery& query,
                                                 const LibraryAvailability& isAvailable)
{
    const auto lowered = txt::toLowerCase (txt::trim (query.text));
    std::vector<const LibraryRecord*> out;

    for (const auto& record : library.allRecords())
        if (matchesQuery (record, query, lowered, isAvailable))
            out.push_back (&record);

    if (! query.sort.empty())
        sortLibraryResults (out, query.sort, query.sortDescending);
    return out;
}

void sortLibraryResults (std::vector<const LibraryRecord*>& results, const std::string& key,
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
    const auto text = [&key] (const LibraryRecord& r) -> const std::string&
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
                              if (ta.empty() != tb.empty()) return tb.empty();
                              const auto c = compareNatural (ta, tb);
                              if (c != 0) return descending ? c > 0 : c < 0;
                              return compareNatural (a->name, b->name) < 0;
                          }
                          const auto na = number (*a), nb = number (*b);
                          if (na.has_value() != nb.has_value()) return na.has_value();
                          if (na.has_value() && *na != *nb) return descending ? *na > *nb : *na < *nb;
                          return compareNatural (a->name, b->name) < 0;
                      });
}

LibraryFacets libraryFacets (const Library& library, const LibraryQuery& query,
                             const LibraryAvailability& isAvailable)
{
    const auto lowered = txt::toLowerCase (txt::trim (query.text));
    LibraryFacets facets;

    // The type facet's selection is the query's own `type` field; tally() knows to lift that
    // one rather than a facet, so it only needs telling what is currently chosen.
    LibraryFacetSelection typeSelection;
    if (! query.type.empty())
        typeSelection.include.push_back (query.type);
    tally (facets.types, library, query, lowered, isAvailable, "types", typeSelection);

    tally (facets.categories,    library, query, lowered, isAvailable, "categories",    query.categories);
    tally (facets.tags,          library, query, lowered, isAvailable, "tags",          query.tags);
    tally (facets.instruments,   library, query, lowered, isAvailable, "instruments",   query.instruments);
    tally (facets.manufacturers, library, query, lowered, isAvailable, "manufacturers", query.manufacturers);
    tally (facets.sources,       library, query, lowered, isAvailable, "sources",       query.sources);
    return facets;
}

cv::Value libraryQueryToVar (const LibraryQuery& query)
{
    cv::Object facets;
    facets.set ("categories",    selectionToVar (query.categories));
    facets.set ("tags",          selectionToVar (query.tags));
    facets.set ("instruments",   selectionToVar (query.instruments));
    facets.set ("manufacturers", selectionToVar (query.manufacturers));
    facets.set ("sources",       selectionToVar (query.sources));

    cv::Object o;
    o.set ("text",           query.text);
    o.set ("type",           query.type);
    o.set ("collection",     query.collection);
    o.set ("favouritesOnly", query.favouritesOnly);
    o.set ("minRating",      query.minRating);
    o.set ("addedWithinDays", query.addedWithinDays);
    o.set ("includeHidden",  query.includeHidden);
    o.set ("neverLoadedOnly", query.neverLoadedOnly);
    o.set ("availableOnly",  query.availableOnly);
    o.set ("measuredOnly",   query.measuredOnly);
    o.set ("sort",           query.sort);
    o.set ("sortDescending", query.sortDescending);
    o.set ("facets",         cv::Value (std::move (facets)));

    cv::Object ranges;
    const std::pair<const char*, const LibraryRange*> named[] {
        { "brightness", &query.brightness }, { "attack", &query.attack },
        { "tail", &query.tail }, { "width", &query.width }, { "cost", &query.cost },
    };
    for (const auto& [name, range] : named)
    {
        cv::Object r;
        r.set ("min",    range->min);
        r.set ("max",    range->max);
        r.set ("active", range->active);
        ranges.set (name, cv::Value (std::move (r)));
    }
    o.set ("ranges", cv::Value (std::move (ranges)));
    return cv::Value (std::move (o));
}

LibraryQuery libraryQueryFromVar (const cv::Value& stored)
{
    LibraryQuery query;

    // `query` is what the command surface has always called the text box, and the WebView still
    // sends it; `text` is what this structure calls it. Reading both means the older payload and
    // a saved collection are the same shape to everything downstream.
    query.text = textOf (hasProp (stored, "text") ? prop (stored, "text") : prop (stored, "query"));
    query.type = textOf (prop (stored, "type"));
    query.collection = textOf (prop (stored, "collection"));
    query.favouritesOnly = boolOf (prop (stored, "favouritesOnly"));
    query.minRating = clampTo (0, 5, intOf (prop (stored, "minRating")));
    // Capped at a year: beyond that "recently" has stopped meaning anything and the filter is
    // just a slower way of showing everything.
    query.addedWithinDays = clampTo (0, 365, intOf (prop (stored, "addedWithinDays")));
    query.includeHidden = boolOf (prop (stored, "includeHidden"));
    query.neverLoadedOnly = boolOf (prop (stored, "neverLoadedOnly"));
    query.availableOnly = boolOf (prop (stored, "availableOnly"));
    query.measuredOnly = boolOf (prop (stored, "measuredOnly"));
    query.sort = textOf (prop (stored, "sort"));
    query.sortDescending = boolOf (prop (stored, "sortDescending"));

    const auto ranges = prop (stored, "ranges");
    const std::pair<const char*, LibraryRange*> named[] {
        { "brightness", &query.brightness }, { "attack", &query.attack },
        { "tail", &query.tail }, { "width", &query.width }, { "cost", &query.cost },
    };
    for (const auto& [name, range] : named)
    {
        const auto stored2 = prop (ranges, name);
        range->min = clampTo (0.0f, 1.0f, (float) doubleOf (prop (stored2, "min")));
        range->max = clampTo (0.0f, 1.0f, (float) doubleOf (prop (stored2, "max")));
        range->active = boolOf (prop (stored2, "active"));
        if (range->min > range->max)
            std::swap (range->min, range->max);
    }

    const auto facets = prop (stored, "facets");
    query.categories    = selectionFromVar (prop (facets, "categories"));
    query.tags          = selectionFromVar (prop (facets, "tags"));
    query.instruments   = selectionFromVar (prop (facets, "instruments"));
    query.manufacturers = selectionFromVar (prop (facets, "manufacturers"));
    query.sources       = selectionFromVar (prop (facets, "sources"));
    return query;
}

std::vector<LibraryDuplicateSet> libraryDuplicates (const Library& library, float tolerance)
{
    const auto& records = library.allRecords();
    std::vector<LibraryDuplicateSet> sets;
    std::vector<std::string> claimed;

    // Whichever member carries user metadata is the one to keep, because folding must never be
    // the thing that loses somebody's rating. A tie goes to the first, which is library order.
    const auto weight = [] (const LibraryRecord& r)
    {
        return (r.user.favourite ? 4 : 0) + (r.user.rating > 0 ? 3 : 0)
             + (! r.user.notes.empty() ? 2 : 0) + (r.user.tags.empty() ? 0 : 2)
             + (r.user.collections.empty() ? 0 : 1) + (r.factory ? 0 : 1);
    };

    for (int i = 0; i < (int) records.size(); ++i)
    {
        const auto& a = records[i];
        // A folded member is not a duplicate any more — it is the fold. Counting it would leave
        // the set on screen after somebody tidied it, which is the one outcome that would make
        // folding feel broken.
        if (a.hidden || txt::contains (claimed, a.recordId))
            continue;

        LibraryDuplicateSet set;
        set.recordIds.push_back (a.recordId);
        bool anyByFingerprint = false;

        for (int j = i + 1; j < (int) records.size(); ++j)
        {
            const auto& b = records[j];
            if (b.hidden || txt::contains (claimed, b.recordId))
                continue;

            const auto sameBytes = ! a.fingerprint.empty() && a.fingerprint == b.fingerprint;

            // Forty plug-ins each shipping an "Init" is forty different sounds with one name, so
            // a measured match has to agree about the plug-in as well as about the sound.
            const auto sameSound = ! sameBytes
                                    && txt::equalsIgnoreCase (a.name, b.name)
                                    && ! a.targetCeId.empty() && a.targetCeId == b.targetCeId
                                    && a.sonic.measured && b.sonic.measured
                                    && sonicDistance (a.sonic, b.sonic) <= tolerance;

            if (! sameBytes && ! sameSound)
                continue;

            anyByFingerprint = anyByFingerprint || sameBytes;
            set.recordIds.push_back (b.recordId);
            claimed.push_back (b.recordId);
        }

        if (set.recordIds.size() < 2)
            continue;

        claimed.push_back (a.recordId);
        set.identical = anyByFingerprint;

        int best = -1;
        for (const auto& id : set.recordIds)
            if (const auto* record = library.find (id); record != nullptr)
                if (const auto w = weight (*record); w > best)
                {
                    best = w;
                    set.keyRecordId = id;
                }

        sets.push_back (std::move (set));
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

    std::string classId;
    for (int i = 0; i < 32; ++i)
    {
        const auto c = bytes[8 + i];
        const auto isHex = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f');
        if (! isHex)
            return header;
        classId += (char) (c >= 'a' ? c - 32 : c);
    }

    header.classIdHex = classId;
    header.valid = true;
    return header;
}

// -- why a sound could not be heard --------------------------------------------------------------

RefusalCause refusalCause (const std::string& refusal)
{
    const auto text = txt::trim (refusal);
    if (text.empty())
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
        if (txt::startsWith (text, entry.stem))
            return entry.cause;

    return RefusalCause::other;
}

std::string refusalCauseId (RefusalCause cause)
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
