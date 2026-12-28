#pragma once

#include "HostTypes.h"

#include <functional>
#include <map>
#include <set>

// Library — Hostage's unified preset, instrument and rack library.
//
// One index with explicit record types, never a second host: a record ORCHESTRATES Stage 1
// identities and state (a preset targets a plug-in class and carries or references processor
// state; a rack entry embeds the existing Performance manifest) and loading always goes
// through the rack host's own transaction. The library never instantiates anything itself.
//
// PROVENANCE IS KEPT, not inferred later: every record says whether it came from a vendor
// .vstpreset on disk, a CONspire-captured processor state, or a captured rack — and vendor
// rescans only ever touch vendor-derived fields. User metadata (favourite, rating, notes,
// tags, collections) lives in its own block on the record and survives rescans, renames the
// identity can follow, and even the source disappearing: a missing source marks the record
// unavailable with its reason instead of deleting anybody's favourites (baseline §18.6.5).
//
// ported: was the old framework's core module only, JSON through its var; now our own base
// (cb, cv) only, JSON through cv::Value — the same tier and conventions as PluginCatalog, for the
// same reason: everything here must be provable by a plain test executable.
//
// WHERE IT LIVES. This class is the library in memory, and every browse and search runs here.
// It does not write itself anywhere: it keeps a journal of what changed (LibraryChanges, below),
// and LibraryStore writes that journal to a SQLite database, a row at a time. The JSON form
// (`toVar`, `loadFrom`, `saveTo`) is what the library used to be stored as; it is now read once,
// to import an old library, and written only as an export.

namespace conspire::host
{

// -- what a sound measured like ----------------------------------------------------------------
//
// The library's answer to the question a name cannot answer. Every field here was measured from
// one render of the sound itself (SonicProbe.h) rather than read off a vendor's tin, which is the
// whole difference between this browser and the one it succeeds: tags disagree between companies
// because different people typed them, and a spectral centroid does not.
//
// Every measurement is kept twice: normalised 0..1 for the browser's range sliders, and in its own
// unit beside it so the inspector can say what the number means. A slider over "0.34" that cannot
// tell you it means 1.9 kHz is a number nobody can argue with, which is not a virtue.
//
// This is data only — no FFT, no audio buffer, no DSP module — so Library.h stays in the base
// tier a plain test executable can prove (ported: the tiers were the old framework's modules). The measuring lives in SonicProbe.h, which needs the
// audio modules; the two meet at this struct.

/** Points in a record's drawn envelope. Enough for a 190px tile to read as a shape, and small
    enough (48 floats) that carrying one on every record of a 12,000-preset library is nothing. */
inline constexpr int sonicEnvelopePoints = 48;

struct SonicProfile
{
    bool measured = false;
    bool silent = false;          // the probe played the note and nothing came out

    float brightness = 0;         // 0..1 over 120 Hz .. 9 kHz, logarithmic
    float centroidHz = 0;
    float attack = 0;             // 0..1 over 1 ms .. 2 s, logarithmic
    float attackSeconds = 0;
    float tail = 0;               // 0..1 over 50 ms .. 10 s, logarithmic
    float tailSeconds = 0;
    float width = 0;              // 0 mono .. 1 fully decorrelated
    float noisiness = 0;          // 0 tonal .. 1 noise-like
    float dynamics = 0;           // 0..1: how much harder velocity 100 hit than velocity 40
    float peak = 0;               // linear, 0..1
    float cost = 0;               // 0..1 over 0 .. 25% of one core
    float costPercent = 0;
    int   latencySamples = 0;

    std::vector<float> envelope;  // sonicEnvelopePoints peaks, 0..1 — the tile's waveform

    bool operator== (const SonicProfile&) const = default;
};

/** One part of a captured rack, as it sounded when the rack was saved. Harvested from the
    library record the part was playing, so a rack whose plug-in has since gone can be offered
    the nearest thing you actually own. A part played from nowhere has no profile, and the
    substitution says so rather than guessing at one. */
struct CapturedPart
{
    std::string partId, pluginCeId, pluginName, presetName;
    SonicProfile sonic;

    bool operator== (const CapturedPart&) const = default;
};

/** A captured rack's parts in their stored form, shared by the JSON library and LibraryStore so
    the two cannot drift apart. */
cv::Value capturedPartsToVar (const std::vector<CapturedPart>& parts);
std::vector<CapturedPart> capturedPartsFromVar (const cv::Value& stored);

/** How far apart two sounds are, 0 (indistinguishable on these axes) to 1. Weighted, because the
    axes are not equally telling: brightness and attack are what somebody means by "like this
    one", and a peak level is not. Unmeasured profiles are maximally far from everything, so a
    library half-probed never claims a match it cannot support. */
float sonicDistance (const SonicProfile& a, const SonicProfile& b, bool includeDynamics = true);

/** Per-axis, b minus a on the normalised scale, ordered by how much they disagree — closest
    first. This is what turns a match percentage from a number into a reason: the axes at the
    top agreed, the one at the bottom is what you are giving up. */
struct SonicAxisDelta
{
    std::string axis;   // "brightness" | "attack" | "tail" | "width" | "noisiness" | "dynamics"
    float delta = 0.0f;
};

std::vector<SonicAxisDelta> sonicDifferences (const SonicProfile& a, const SonicProfile& b, bool includeDynamics = true);

// -- keeping more than one of a sound -----------------------------------------------------------
//
// Saving a sound should not be a decision about whether to destroy the old one. Every save is a
// version; the record's current state is the newest of them. That costs a state blob per save —
// eighteen kilobytes for a big synth — which is why the retention rule below exists rather than
// keeping everything forever and hoping.
//
// THE RULE, and it is the real design work in this stage rather than the rail that draws it:
//
//   under 30 days   every save, because that is the window in which you are still working on it
//   under a year    one a day, because after a month what you want is "the one from Tuesday"
//   older           only the ones you named
//
// and on top of that, three are never dropped whatever their age: anything you gave a name to
// (naming it is the whole signal that it matters), the newest (it is the sound), and the one
// marked `origin` (what this was branched from — throwing that away loses the comparison the
// diff exists for).

struct LibraryVersion
{
    std::string versionId;         // minted once
    std::string label;             // what you called it; empty for an unnamed save
    std::int64_t savedAtMs = 0;      // cb::nowMs() (ported: was the old clock's currentTimeMillis)
    std::string stateBlobBase64;   // the state itself, when `stateLoaded`
    bool origin = false;            // the state this record was branched from

    // A library read from LibraryStore leaves earlier versions' states on disk: they are three of
    // every four state blobs a captured sound carries, and they are read only when a version is
    // applied or compared. Then `stateLoaded` is false, `stateBlobBase64` is empty, and the state
    // comes from LibraryStore::versionState. `stateLength` is the length `stateBlobBase64` has when
    // loaded, so a listing can say how big a save is without reading it.
    bool stateLoaded = true;
    int stateLength = 0;

    bool operator== (const LibraryVersion&) const = default;
};

/** Applies the rule above, newest last. Pure and total: the same list in, the same list out. */
std::vector<LibraryVersion> pruneLibraryVersions (std::vector<LibraryVersion> versions,
                                                  std::int64_t nowMs);

struct LibraryRecord
{
    std::string recordId;        // stable, minted once
    std::string type;            // "preset" | "rack" | "chain"
    std::string sourceType;      // vendor: "vstpreset" | "nksf" | "fxp" | "spire" | "h2p"; captures/programs below
    std::string sourceLocator;   // file path for vendor sources; empty for captured state
    std::string name;
    std::string manufacturer;
    std::string instrument;      // display name of the target plug-in (presets)
    std::string targetCeId;      // the catalogue's stable class identity (presets)
    std::string category;
    std::string stateBlobBase64; // captured processor state (userState) — the payload itself
    std::string rackManifestJson;// captured Performance manifest (rackCapture, chainCapture:
                                  // a chain is a one-part Performance, so it reuses this)
    std::string classIdHex;      // the .vstpreset's own 32-hex VST3 class id, when known
    std::string fingerprint;     // content identity for change detection and matching
    bool factory = false;         // vendor-derived (true) vs CONspire-captured (false)
    bool missing = false;         // the source vanished; the record and its metadata stay

    // Folded into another record as a duplicate. NOT deleted, because deleting is not durable:
    // a vendor record whose file is still on disk is minted again by the very next scan, so a
    // fold that removed the row would silently undo itself. Hiding survives because this field
    // is in mergeVendorScan's keep-list, beside the ratings — the same mechanism that lets a
    // rescan refresh what the vendor says without destroying what the user did.
    //
    // Nothing is destroyed and nothing is unreachable: a hidden record keeps its file, its
    // measurements and its own metadata, and can be shown again.
    bool hidden = false;

    // When this record FIRST entered the library — not when its file was written, and not when
    // it was last saved (a version carries that). Zero means "before anyone was counting", which
    // is every record that predates the field and is the right answer for them: a library that
    // has always been there is not new.
    //
    // Only two places can mint a record — addCapturedRecord and mergeVendorScan's fresh pass —
    // so only two places stamp it. A rescan that MOVES a file keeps the existing record by
    // design (the three-pass identity match exists so a rename cannot destroy somebody's
    // ratings), which means a moved preset is correctly not new.
    std::int64_t addedAtMs = 0;

    // WHAT YOU OWN VERSUS WHAT YOU PLAY. A twelve-thousand-preset library is mostly a library
    // nobody has opened, and until now nothing counted which part.
    //
    // Counted when the load is ACCEPTED, not when the plug-in finishes instantiating: choosing
    // a sound is the signal this is for, and a plug-in that then fails to start does not mean
    // you did not reach for it.
    int loadCount = 0;
    std::int64_t lastLoadedAtMs = 0;

    // Heard while browsing, counted separately on purpose. Auditioning forty pads to pick one
    // is not using forty pads, and one number for both would let somebody who has only ever
    // scrolled the library read as somebody who plays all of it.
    int auditionCount = 0;

    // What it sounded like when the auditioner last played it. Keyed to `fingerprint` by
    // `sonicFingerprint` so a rescan that finds the same bytes never re-renders them.
    SonicProfile sonic;
    std::string sonicFingerprint;

    // Why the last attempt produced no measurement, when it produced none. "Tried and it did
    // not work" is a different fact from "never tried", and only the first of them should stop
    // the auditioner walking into the same crashing preset on every future run. Cleared by a
    // successful measurement and by asking for everything to be measured again.
    std::string sonicRefusal;

    // What each part of a captured rack sounded like. Rack records only, and only for parts
    // that were playing something the library knows.
    std::vector<CapturedPart> parts;

    // Every save of this sound, oldest first. `stateBlobBase64` above is the newest of them —
    // one current state, so nothing that already reads a record has to learn about versions.
    std::vector<LibraryVersion> versions;
    // The vendor record this was branched from, when it was. A factory preset's versions are
    // yours, not the vendor's, so the first save of one makes a record of your own that
    // remembers where it came from — which is what "41 of 186 parameters differ from factory"
    // is measured against.
    std::string branchedFromRecordId;

    struct UserMetadata
    {
        bool favourite = false;
        int rating = 0;           // 0 = unrated, else 1..5
        std::string notes;
        std::vector<std::string> tags;
        std::vector<std::string> collections;

        bool operator== (const UserMetadata&) const = default;
    };
    UserMetadata user;

    /** Field for field, exactly. What tells the store whether reading a row changed anything. */
    bool operator== (const LibraryRecord&) const = default;
};

// -- browsing: facets, exclusion, and the queries a collection is made of -----------------------
//
// The browser this feeds is a faceted one, and two rules decide everything below.
//
// A CHIP CAN BE REFUSED, not only chosen. The product this succeeds could say "pads" and never
// "pads, but nothing distorted", which is the search a person actually runs when they know what
// they do not want. So every facet carries two lists: `include` is an opinion about what to keep
// (empty means no opinion, and several values are OR'd, because picking Bass and Lead means
// either), `exclude` refuses a record outright whatever else about it matched.
//
// A COUNT MUST PREDICT THE CLICK. The number beside a chip is what you would have if you clicked
// it — which takes two passes rather than one, because the two kinds of chip offer different
// clicks. For an unchosen or chosen value the click adds it to this facet's OR group, so the
// count lifts the facet's KEEP list and leaves its refusals in force. For a refused value the
// click takes the refusal off, so that value alone is counted again with its own refusal lifted.
// Counting inside the current result instead makes every unselected chip in the facet you just
// used read zero, which is true and useless: it says only "you have already filtered by this".

struct LibraryFacetSelection
{
    std::vector<std::string> include, exclude;

    bool isEmpty() const           { return include.empty() && exclude.empty(); }
    bool admits (const std::vector<std::string>& values) const;
    bool admits (const std::string& value) const { std::vector<std::string> one; one.push_back (value);
                                                    return admits (one); }
};

/** A measured axis, narrowed. Inactive until somebody moves a handle, because a range that
    defaults to "all of it" would still refuse every record the auditioner has not reached yet. */
struct LibraryRange
{
    float min = 0.0f, max = 1.0f;
    bool active = false;

    bool admits (float value) const { return ! active || (value >= min && value <= max); }
};

struct LibraryQuery
{
    std::string text;          // the free-text box; same fields searchLibrary() reads
    std::string type;          // "preset" | "rack" | "chain" | "" for every type
    std::string collection;    // a user collection the record must name; "" for any

    LibraryFacetSelection categories, tags, instruments, manufacturers, sources;

    bool favouritesOnly = false;
    int  minRating = 0;         // 0 = unrated included
    bool availableOnly = false; // see the availability hook below

    // Folded duplicates are out of the way, not gone. Off by default, because the point of
    // folding is not seeing them; on when somebody goes looking, so nothing is unreachable.
    bool includeHidden = false;

    // Only what has never been loaded. The point of the whole usage feature: a library you
    // cannot filter down to the part you have never opened is a library you cannot explore.
    bool neverLoadedOnly = false;

    // "What arrived lately." Zero is off. A record with no `addedAtMs` never matches, because
    // an unknown arrival is not a recent one — the same rule the measured ranges follow, where
    // an unknown brightness is not a dark one.
    int addedWithinDays = 0;

    // The measured half. A range that is active refuses anything unmeasured, because an unknown
    // brightness is not a dark one — the browser says how many records that is rather than
    // quietly dropping them.
    LibraryRange brightness, attack, tail, width, cost;
    bool measuredOnly = false;

    // The order results come back in. Empty is library order. The others are "name",
    // "instrument", "category", "rating", "recent" (last loaded), "loads", "added", and the
    // measured "brightness", "attack", "tail" and "width". Sorting happens here rather than in
    // the page because the page only ever holds one slice of a large result.
    std::string sort;
    bool sortDescending = false;

    /** True when any measured axis is narrowed — what the browser gates its "unmeasured" notice
        on, and what tells the service the analysis is worth offering. */
    bool usesMeasurements() const
    {
        return measuredOnly || brightness.active || attack.active || tail.active
                 || width.active || cost.active;
    }
};

/** Whether a record can be loaded right now. The library itself only knows whether the SOURCE
    vanished (`missing`); whether the plug-in a preset targets is installed is the catalogue's
    business and the service's to answer, so `availableOnly` asks through this rather than
    guessing. Defaults to "the source is still there", which is all a pure test can know. */
/** Is this record recent, as of `nowMs`? Pure and total, the way `pruneLibraryVersions` is pure,
    because "recent" is a rule worth testing without owning a clock.

    `withinDays` of zero is off and everything passes. A record with no `addedAtMs` never passes a
    live filter: an unknown arrival is not a recent one, which is the same rule the measured ranges
    already follow where an unknown brightness is not a dark one. A record stamped in the future —
    a clock that moved, a file copied from a machine set wrong — counts as recent rather than
    being hidden, since the alternative is a sound that has silently fallen out of every view. */
bool recordAddedWithin (const LibraryRecord& record, int withinDays, std::int64_t nowMs);

using LibraryAvailability = std::function<bool (const LibraryRecord&)>;

/** A saved query — the browser's "smart collection". The rail runs it fresh every time, so a
    record joins one by matching rather than by being filed, and nothing has to be re-filed when
    a sound is retagged. Static collections are the other kind and already exist: they are the
    `collections` list on a record's user block. */
struct SmartCollection
{
    std::string collectionId;   // stable, minted once
    std::string name;
    LibraryQuery query;
};

// -- what changed, for the store -----------------------------------------------------------------
//
// A click changes one field of one record, and the store should write exactly that: not the
// record, and certainly not the library. So every mutator on Library notes WHAT it changed, in
// groups that match the database's columns, and LibraryStore turns the journal into row updates.
//
// The groups are finest where two CONspire processes are likely to touch one record at once. The
// standalone and the plug-in in a DAW share a library, and the case that matters is one of them
// favouriting a sound while the other auditions it. The favourite is a `favourite` change, the
// audition a usage delta, and neither writes over the other. Usage is kept as a DELTA for the same
// reason: two processes each adding one must make two, which writing an absolute count cannot do.

class LibraryStore;

struct LibraryChanges
{
    enum Field : std::uint32_t
    {
        created     = 1u << 0,   // the row is new: write all of it
        identity    = 1u << 1,   // what the source says: type, names, locator, fingerprint, factory,
                                 // the rack manifest, the class id, branchedFrom and addedAtMs
        missing     = 1u << 2,
        hidden      = 1u << 3,
        sonic       = 1u << 4,   // the measurement, the fingerprint it was taken of, the refusal
        state       = 1u << 5,   // the current state blob and every version
        parts       = 1u << 6,
        favourite   = 1u << 7,
        rating      = 1u << 8,
        notes       = 1u << 9,
        tags        = 1u << 10,
        collections = 1u << 11,

        user       = favourite | rating | notes | tags | collections,
        everything = identity | missing | hidden | sonic | state | parts | user
    };

    struct Usage
    {
        int loads = 0;
        int auditions = 0;
        std::int64_t lastLoadedAtMs = 0;
    };

    std::map<std::string, std::uint32_t> records;   // recordId -> Field bits
    std::map<std::string, Usage> usage;            // recordId -> counts to ADD
    std::set<std::string> removedRecords;
    std::set<std::string> smartCollections;        // added or replaced
    std::set<std::string> removedSmartCollections;

    bool isEmpty() const;

    /** Folds `later` in on top of this journal. The store uses it to put back a journal it could not
        write beneath whatever changed while it was trying, so a busy database delays a change and
        never drops it. */
    void absorb (LibraryChanges later);
};

class Library
{
public:
    const std::vector<LibraryRecord>& allRecords() const      { return records; }

    /** Read-only on purpose. A record is changed through the mutators below or through `edit`, so
        that the journal hears about it: a change the journal never saw is never saved. */
    const LibraryRecord* find (const std::string& recordId) const;

    /** The record, to change in place. `fields` says what the caller is about to change (a
        LibraryChanges::Field mask), and only that is written. The default is everything except the
        usage counts, which is always correct and only costs a wider write; the counts move through
        `noteRecordUsed` alone, because they are deltas. */
    LibraryRecord* edit (const std::string& recordId,
                         std::uint32_t fields = LibraryChanges::everything);

    /** Adds a CONspire-captured record (user preset or rack capture): minted id, never
        touched by vendor rescans. Returns the new record id. */
    std::string addCapturedRecord (LibraryRecord record);

    /** Adds a record under the id it already has: one carried in a show from another library,
        which the show's rack refers to by that id. Refuses (false) an id this library already
        holds, because the record here is that one, or a later save of it. */
    bool adoptRecord (LibraryRecord record);

    bool removeRecord (const std::string& recordId);

    /** Merges one vendor source's freshly scanned records (all of one sourceType). Identity
        matches — same fingerprint, or same sourceLocator when the content changed — keep the
        existing record's id and user block and refresh the vendor-derived fields. Vendor
        records of this sourceType that the scan no longer found are marked missing, never
        deleted; a record that reappears clears the flag. Captured records are untouched.
        A non-empty locatorScope confines the whole merge — matching and missing-marking —
        to records whose sourceLocator starts with it, so one plug-in's program list can be
        refreshed without another plug-in's list being declared missing. */
    void mergeVendorScan (const std::string& sourceType, std::vector<LibraryRecord> scanned,
                          const std::string& locatorScope = {});

    /** Updates only the user block of a record. */
    bool setUserMetadata (const std::string& recordId, const LibraryRecord::UserMetadata& user);

    /** Records that a record was reached for. `audition` counts a browse rather than a use —
        see the counters on LibraryRecord for why the two are never one number. Returns false
        for an unknown record, so a caller can tell a miss from a count. */
    bool noteRecordUsed (const std::string& recordId, bool audition, std::int64_t nowMs);

    /** Folds a record out of sight, or brings it back. Not a delete: the row stays, keeps its
        id and its curation, and survives the next vendor scan (see `mergeVendorScan`). That is
        the whole point — deleting a vendor record only lasts until the file is found again. */
    bool setRecordHidden (const std::string& recordId, bool hidden);

    const std::vector<SmartCollection>& allSmartCollections() const { return smartCollections; }

    /** Adds a saved query, or replaces one by id when the id is already known. An empty id is
        minted. Returns the id either way. */
    std::string putSmartCollection (SmartCollection collection);

    bool removeSmartCollection (const std::string& collectionId);

    /** How a load ended, because the three outcomes are not interchangeable.
     *
     *  `absent` is a first run: there is no index yet and an empty library IS the truth.
     *  `unreadable` is the dangerous one — a file exists and could not be read or parsed. It
     *  must never be treated as `absent`, because the next save would then write an empty
     *  index over somebody's favourites, ratings, notes and captured presets, and no user
     *  action anywhere said to delete them. */
    enum class LoadResult { loaded, absent, unreadable };

    /** Why the most recent JSON save failed. `statesNotLoaded`: a version's state is still on disk
        (see LibraryVersion::stateLoaded), and writing the JSON would write it as empty.
        LibraryStore::loadVersionStates first. */
    enum class SaveFailure { none, unreadableSource, statesNotLoaded, writeFailed };

    // -- the JSON form ---------------------------------------------------------------------------
    //
    // How the library was stored before LibraryStore, and still what an old library.json is
    // imported from and what an export writes. The service never saves through these.

    /** Reads a JSON library, replacing whatever this object held (the journal included: what
        was read is what is stored). An `unreadable` result BLOCKS `saveTo` (see `savesBlocked`)
        so the unreadable file cannot be overwritten by the emptiness that failing to read it
        produced. */
    LoadResult loadFrom (const fs::path& file);

    /** Writes the JSON form, compact, atomically, and answers whether the bytes landed. Refuses,
        returning false without touching the file, while saves are blocked. */
    bool saveTo (const fs::path& file) const;

    SaveFailure lastSaveFailure() const                      { return saveFailure; }

    /** True when the last `loadFrom` found a file it could not read. */
    bool savesBlocked() const                                 { return saveBlocked; }

    /** Lifts the block, once the caller has moved the unreadable file aside
        (`quarantineUnreadableLibrary`) so that writing a fresh one loses nothing. */
    void allowSaves()                                         { saveBlocked = false; }

    cv::Value toVar() const;
    static Library fromVar (const cv::Value& stored);

    // -- the journal -----------------------------------------------------------------------------

    bool hasPendingChanges() const                            { return ! changes.isEmpty(); }
    const LibraryChanges& pendingChanges() const              { return changes; }

    /** Hands the journal over and starts a new one. */
    LibraryChanges takePendingChanges();

    /** Puts back a journal that could not be written, beneath anything changed since. */
    void restorePendingChanges (LibraryChanges unwritten);

private:
    friend class LibraryStore;   // applies what other processes wrote without journalling it

    void noteChanged (const std::string& recordId, std::uint32_t fields);

    std::vector<LibraryRecord> records;
    std::vector<SmartCollection> smartCollections;
    LibraryChanges changes;
    bool saveBlocked = false;
    mutable SaveFailure saveFailure = SaveFailure::none;
};

/** Moves an unreadable index aside, and returns where it went (or an empty File if it could
    not be moved). Kept rather than deleted: the bytes are the only copy of that curation, and
    a file somebody can send us beats one we tidied away. The name is unique, so a second bad
    start does not overwrite the evidence from the first. */
fs::path quarantineUnreadableLibrary (const fs::path& file);

/** Case-insensitive text search over name, instrument, manufacturer, category and user tags,
    with optional type filter (""=all). Pure; the WebView and the hardware browse the same
    way (baseline §18.6.10). The LibraryQuery overload below is the same search with the
    facets, the exclusions and the availability hook; this one is it with only two of them. */
std::vector<const LibraryRecord*> searchLibrary (const Library& library,
                                                 const std::string& query,
                                                 const std::string& type = {});

/** Everything the query keeps, in the query's `sort` order (library order when it names none). */
std::vector<const LibraryRecord*> searchLibrary (const Library& library,
                                                 const LibraryQuery& query,
                                                 const LibraryAvailability& isAvailable = {});

/** Puts results in the order `key` names (see LibraryQuery::sort), ascending unless
    `descending`. Ties go by name, then library order. A record with no value for the key (never
    loaded, never rated, no arrival time, not measured) goes last in either direction: an unknown
    is not the smallest value, and "brightest first" should not open on sounds nobody has heard. */
void sortLibraryResults (std::vector<const LibraryRecord*>& results, const std::string& key,
                         bool descending);

/** One sound in a family, as `recordFamily` found it. */
struct FamilyNode
{
    std::string recordId;
    std::string name;
    std::string parentRecordId;   // empty at the root of what could be found
    int depth = 0;                 // 0 at that root
};

/** Everything that descends from a record's topmost findable ancestor, the record included. */
struct RecordFamily
{
    std::string rootRecordId;
    std::vector<FamilyNode> nodes; // root first, then breadth-first: a parent always precedes
                                   // its children, so a tree can be drawn in one pass
    bool truncated = false;        // a cap was hit and the family is larger than this
};

/** Walk a record's ancestry to its root, then everything descending from that root.

    THE CAPS ARE NOT DECORATION. `branchedFromRecordId` cannot cycle by any path the program
    offers — a branch always points at a record that already exists — but a library file is a
    file, and a hand-edited or half-written one can say anything. A walk that trusted the data
    would hang the message thread. So both directions carry a visited set, and both are bounded.

    A parent id naming a record that is no longer there stops the climb: that record is the root
    of what can be FOUND, which is the honest answer, and the UI shows it as the top rather than
    claiming an ancestor it cannot name.

    `truncated` says a cap was reached, so a caller can say "and more" instead of implying the
    family ends where the list does. */
RecordFamily recordFamily (const Library& library, const std::string& recordId,
                           int maxNodes = 200, int maxDepth = 64);

struct LibraryFacetValue
{
    std::string value;
    int count = 0;
    bool selected = false;   // in the facet's include list
    bool excluded = false;   // in its exclude list
};

/** One list per facet, ordered by count descending then value, with a selected or excluded
    value always present even when nothing would match it — a chip you cannot see is a filter
    you cannot take off. */
struct LibraryFacets
{
    std::vector<LibraryFacetValue> types, categories, tags, instruments, manufacturers, sources;
};

LibraryFacets libraryFacets (const Library& library, const LibraryQuery& query,
                             const LibraryAvailability& isAvailable = {});

cv::Value libraryQueryToVar (const LibraryQuery& query);
LibraryQuery libraryQueryFromVar (const cv::Value& stored);

/** A set of records that are the same sound. Folding these is the single most-asked-for thing
    about a big preset library, and the reason it is worth being careful: forty plug-ins each
    shipping an "Init" is forty DIFFERENT sounds with one name, and folding those would lose
    thirty-nine of them. So a set is only ever

      - the same bytes: identical, non-empty `fingerprint` — certainly one file, copied; or
      - the same name, the same target plug-in, and a measured distance under `tolerance` —
        the same preset saved twice, edited trivially or re-exported.

    Two records from different plug-ins are never folded, however alike they measure. */
struct LibraryDuplicateSet
{
    std::string keyRecordId;      // the one to keep: whichever carries user metadata
    std::vector<std::string> recordIds;   // every member, the key included
    bool identical = false;        // matched on fingerprint rather than on measurement
};

std::vector<LibraryDuplicateSet> libraryDuplicates (const Library& library,
                                                    float tolerance = 0.04f);

/** What folding a duplicate set would do, worked out without doing it.

    The curation of every member gathered onto one record: tags and collections unioned, the
    highest rating taken, favourite if ANY member is, and notes concatenated with the name of the
    sound each came from — because a note is somebody's sentence and losing whose it was makes it
    useless.

    `keyRecordId` decides the survivor and `libraryDuplicates` has already chosen it by how much
    metadata each member carries, so this does not second-guess it.

    Pure, so the rule can be tested without a library to mutate. */
LibraryRecord::UserMetadata mergedDuplicateMetadata (const Library& library,
                                                     const LibraryDuplicateSet& set);

/** One candidate, and how close it is. */
struct SoundMatch
{
    const LibraryRecord* record = nullptr;
    float distance = 1.0f;
};

/** The closest measured sounds to a profile, nearest first. Unmeasured records are never
    offered — an unmeasured profile is maximally far from everything, which is the honest answer
    rather than a false match — and `excludeRecordId` keeps a sound off its own list.

    This one function is three features: "sounds like" in the inspector, the nearest dot on the
    map, and the substitute for a plug-in you no longer have. They differ only in what they ask
    about and how the answer is drawn. */
std::vector<SoundMatch> nearestSounds (const Library& library, const SonicProfile& to, int count,
                                       const LibraryAvailability& isAvailable = {},
                                       const std::string& excludeRecordId = {}, bool includeDynamics = true);

/** The average of what has actually been reached for — the shape of somebody's taste, as far as
    the library can see it.

    Weighted by how often each record was loaded, because a sound played fifty times says more
    about a habit than one played once. Only measured records with a load on them count; an
    unmeasured one has no profile to average.

    Returns an UNMEASURED profile when there are fewer than `minimumRecords` to go on, and the
    caller must treat that as "not enough yet" rather than as a centre. Three loads of one pad is
    not a taste, and a recommendation built on it would be confident nonsense — which is the one
    outcome that would make people stop trusting the feature. */
SonicProfile habitualProfile (const Library& library, int minimumRecords = 5);

/** What you own and have never played, nearest first to what you actually reach for.

    The whole point of the second half: "you have 12,000 presets and have played 40" is a
    statistic somebody feels bad about and does nothing with. "Here are twenty you have never
    opened that sound like the ones you keep loading" is a recommendation.

    Empty when `habitualProfile` has nothing to go on, and empty is the honest answer then. */
std::vector<SoundMatch> unplayedLikeHabits (const Library& library, int count,
                                            const LibraryAvailability& isAvailable = {},
                                            int minimumRecords = 5);


// -- the .vstpreset container ------------------------------------------------------------------
// Steinberg's preset file: 'VST3' magic, a version word, the 32-character ASCII class id of
// the plug-in the preset belongs to, then chunked data the plug-in itself understands. The
// header is all the library needs for indexing — application goes through the format's own
// loader at load time, which re-validates everything.

struct VstPresetHeader
{
    bool valid = false;
    std::string classIdHex;   // 32 uppercase hex characters
};

VstPresetHeader parseVstPresetHeader (const void* data, size_t size);


// -- why a sound could not be heard ------------------------------------------------------------
//
// `sonicRefusal` above is a sentence written for a person, and three of the sentences that reach
// it end with the record's own name, so the strings cannot be grouped as they stand. They still
// fall into four classes, and the classes matter because they take DIFFERENT ACTIONS:
//
//   crashed      the plug-in died or hung while playing this one. Transient; asking again is
//                exactly the right thing to do, and is the only way back to a sound the
//                auditioner has stopped offering.
//   unreadable   the state could not be decoded or is damaged. Asking again fails identically,
//                every time, because nothing about the bytes will have changed.
//   mismatch     the plug-in would not take this preset, or no longer has that program. The
//                preset does not fit this build of this plug-in; retrying changes nothing until
//                the plug-in does.
//   unsupported  this build cannot load that kind of preset at all. Nothing the user can do.
//
// Without the split, one "measure everything again" button is offered for all of them and
// re-runs hundreds of sounds that cannot possibly succeed.
//
// THE MATCHING IS BY PREFIX and that is a deliberate, stated weakness: the producing strings
// live in InstrumentHostService::applyStateBlob and ::applyRecordState, ScannerWorkerMain's
// applyState, and SonicAnalysisWorker's timeout/crash branch. Edit one of those without editing
// the table below and its sounds become `other` — visible as a row rather than silently
// miscounted, which is why `other` exists instead of a fallback into one of the four. The
// alternative is a cause code carried from each site through the finding, the worker's
// marshalling and the record; worth doing if these strings ever start moving.

enum class RefusalCause { crashed, unreadable, mismatch, unsupported, other };

/** Classify one `sonicRefusal` sentence. Empty is `other`, as is anything unrecognised. */
RefusalCause refusalCause (const std::string& refusal);

/** The stable wire name for a cause — what the browser receives and groups on. */
std::string refusalCauseId (RefusalCause cause);

} // namespace conspire::host
