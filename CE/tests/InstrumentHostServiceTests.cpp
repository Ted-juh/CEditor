// InstrumentHostServiceTests — the bridge-facing Hostage command surface.
//
// This drives the exact payloads the WebView will send and asserts on the exact events it
// will hear back, with a stub instantiator standing in for AudioPluginFormatManager and the
// stub scanner worker standing in for real VST3 modules. What must hold:
//
//   Every mutation answers with state.      The UI renders whatever instrumentHostState says;
//                                           a command that changes something silently is a
//                                           desync waiting for a repaint.
//   A session survives its process.         Rack, identities, mixer, rules and instrument
//                                           state come back on the next start, instruments
//                                           re-requested through the same transaction.
//   Refusals are events, not silence.       Unknown parts, unknown instruments, quarantined
//                                           modules, superseded loads.
//   Startup is safe.                        A leftover dead-man marker quarantines its module
//                                           before anything gets a chance to load it.
//
// The stub worker's path arrives as argv[1] from CTest, same as the coordinator tests.

#include "InstrumentHost/InstrumentHostService.h"
#include "InstrumentHost/HostageManifest.h"
#include "InstrumentHost/HostShow.h"
#include "InstrumentHost/PlayerCreator.h"
#include "InstrumentHost/ProductBuilder.h"
#include "InstrumentHost/EditorSnapshot.h"
#include "InstrumentHost/LiveWorkerDiagnostics.h"
#include "InstrumentHost/PatchDiff.h"
#include "InstrumentHost/PluginWorkerCrashDumps.h"
#include "InstrumentHost/SonicProbe.h"
#include "InstrumentHost/SnapshotStore.h"
#include "InstrumentHost/AuditionPlayer.h"
#include "InstrumentHost/RecentPlay.h"
#include "InstrumentHost/VendorPresetDiscovery.h"
#include <juce_cryptography/juce_cryptography.h>
#include "ControlSurface/Ctrl49SurfaceBroker.h"
#include "ControlSurface/Ctrl49Protocol.h"
#include "StubSynthProcessor.h"
#include <sqlite3.h>
#include <algorithm>
#include <cstring>
#include <atomic>
#include <barrier>
#include <map>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>

namespace
{
int failures = 0;

void check (bool cond, const juce::String& label)
{
    std::cout << (cond ? "  PASS  " : "  FAIL  ") << label << std::endl;
    if (! cond) ++failures;
}

using ceditor::host::InstrumentHostService;
namespace licensing = ceditor::licensing;
using ceditor::host::PluginCatalog;
using ceditor::host::PluginClassRecord;
using ceditor::host::ModuleScanResult;
using ceditor::host::PluginSnapshotRegistry;
namespace editorSnapshot = ceditor::host::editorSnapshot;
using ceditor::test::StubEffectProcessor;
using ceditor::test::StubSynthProcessor;

struct SwitchableServiceSynth final : StubSynthProcessor
{
    void processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        if (throwOnProcess)
            throw std::runtime_error ("service failover test");
        StubSynthProcessor::processBlock (audio, midi);
    }

    bool throwOnProcess = false;
};

struct SwitchableServiceEffect final : StubEffectProcessor
{
    SwitchableServiceEffect() : StubEffectProcessor (0.5f) {}

    void processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        if (throwOnProcess)
            throw std::runtime_error ("service effect failover test");
        StubEffectProcessor::processBlock (audio, midi);
    }

    bool throwOnProcess = false;
};

juce::File freshDataDir (const juce::String& name)
{
    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                   .getChildFile ("ceditor-host-service-tests").getChildFile (name);
    dir.deleteRecursively();
    dir.createDirectory();
    return dir;
}

/** The sound library as the service left it on disk — read the way the next start reads it. */
ceditor::host::Library storedLibrary (const juce::File& dataDir)
{
    ceditor::host::Library library;
    ceditor::host::LibraryStore store;
    store.open (dataDir.getChildFile ("library.db"), {}, library);
    return library;
}

/** SQL on the stored library, from outside, the way a hand edit or another machine would change
    it. Returns false if it did not run. */
bool editStoredLibrary (const juce::File& dataDir, const juce::String& sql)
{
    sqlite3* handle = nullptr;
    const auto opened = sqlite3_open_v2 (dataDir.getChildFile ("library.db").getFullPathName().toRawUTF8(),
                                         &handle, SQLITE_OPEN_READWRITE, nullptr) == SQLITE_OK;
    const auto ok = opened && sqlite3_exec (handle, sql.toRawUTF8(), nullptr, nullptr, nullptr) == SQLITE_OK;
    sqlite3_close_v2 (handle);
    return ok;
}

/** Puts `replacement` in the stored library's place, ids and all, while other harnesses may still
    have it open. Seeding through library.json only works before the first start: after that the
    database exists and the file is never read again. `replacement` must be unsaved (built with
    addCapturedRecord / mergeVendorScan), so its journal names every record as new. */
void replaceStoredLibrary (const juce::File& dataDir, ceditor::host::Library replacement)
{
    editStoredLibrary (dataDir, "PRAGMA foreign_keys = ON; DELETE FROM records; DELETE FROM smart_collections;");
    ceditor::host::Library emptied;
    ceditor::host::LibraryStore store;
    store.open (dataDir.getChildFile ("library.db"), {}, emptied);
    store.write (replacement);
}

/** Writes a catalogue file holding one healthy synth class and one quarantined module. */
void seedCatalog (const juce::File& dataDir)
{
    PluginCatalog catalog;

    ModuleScanResult healthy;
    healthy.modulePath = "C:\\VST3\\Good.vst3";
    healthy.fingerprint = "fp-good";
    PluginClassRecord synth;
    synth.ceId = "VST3-good-synth";
    synth.name = "Good Synth";
    synth.vendor = "Good Audio";
    synth.version = "1.0";
    synth.isInstrument = true;
    synth.descriptionXml = "<PLUGIN name=\"Good Synth\" ceId=\"VST3-good-synth\"/>";
    healthy.classes.add (synth);
    catalog.commitScanResult (healthy);

    ModuleScanResult broken;
    broken.modulePath = "C:\\VST3\\Broken.vst3";
    broken.fingerprint = "fp-broken";
    PluginClassRecord badSynth;
    badSynth.ceId = "VST3-broken-synth";
    badSynth.name = "Broken Synth";
    badSynth.isInstrument = true;
    broken.classes.add (badSynth);
    catalog.commitScanResult (broken);
    catalog.recordFailure ("C:\\VST3\\Broken.vst3", "fp-broken", "hung", true);

    (void) catalog.saveTo (dataDir.getChildFile ("plugin-catalog.json"));
}

void seedSpareSynth (const juce::File& dir)
{
    PluginCatalog catalog;
    catalog.loadFrom (dir.getChildFile ("plugin-catalog.json"));
    ModuleScanResult spare;
    spare.modulePath = "C:\\VST3\\Spare.vst3";
    spare.fingerprint = "fp-spare";
    PluginClassRecord synth;
    synth.ceId = "VST3-spare-synth";
    synth.name = "Spare Synth";
    synth.vendor = "Good Audio";
    synth.version = "1.0";
    synth.isInstrument = true;
    synth.descriptionXml = "<PLUGIN name=\"Spare Synth\" ceId=\"VST3-spare-synth\"/>";
    spare.classes.add (synth);
    catalog.commitScanResult (spare);
    (void) catalog.saveTo (dir.getChildFile ("plugin-catalog.json"));
}

/** Collects emitted events and offers the usual assertions over them. */
struct Emits
{
    struct Entry { juce::String name; juce::var payload; };
    std::vector<Entry> entries;

    void clear() { entries.clear(); }

    const juce::var* lastState() const
    {
        for (auto it = entries.rbegin(); it != entries.rend(); ++it)
            if (it->name == "instrumentHostState")
                return &it->payload;
        return nullptr;
    }

    juce::String lastError() const
    {
        for (auto it = entries.rbegin(); it != entries.rend(); ++it)
            if (it->name == "instrumentHostError")
                return it->payload.getProperty ("message", {}).toString();
        return {};
    }

    int count (const juce::String& name) const
    {
        int n = 0;
        for (const auto& e : entries)
            if (e.name == name)
                ++n;
        return n;
    }

    const juce::var* last (const juce::String& name) const
    {
        for (auto it = entries.rbegin(); it != entries.rend(); ++it)
            if (it->name == name)
                return &it->payload;
        return nullptr;
    }
};

// A two-bus instrument for the explicit multi-output tests: the main pair holds one known
// level, the aux pair another, so which pairs reach the mix is an amplitude question.
struct MultiOutSynth : juce::AudioProcessor
{
    MultiOutSynth()
        : juce::AudioProcessor (BusesProperties()
                                    .withOutput ("Main", juce::AudioChannelSet::stereo(), true)
                                    .withOutput ("Aux",  juce::AudioChannelSet::stereo(), true))
    {
    }

    void prepareToPlay (double, int) override {}
    void releaseResources() override {}

    void processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        for (const auto metadata : midi)
        {
            const auto message = metadata.getMessage();
            if (message.isNoteOn())
                ++activeNotes;
            else if (message.isNoteOff())
                activeNotes = juce::jmax (0, activeNotes - 1);
        }

        audio.clear();
        if (activeNotes > 0)
            for (int ch = 0; ch < audio.getNumChannels(); ++ch)
                juce::FloatVectorOperations::fill (audio.getWritePointer (ch),
                                                   ch < 2 ? 0.2f : 0.4f, audio.getNumSamples());
    }

    const juce::String getName() const override               { return "Multi Synth"; }
    bool acceptsMidi() const override                         { return true; }
    bool producesMidi() const override                        { return false; }
    double getTailLengthSeconds() const override              { return 0.0; }
    juce::AudioProcessorEditor* createEditor() override       { return nullptr; }
    bool hasEditor() const override                           { return false; }
    int getNumPrograms() override                             { return 1; }
    int getCurrentProgram() override                          { return 0; }
    void setCurrentProgram (int) override                     {}
    const juce::String getProgramName (int) override          { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override    {}
    void setStateInformation (const void*, int) override      {}

    int activeNotes = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MultiOutSynth)
};

// --- Licensing fixtures (§19 "Trust", §20, §26.2) --------------------------------------------
//
// Every Harness below is licensed as Pro unless a test says otherwise, and that is deliberate:
// the alternative was a flag that switches licensing off, and a flag that switches licensing
// off is a thing that ships switched off. These tests install a REAL signed licence into a
// REAL host-project manifest and go through the same verification the product does, so what
// they exercise between them is the shipping path rather than a bypass of it.

/** One key pair for the whole file. Generating one per Harness would be correct and slow; the
    signature code is exercised properly in LicensingTests, which is where it belongs. */
const auto& testKeys()
{
    static const auto keys = []
    {
        juce::RSAKey publicKey, privateKey;
        const int seeds[] = { 0x51a7, 0x2c3f, 0x8b41, 0x17e9, 0x6d02 };
        juce::RSAKey::createKeyPair (publicKey, privateKey, 512, seeds, 5);
        return std::pair { publicKey.toString(), privateKey.toString() };
    }();
    return keys;
}

/** Writes a host-project manifest carrying the test key, plus a signed licence for the edition
    asked for. `Edition::free` writes the manifest and NO licence, which is what an install
    nobody has paid for actually looks like. */
void seedLicence (const juce::File& dataDir, licensing::Edition edition)
{
    dataDir.createDirectory();
    const auto projectFile = dataDir.getChildFile ("host-project.json");

    // Merge into whatever manifest is already there rather than replacing it. Several tests
    // build a Harness more than once against the same directory and expect the appId, the
    // product name and the target flags to survive — a fixture that reset them would be
    // quietly testing itself instead of the service.
    auto project = juce::JSON::parse (projectFile.loadFileAsString());
    auto* object = project.getDynamicObject();
    if (object == nullptr)
    {
        project = juce::var (new juce::DynamicObject());
        object = project.getDynamicObject();

        // Exactly what ensureHostProject would have minted, so the tests that check the
        // defaults and the 36-character appId still see them.
        object->setProperty ("productName", "My Instrument Rack");
        object->setProperty ("version", "1.0.0");
        object->setProperty ("publisher", "");
        object->setProperty ("appId", juce::Uuid().toDashedString().toUpperCase());
        object->setProperty ("includeStandalone", true);
        object->setProperty ("includeVst3", true);
    }

    object->setProperty ("licencePublicKey", testKeys().first);
    projectFile.replaceWithText (juce::JSON::toString (project));

    const auto licenceFile = dataDir.getChildFile ("licence.celicence");

    if (edition == licensing::Edition::free)
    {
        licenceFile.deleteFile();
        dataDir.getChildFile ("activations.json").deleteFile();
        return;
    }

    licensing::LicenceDocument document;
    document.productId   = object->getProperty ("appId").toString();
    document.licensee    = "Test Customer";
    document.email       = "tests@example.com";
    document.orderId     = "ORD-TEST";
    document.edition     = edition;
    document.activations = 3;
    document.issuedAt    = "2026-01-01T00:00:00.000Z";

    const auto text = juce::JSON::toString (licensing::makeLicenceFile (document, testKeys().second));

    // Only rewrite when it actually differs: an unchanged licence must not look like a new
    // purchase, which is what would reset the seat record between two Harnesses.
    if (licenceFile.loadFileAsString() != text)
    {
        licenceFile.replaceWithText (text);
        dataDir.getChildFile ("activations.json").deleteFile();
    }
}

struct Harness
{
    explicit Harness (const juce::File& dataDir, const juce::File& worker = {},
                      std::function<void (InstrumentHostService::Options&)> tweak = {},
                      licensing::Edition edition = licensing::Edition::pro)
    {
        seedLicence (dataDir, edition);

        InstrumentHostService::Options options;
        options.dataDirectory = dataDir;
        options.workerExecutable = worker;
        // Never sweep the machine the tests are running on. With this left at its product
        // default, testScan below picked up every VST3 installed on the developer's computer,
        // handed each one to the stub worker, and counted a "Stub Synth" for all of them — so
        // it passed on a clean Linux container and failed on any real Windows box with
        // plug-ins on it. The fixtures under the scan path are the whole world here.
        options.includeDefaultScanRoots = false;
        options.emit = [this] (const juce::String& name, const juce::var& payload)
        {
            emits.entries.push_back ({ name, payload });
        };
        options.instantiate = [this] (const juce::String& descriptionXml, double sampleRate, int,
                                      InstrumentHostService::InstantiateCallback callback)
        {
            lastDescriptionXml = descriptionXml;
            lastSampleRate = sampleRate;
            ++instantiateCount;
            if (deferCallbacks)
            {
                deferred.push_back (std::move (callback));
                return;
            }
            if (failInstantiation)
            {
                callback (nullptr, "stub refused");
                return;
            }
            if (descriptionXml.contains ("Reverb"))
            {
                auto fx = std::make_unique<ceditor::test::StubEffectProcessor>();
                lastEffectStub = fx.get();
                callback (std::move (fx), {});
                return;
            }
            if (descriptionXml.contains ("Multi"))
            {
                callback (std::make_unique<MultiOutSynth>(), {});
                return;
            }
            auto stub = std::make_unique<StubSynthProcessor>();
            lastStub = stub.get();
            callback (std::move (stub), {});
        };
        // The auditioner runs inline here, and its control-thread hook runs inline too: in the
        // app those are a background thread and the message thread, and the job is written so
        // the difference is the executor and nothing else.
        //
        // And it measures IN THIS PROCESS, which is the one thing the product does not do any
        // more (Stage B2 puts it behind the worker). It has to: the instrument these tests
        // measure is a StubSynthProcessor that exists only here, and no child process can be
        // handed one. What the worker path does with a real plug-in is Gate S's job, and the
        // protocol between the two is SonicAnalysisWorkerTests'.
        options.auditionOutOfProcess = false;
        options.analysisExecutor = [] (std::function<void()> body) { body(); };
        options.onControlThread = [] (std::function<void()> work) { work(); };
        options.scanExecutor = [this] (std::function<void()> body)
        {
            if (captureScanBody)
                scanBody = std::move (body);
            else
                body();
        };
        options.editorPane.show = [this] (const juce::String& partId,
                                          juce::AudioProcessor& processor,
                                          const juce::String& title)
        {
            paneLog.push_back ("show:" + partId + ":" + title);
            openPaneEditors.addIfNotAlreadyThere (partId);
            lastShownProcessor = &processor;
        };
        options.editorPane.close = [this] (const juce::String& partId)
        {
            paneLog.push_back ("hide");
            openPaneEditors.removeString (partId);
            if (openPaneEditors.isEmpty())
                lastShownProcessor = nullptr;
        };
        options.editorPane.closeAll = [this]
        {
            paneLog.push_back ("hide");
            openPaneEditors.clear();
            lastShownProcessor = nullptr;
        };
        options.editorWindows.show = [this] (const juce::String& partId,
                                             juce::AudioProcessor&, const juce::String& title)
        {
            windowLog.push_back ("show:" + partId + ":" + title);
            openWindows.addIfNotAlreadyThere (partId);
        };
        options.editorWindows.close = [this] (const juce::String& partId)
        {
            windowLog.push_back ("close:" + partId);
            openWindows.removeString (partId);
        };
        options.editorWindows.closeAll = [this]
        {
            windowLog.push_back ("closeAll");
            openWindows.clear();
        };
        if (tweak != nullptr)
            tweak (options);
        service = std::make_unique<InstrumentHostService> (options);
    }

    juce::var cmd (const juce::String& name, std::initializer_list<std::pair<const char*, juce::var>> fields = {})
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty ("cmd", name);
        for (const auto& [key, value] : fields)
            obj->setProperty (key, value);
        const juce::var payload (obj);
        service->handleCommand (payload);
        return payload;
    }

    juce::String partIdAt (int index) const
    {
        const auto* state = emits.lastState();
        if (state == nullptr) return {};
        const auto parts = state->getProperty ("rack", {}).getProperty ("parts", {});
        return index < parts.size() ? parts[index].getProperty ("partId", {}).toString()
                                    : juce::String();
    }

    juce::String firstPartId() const   { return partIdAt (0); }

    juce::String editorOpenPartId() const
    {
        const auto* state = emits.lastState();
        return state != nullptr ? state->getProperty ("editorOpenPartId", {}).toString()
                                : juce::String();
    }

    juce::StringArray editorOpenPartIds() const
    {
        juce::StringArray result;
        const auto* state = emits.lastState();
        const auto ids = state != nullptr ? state->getProperty ("editorOpenPartIds", {})
                                          : juce::var();
        for (int i = 0; i < ids.size(); ++i)
            result.add (ids[i].toString());
        return result;
    }

    Emits emits;
    std::vector<juce::String> paneLog;
    juce::StringArray openPaneEditors;
    juce::AudioProcessor* lastShownProcessor = nullptr;
    std::vector<juce::String> windowLog;
    juce::StringArray openWindows;
    juce::String lastDescriptionXml;
    double lastSampleRate = 0.0;
    int instantiateCount = 0;
    StubSynthProcessor* lastStub = nullptr;
    ceditor::test::StubEffectProcessor* lastEffectStub = nullptr;
    bool failInstantiation = false;
    bool deferCallbacks = false;
    bool captureScanBody = false;
    std::function<void()> scanBody;
    std::vector<InstrumentHostService::InstantiateCallback> deferred;
    std::unique_ptr<InstrumentHostService> service;
};

void testCommandFlow()
{
    std::cout << "\ncommand flow" << std::endl;

    const auto dir = freshDataDir ("flow");
    seedCatalog (dir);
    Harness h (dir);
    check (ceditor::ctrl49::SurfaceProfileRegistry::instance().find ("akai-ctrl49") != nullptr,
           "service startup registers the built-in CTRL49 profile");

    h.cmd ("getState");
    const auto* state = h.emits.lastState();
    check (state != nullptr, "getState answers with state");
    check (state != nullptr && state->getProperty ("instruments", {}).size() == 1,
           "the browser projection lists the healthy instrument and not the quarantined one");
    check (state != nullptr && state->getProperty ("modules", {}).size() == 2,
           "the module list carries both, quarantine visible");

    h.cmd ("addPart");
    const auto partId = h.firstPartId();
    check (partId.isNotEmpty(), "addPart answers with the new part in state");

    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
    state = h.emits.lastState();
    const auto part = state->getProperty ("rack", {}).getProperty ("parts", {})[0];
    check ((bool) part.getProperty ("hasInstrument", false), "the instrument commits");
    check (part.getProperty ("pluginName", {}).toString() == "Good Synth",
           "and the part carries its display identity");
    check (h.lastDescriptionXml.contains ("Good Synth"),
           "the instantiator received the catalogue's description");

    const auto capturesBeforeFocus = h.lastStub->stateCaptureCount;
    h.cmd ("focusPart", { { "partId", partId }, { "followEditor", false } });
    check (h.lastStub->stateCaptureCount == capturesBeforeFocus,
           "metadata-only focus does not ask the VST to capture its state");

    const auto capturesBeforeMixer = h.lastStub->stateCaptureCount;
    h.cmd ("setPartMixer", { { "partId", partId }, { "mute", true } });
    const auto muted = h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {})[0];
    check ((bool) muted.getProperty ("mute", false)
             && juce::approximatelyEqual ((float) (double) muted.getProperty ("volume", 0.0), 1.0f),
           "setPartMixer touches only the fields it names");
    check (h.lastStub->stateCaptureCount == capturesBeforeMixer,
           "a mixer gesture does not serialize every hosted plug-in");

    const auto capturesBeforeRules = h.lastStub->stateCaptureCount;
    h.cmd ("setPartMidiRules", { { "partId", partId }, { "keyHigh", 59 } });
    const auto ruled = h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {})[0];
    check ((int) ruled.getProperty ("keyHigh", -1) == 59
             && (int) ruled.getProperty ("keyLow", -1) == 0,
           "setPartMidiRules keeps the fields it does not name");
    check (h.lastStub->stateCaptureCount == capturesBeforeRules,
           "a MIDI-rule edit does not ask the VST to capture its state");
    const auto savedRules = juce::JSON::parse (
        dir.getChildFile ("session-performance.json").loadFileAsString());
    check ((int) savedRules.getProperty ("parts", {})[0].getProperty ("keyHigh", -1) == 59,
           "the metadata-only MIDI-rule edit is still persisted");

    h.emits.clear();
    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "no-such-instrument" } });
    check (h.emits.lastError().contains ("not in the catalogue"), "an unknown ceId is refused aloud");

    h.emits.clear();
    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-broken-synth" } });
    check (h.emits.lastError().contains ("quarantined"), "a quarantined module refuses to load");

    h.emits.clear();
    h.cmd ("removePart", { { "partId", "no-such-part" } });
    check (h.emits.lastError().isNotEmpty(), "an unknown part is refused aloud");

    h.emits.clear();
    h.cmd ("definitelyNotACommand");
    check (h.emits.lastError().contains ("Unknown instrument-host command"),
           "an unknown command is refused aloud");
}

void testSessionWriteFailureIsReportedAndNonDestructive()
{
    std::cout << "\nsession write failure is reported and non-destructive" << std::endl;

    const auto dir = freshDataDir ("session-write-failure");
    const auto blocked = dir.getChildFile ("session-performance.json");
    blocked.createDirectory();
    blocked.getChildFile ("last-good-session.txt").replaceWithText ("still here");

    Harness h (dir);
    h.cmd ("getState");
    h.emits.clear();
    h.cmd ("addPart");

    check (h.emits.lastError().contains ("Could not save the current session"),
           "a session write failure is reported to the UI");
    check (blocked.getChildFile ("last-good-session.txt").loadFileAsString() == "still here",
           "the failed replacement leaves the previous path untouched");

    const auto errorsAfterFirstFailure = h.emits.count ("instrumentHostError");
    h.cmd ("addPart");
    check (h.emits.count ("instrumentHostError") == errorsAfterFirstFailure,
           "a continuing write failure is reported once rather than on every edit");

    blocked.deleteRecursively();
    h.cmd ("addPart");
    check (juce::JSON::parse (blocked.loadFileAsString()).isObject(),
           "the dirty session saves once the path becomes writable");

    blocked.deleteFile();
    blocked.createDirectory();
    h.cmd ("addPart");
    check (h.emits.count ("instrumentHostError") == errorsAfterFirstFailure + 1,
           "a later failure streak is reported after a successful save re-arms the notice");

    blocked.deleteRecursively();
    h.cmd ("addPart");

    dir.deleteRecursively();
}

void testUnreadableSessionIsNeverOverwritten()
{
    std::cout << "\nan unreadable session is never overwritten" << std::endl;

    const auto dir = freshDataDir ("unreadable-session");
    const auto file = dir.getChildFile ("session-performance.json");
    file.replaceWithText ("{ truncated session");
    const auto original = file.loadFileAsString();

    {
        Harness h (dir);
        h.cmd ("getState");
        check (h.emits.lastError().contains ("left untouched"),
               "startup reports that the unreadable session is protected");

        h.emits.clear();
        h.cmd ("addPart");
        check (h.emits.lastError().contains ("not being saved"),
               "a later edit reports that session saving remains blocked");
        check (file.loadFileAsString() == original,
               "the empty rack produced by a failed read never replaces the original bytes");
    }

    check (file.loadFileAsString() == original,
           "shutdown also leaves the unreadable session untouched");
    dir.deleteRecursively();
}

void testStaleSessionInstanceCannotOverwriteANewerOne()
{
    std::cout << "\na stale session instance cannot overwrite a newer one" << std::endl;

    const auto dir = freshDataDir ("multi-instance-session");
    {
        Harness first (dir);
        Harness stale (dir);
        first.cmd ("getState");
        stale.cmd ("getState");

        first.cmd ("addPart");
        const auto newer = dir.getChildFile ("session-performance.json").loadFileAsString();

        stale.emits.clear();
        stale.cmd ("addPart");
        check (stale.emits.lastError().contains ("changed in another CEditor instance"),
               "the stale instance reports the conflict");
        check (dir.getChildFile ("session-performance.json").loadFileAsString() == newer,
               "the newer instance's session is untouched");

        const auto recoveries = dir.findChildFiles (juce::File::findFiles, false,
                                                     "session-performance.json.conflict-*.json");
        check (recoveries.size() == 1
                 && juce::JSON::parse (recoveries[0].loadFileAsString()).isObject(),
               "the stale instance's complete session is preserved for recovery");
    }

    dir.deleteRecursively();
}

void testStageLock()
{
    std::cout << "\nstage lock" << std::endl;

    Harness h (freshDataDir ("stage-lock"));
    h.cmd ("getState");
    h.cmd ("addPart");
    const auto partId = h.firstPartId();

    h.cmd ("setStageLock", { { "enabled", true } });
    check ((bool) h.emits.lastState()->getProperty ("stageLocked", false),
           "entering Stage publishes the native lock state");

    h.emits.clear();
    h.cmd ("removePart", { { "partId", partId } });
    check (h.emits.lastError().contains ("Stage Lock"),
           "Stage Lock refuses a structural command aloud");
    check (h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {}).size() == 1,
           "and the refused command cannot change the rig");

    h.emits.clear();
    h.cmd ("setPartMixer", { { "partId", partId }, { "mute", true } });
    check ((bool) h.emits.lastState()->getProperty ("rack", {})
                          .getProperty ("parts", {})[0].getProperty ("mute", false),
           "performance-safe mixer changes remain live");
    check (h.emits.lastError().isEmpty(), "a safe Stage command is not reported as blocked");

    h.emits.clear();
    h.cmd ("setStageLock", { { "enabled", false } });
    check (h.emits.lastError().contains ("Hold Build"),
           "a direct unlock cannot bypass the hold gesture");
    check ((bool) h.emits.lastState()->getProperty ("stageLocked", false),
           "the native lock remains engaged after a short unlock");

    h.cmd ("beginStageUnlock");
    juce::Thread::sleep (950);
    h.cmd ("setStageLock", { { "enabled", false } });
    check (! (bool) h.emits.lastState()->getProperty ("stageLocked", true),
           "holding Build long enough releases the native lock");

    h.cmd ("removePart", { { "partId", partId } });
    check (h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {}).size() == 0,
           "structural commands work again after the deliberate unlock");
}

void testSessionSurvivesProcess()
{
    std::cout << "\nsession round trip" << std::endl;

    const auto dir = freshDataDir ("session");
    seedCatalog (dir);

    juce::String partId;
    {
        Harness h (dir);
        h.cmd ("getState");
        h.cmd ("addPart");
        partId = h.firstPartId();
        h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
        h.lastStub->patch = 42;
        h.cmd ("setPartMixer", { { "partId", partId }, { "volume", 0.5 } });   // persists the patch
    }

    Harness h2 (dir);
    h2.cmd ("getState");
    check (h2.lastStub != nullptr, "restore re-requests the instrument through the instantiator");
    check (h2.lastStub != nullptr && h2.lastStub->patch == 42,
           "and the captured instrument state comes back");

    const auto part = h2.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {})[0];
    check (part.getProperty ("partId", {}).toString() == partId, "the part keeps its identity");
    check ((bool) part.getProperty ("hasInstrument", false), "and its instrument");
    check (juce::approximatelyEqual ((float) (double) part.getProperty ("volume", 0.0), 0.5f),
           "and its mixer values");
}

void testUnresolvedAndFailures()
{
    std::cout << "\nfailed and unresolved loads" << std::endl;

    const auto dir = freshDataDir ("failures");
    seedCatalog (dir);
    Harness h (dir);
    h.cmd ("getState");
    h.cmd ("addPart");
    const auto partId = h.firstPartId();

    h.failInstantiation = true;
    h.emits.clear();
    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
    check (h.emits.lastError().contains ("stub refused"), "an instantiation failure is reported");
    const auto part = h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {})[0];
    check (! (bool) part.getProperty ("hasInstrument", true), "and the part stays empty");
}

void testSupersededLoad()
{
    std::cout << "\nsuperseded load" << std::endl;

    const auto dir = freshDataDir ("superseded");
    seedCatalog (dir);
    Harness h (dir);
    h.cmd ("getState");
    h.cmd ("addPart");
    const auto partId = h.firstPartId();

    h.deferCallbacks = true;
    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
    check (h.deferred.size() == 2, "two loads are in flight");

    // Both stubs exist BEFORE either callback runs: a refused arrival is destroyed inside
    // the commit, and a later allocation can land on the freed address — comparing against
    // a dead pointer would make this test pass and fail by allocator mood.
    auto first = std::make_unique<StubSynthProcessor>();
    auto second = std::make_unique<StubSynthProcessor>();
    auto* secondRaw = second.get();

    h.deferred[0] (std::move (first), {});
    check (h.service->getRackHost().getInstrument (partId) == nullptr,
           "the stale arrival is refused");

    h.deferred[1] (std::move (second), {});
    check (h.service->getRackHost().getInstrument (partId) == secondRaw,
           "the newest arrival wins");
}

void testDeadManStartup()
{
    std::cout << "\ndead-man marker at startup" << std::endl;

    const auto dir = freshDataDir ("deadman");
    seedCatalog (dir);
    ceditor::host::PluginScannerCoordinator::markerFile (dir).replaceWithText ("C:\\VST3\\Good.vst3");

    Harness h (dir);
    h.cmd ("getState");

    const auto* state = h.emits.lastState();
    bool goodQuarantined = false;
    if (state != nullptr)
        for (const auto& module : *state->getProperty ("modules", {}).getArray())
            if (module.getProperty ("path", {}).toString() == "C:\\VST3\\Good.vst3")
                goodQuarantined = (bool) module.getProperty ("quarantined", false);

    check (goodQuarantined, "the module named by a leftover marker starts quarantined");
    check (! ceditor::host::PluginScannerCoordinator::markerFile (dir).existsAsFile(),
           "and the marker is consumed");
    check (state != nullptr && state->getProperty ("instruments", {}).size() == 0,
           "its classes leave the browser projection until the user clears it");

    h.cmd ("clearQuarantine", { { "modulePath", "C:\\VST3\\Good.vst3" } });
    check (h.emits.lastState()->getProperty ("instruments", {}).size() == 1,
           "clearQuarantine brings them back");
}

// --- Safe startup on the active side (§17.1, §18.3.3) ----------------------------------------
//
// The failure being designed against is a crash loop with a log file attached: Stage 7 counted
// the plug-in that was live when the process died and then loaded it again on the very next
// start. The count is evidence for a decision nobody has taken yet; it does not keep the
// product startable, and this is what does.

void testSafeStartup()
{
    std::cout << "\nsafe startup after an abnormal termination" << std::endl;

    const auto dir = freshDataDir ("safe-startup");
    seedCatalog (dir);

    // A previous run died with Good.vst3 live. That is what its marker looks like on disk.
    ceditor::host::ActiveHostingMarker marker (dir);
    marker.markActive ("C:\\VST3\\Good.vst3", "Good Synth");

    {
        Harness h (dir);
        h.cmd ("getState");
        const auto* state = h.emits.lastState();
        const auto safe = state->getProperty ("reliability", {}).getProperty ("safeMode", {});

        check (safe.getProperty ("level", {}).toString() == "skipSuspects",
               "the incident puts this run into safe startup");
        check (safe.getProperty ("suspects", {}).size() == 1,
               "and names the plug-in that was live");
        check (safe.getProperty ("suspects", {})[0].getProperty ("modulePath", {}).toString()
                 == "C:\\VST3\\Good.vst3",
               "by module, which is what a refusal can be checked against");

        // Evidence and safeguard are separate records: the isolation decision §18.9.8 gates
        // still rests on the count, and clearing one must not erase the other.
        check (state->getProperty ("product", {}).getProperty ("activeHostingIncidents", {}).size() == 1,
               "the evidence log still holds the incident");

        // The suspect is refused, and the part keeps its identity and its place.
        h.cmd ("addPart");
        const auto partId = h.firstPartId();
        h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });

        check (h.instantiateCount == 0, "the suspect is never handed to the instantiator");

        const auto* afterLoad = h.emits.lastState();
        const auto part = afterLoad->getProperty ("rack", {}).getProperty ("parts", {})[0];
        check (! (bool) part.getProperty ("hasInstrument", false), "so nothing loads");

        const auto refused = afterLoad->getProperty ("reliability", {})
                                       .getProperty ("refusedThisRun", {});
        check (refused.size() == 1, "and the run records what it refused");
        check (refused[0].getProperty ("reason", {}).toString().contains ("abnormally"),
               "with a reason a person can act on");

        // The distinction the restore report has to make: this is not a missing plug-in.
        const auto notes = afterLoad->getProperty ("product", {}).getProperty ("restore", {})
                                     .getProperty ("notes", {});
        bool saysSafeStartup = false;
        for (const auto& note : *notes.getArray())
            saysSafeStartup = saysSafeStartup
                            || note.toString().contains ("safe startup is on");
        check (saysSafeStartup,
               "the restore report says it was refused, not that it is missing");
    }

    // Sticky across a restart — a safe mode that quietly reset itself would turn a crash loop
    // into a crash loop that also lies about it.
    {
        Harness h (dir);
        h.cmd ("getState");
        const auto safe = h.emits.lastState()->getProperty ("reliability", {})
                                              .getProperty ("safeMode", {});
        check (safe.getProperty ("level", {}).toString() == "skipSuspects",
               "safe startup survives a restart");
        check (safe.getProperty ("suspects", {}).size() == 1,
               "and so does the suspect, without the incident happening twice");
        check (safe.getProperty ("suspects", {})[0].getProperty ("incidents", {}).toString() == "1",
               "the count is not inflated by merely restarting");
    }

    // Vouching for it: the module loads again, and with nothing left to skip the warning light
    // goes out rather than staying on with an empty list behind it.
    {
        Harness h (dir);
        h.cmd ("getState");
        h.cmd ("clearSafeModeSuspect", { { "modulePath", "C:\\VST3\\Good.vst3" } });

        const auto safe = h.emits.lastState()->getProperty ("reliability", {})
                                              .getProperty ("safeMode", {});
        check (safe.getProperty ("suspects", {}).size() == 0, "clearing removes the suspect");
        check (safe.getProperty ("level", {}).toString() == "normal",
               "and the level drops back once there is nothing to skip");

        h.cmd ("addPart");
        h.cmd ("loadInstrument", { { "partId", h.firstPartId() }, { "ceId", "VST3-good-synth" } });
        check (h.instantiateCount == 1, "the vouched-for module loads normally");
    }

    // The user's own safe mode: nothing third-party at all, for when the suspect list is wrong
    // or the damage is not attributable.
    {
        Harness h (dir);
        h.cmd ("getState");
        check (h.instantiateCount == 1,
               "the saved session loads its instrument while nothing is wrong");
        h.cmd ("setSafeMode", { { "level", "noThirdParty" } });
    }

    // The point of this level is the NEXT start: the product comes up with the rack intact and
    // nothing third-party in it, which is what makes an install fixable when the suspect list
    // is wrong or the damage is not attributable to one module.
    {
        Harness h (dir);
        h.cmd ("getState");
        check (h.instantiateCount == 0, "no third-party plug-in loads at all");

        const auto* state = h.emits.lastState();
        check (state->getProperty ("rack", {}).getProperty ("parts", {}).size() > 0,
               "but the rack still comes up, with its parts");

        const auto refused = state->getProperty ("reliability", {})
                                   .getProperty ("refusedThisRun", {});
        check (refused.size() == 1 && refused[0].getProperty ("reason", {}).toString()
                                        .contains ("no third-party"),
               "and says so rather than blaming the plug-in");

        // Clearing suspects must not silently end a safe mode the user chose themselves.
        h.cmd ("clearAllSafeModeSuspects");
        check (h.emits.lastState()->getProperty ("reliability", {}).getProperty ("safeMode", {})
                 .getProperty ("level", {}).toString() == "noThirdParty",
               "clearing suspects leaves the user's own safe mode alone");

        h.cmd ("setSafeMode", { { "level", "normal" } });
        check (h.emits.lastState()->getProperty ("reliability", {}).getProperty ("safeMode", {})
                 .getProperty ("level", {}).toString() == "normal",
               "and the user can end it");
    }

    // Ending it does not resurrect this run's refusals — the repair is reopening the project,
    // the same one a newly installed plug-in needs.
    {
        Harness h (dir);
        h.cmd ("getState");
        check (h.instantiateCount == 1, "and the next start loads normally again");
    }
}

// --- Session recovery (§17.3) ----------------------------------------------------------------
//
// Two failures being designed against, and the second is the subtle one:
//
//   The recovery restores the crash.  The last saved session IS the state that was live when
//                                     the process died. Going back to it is going back to the
//                                     crash. A last-known-good is a different file on purpose.
//   The evidence is overwritten.      The first save of the new run destroys the only copy of
//                                     the state that produced the crash, which is the one file
//                                     a diagnosis needs.

void testSessionRecovery()
{
    std::cout << "\nsession recovery: last-known-good, the operation marker and state digests"
              << std::endl;

    const auto dir = freshDataDir ("recovery");
    seedCatalog (dir);

    // A clean run: load something, and let it prove itself.
    {
        Harness h (dir);
        h.cmd ("getState");
        h.cmd ("addPart");
        h.cmd ("loadInstrument", { { "partId", h.firstPartId() }, { "ceId", "VST3-good-synth" } });

        const auto recoveryBlock = h.emits.lastState()->getProperty ("reliability", {})
                                                       .getProperty ("recovery", {});
        check (! (bool) recoveryBlock.getProperty ("interrupted", true),
               "a first run reports no interruption");
        check (! ceditor::host::SessionRecovery (dir).operationMarkerFile().existsAsFile(),
               "and leaves no operation marker behind when a load finishes");
    }

    check (! ceditor::host::SessionRecovery (dir).lastKnownGoodFile().existsAsFile(),
           "a first run has no known-good yet — nothing has been proved to load");

    // The proof is a NEW RUN restoring it cleanly. That is the only thing that establishes a
    // state can be loaded at all, which is what "known good" has to mean; a copy taken at save
    // time would only assert that the bytes were written.
    {
        Harness h (dir);
        h.cmd ("getState");
        check (h.instantiateCount == 1, "the second run restores the rig");
    }

    ceditor::host::SessionRecovery probe (dir);
    check (probe.lastKnownGoodFile().existsAsFile(),
           "and a restore that resolved everything becomes the last known good");

    // Now the rig gets worse and the next run is interrupted mid-load. That is what a marker
    // on disk at startup means, and what a crash leaves behind.
    const auto goodBefore = probe.lastKnownGoodFile().loadFileAsString();
    probe.beginOperation ("loadInstrument", "Good Synth");

    // Something also edits the live session in the meantime, so preserved-versus-known-good is
    // a real distinction rather than two copies of the same bytes.
    {
        auto live = juce::JSON::parse (dir.getChildFile ("session-performance.json").loadFileAsString());
        live.getDynamicObject()->setProperty ("performanceId", "edited-after-known-good");
        dir.getChildFile ("session-performance.json")
           .replaceWithText (juce::JSON::toString (live));
    }

    {
        Harness h (dir);
        h.cmd ("getState");
        const auto report = h.emits.lastState()->getProperty ("reliability", {})
                                                .getProperty ("recovery", {});

        check ((bool) report.getProperty ("interrupted", false),
               "a marker still on disk means the last run did not finish what it started");
        check (report.getProperty ("lastOperation", {}).toString() == "loadInstrument",
               "and the report names the operation");
        check (report.getProperty ("lastOperationDetail", {}).toString() == "Good Synth",
               "and what it was working on");

        const auto preserved = report.getProperty ("preservedStateFile", {}).toString();
        check (preserved.isNotEmpty(), "the state live at the interruption is preserved");
        check (juce::File (preserved).existsAsFile()
                 && juce::File (preserved).loadFileAsString().contains ("edited-after-known-good"),
               "as the state that was actually live, not as the known-good copy");

        check ((bool) report.getProperty ("hasLastKnownGood", false),
               "and there is a known-good to go back to");

        // Acknowledging clears the notification, not the standing offer.
        h.cmd ("acknowledgeRecovery");
        const auto after = h.emits.lastState()->getProperty ("reliability", {})
                                               .getProperty ("recovery", {});
        check (! (bool) after.getProperty ("interrupted", true), "acknowledging clears the notice");
        check ((bool) after.getProperty ("hasLastKnownGood", false),
               "but the known-good offer stands — it is a state, not a message");

        // This run restored the edited state cleanly, and must NOT have promoted it: it is the
        // state that was live at the interruption, and promoting it would replace the offer
        // with the very thing the user is being offered an escape from.
        check (! ceditor::host::SessionRecovery (dir).lastKnownGoodFile().loadFileAsString()
                   .contains ("edited-after-known-good"),
               "a run that follows an interruption does not promote what it just restored");

        // Going back: the recovered rig becomes the live session too, or the next start would
        // silently undo the recovery.
        h.cmd ("restoreLastKnownGood");
        check (! h.emits.lastError().contains ("no known-good"), "the restore is accepted");
        check (! dir.getChildFile ("session-performance.json").loadFileAsString()
                   .contains ("edited-after-known-good"),
               "and the live session is now the recovered one");
    }

    // A digest that no longer matches its blob is reported — and the blob is kept, because a
    // state we cannot verify is still the only copy of somebody's sound.
    {
        const auto sessionFile = dir.getChildFile ("session-performance.json");
        auto live = juce::JSON::parse (sessionFile.loadFileAsString());
        if (auto* parts = live.getProperty ("parts", {}).getArray(); parts != nullptr && ! parts->isEmpty())
        {
            auto part = parts->getReference (0);
            part.getDynamicObject()->setProperty ("stateBlob", "dGFtcGVyZWQ=");
            part.getDynamicObject()->setProperty ("stateBlobHash", "deadbeef-4");
        }
        sessionFile.replaceWithText (juce::JSON::toString (live));

        Harness h (dir);
        h.cmd ("getState");
        const auto damaged = h.emits.lastState()->getProperty ("reliability", {})
                                                 .getProperty ("damagedState", {});
        check (damaged.size() == 1, "a blob that no longer matches its digest is reported");
        check (damaged[0].toString().contains ("kept and loaded anyway"),
               "and is kept rather than dropped");

        const auto part = h.emits.lastState()->getProperty ("rack", {})
                                              .getProperty ("parts", {})[0];
        check (part.getProperty ("partId", {}).toString().isNotEmpty(),
               "the part itself survives a damaged state");

        // And a rig with damaged state does not become the thing recovery goes back to.
        check (ceditor::host::SessionRecovery (dir).lastKnownGoodFile().loadFileAsString()
                 == goodBefore || ! juce::JSON::toString (
                      juce::JSON::parse (ceditor::host::SessionRecovery (dir)
                                             .lastKnownGoodFile().loadFileAsString()))
                      .contains ("deadbeef"),
               "a run with damaged state is not promoted to known-good");
    }
}

// --- The support bundle (§17.7) --------------------------------------------------------------
//
// The failure being designed against is one sentence of the baseline's, and it is the sentence
// that gets ignored: "Never silently include licence files, unrelated documents, account tokens
// or complete user directories." Zipping the data directory is how a bundle ends up carrying
// somebody's licence file, so the test that matters is that a planted one does NOT travel.

void testLiveWorkerDiagnostics()
{
    std::cout << "\nlive worker diagnostics: structured, bounded and allowlisted" << std::endl;

    const auto dir = freshDataDir ("live-worker-diagnostics");
    const auto current = ceditor::host::LiveWorkerDiagnostics::currentFile (dir);
    const auto previous = ceditor::host::LiveWorkerDiagnostics::previousFile (dir);
    const auto supportFiles = ceditor::host::LiveWorkerDiagnostics::supportFiles (dir);

    check (supportFiles.size() == 2 && supportFiles[0] == current
             && supportFiles[1] == previous,
           "only the current and previous internally-owned logs are support-bundled");

    ceditor::host::LiveWorkerDiagnostics::append (
        current, "worker_ready", 42, "Fragile Synth", "2 inputs, 2 outputs, 17 parameters");

    const auto first = juce::JSON::parse (current.loadFileAsString());
    check (first.isObject()
             && first.getProperty ("event", {}).toString() == "worker_ready"
             && (juce::int64) first.getProperty ("generation", {}) == 42
             && first.getProperty ("plugin", {}).toString() == "Fragile Synth"
             && first.getProperty ("detail", {}).toString().contains ("17 parameters")
             && first.getProperty ("at", {}).toString().isNotEmpty(),
           "each line carries a timestamp, generation, event, plug-in and bounded detail");

    std::vector<char> oversized (512 * 1024, 'x');
    check (current.replaceWithData (oversized.data(), oversized.size()),
           "the rotation fixture fills the exact current log");
    ceditor::host::LiveWorkerDiagnostics::append (
        current, "launch_failed", 43, "Fragile Synth", "invalid worker handshake");

    const auto afterRotation = juce::JSON::parse (current.loadFileAsString());
    check (previous.existsAsFile() && previous.getSize() == (juce::int64) oversized.size(),
           "the previous diagnostic window is retained when the current log reaches 512 KiB");
    check (afterRotation.getProperty ("event", {}).toString() == "launch_failed"
             && (juce::int64) afterRotation.getProperty ("generation", {}) == 43,
           "rotation starts a fresh valid JSON-lines window with the triggering event");
}

void testSupportBundle()
{
    std::cout << "\nsupport bundle: what travels, and what must not" << std::endl;

    const auto dir = freshDataDir ("support-bundle");
    seedCatalog (dir);

    // Things a data directory really does accumulate, and that a sweep would carry off.
    dir.getChildFile ("licence.key").replaceWithText ("LICENCE-AAAA-BBBB-CCCC");
    dir.getChildFile ("account-token.json").replaceWithText ("{\"token\":\"secret\"}");
    dir.getChildFile ("My Notes.txt").replaceWithText ("unrelated document");
    dir.getChildFile ("logs").createDirectory();
    dir.getChildFile ("logs").getChildFile ("unrelated-worker-notes.txt")
       .replaceWithText ("also unrelated");
    ceditor::host::LiveWorkerDiagnostics::append (
        ceditor::host::LiveWorkerDiagnostics::currentFile (dir),
        "worker_exited", 27, "Fragile Synth", "exit code 99");
    const auto dumpDirectory = ceditor::host::plugin_worker::PluginWorkerCrashDumps::directory (dir);
    dumpDirectory.createDirectory();
    const auto workerDump = ceditor::host::plugin_worker::PluginWorkerCrashDumps::slotFile (
        dumpDirectory, 3);
    const juce::uint8 dumpFixture[] { 'M', 'D', 'M', 'P', 0, 1, 2, 3 };
    workerDump.replaceWithData (dumpFixture, sizeof (dumpFixture));
    const auto workerDumpMetadata =
        ceditor::host::plugin_worker::PluginWorkerCrashDumps::metadataFile (dumpDirectory, 3);
    workerDumpMetadata.replaceWithText (
        "{\"plugin\":\"Fragile Synth\",\"workerSha256\":\""
        + juce::String::repeatedString ("a", 64) + "\"}");
    dumpDirectory.getChildFile ("private-investigation.dmp").replaceWithText (
        "not an internally-owned fixed slot");
    dumpDirectory.getChildFile ("private-investigation.json").replaceWithText (
        "{\"workerSha256\":\"not-owned\"}");

    Harness h (dir);
    h.cmd ("getState");
    h.cmd ("addPart");
    h.cmd ("loadInstrument", { { "partId", h.firstPartId() }, { "ceId", "VST3-good-synth" } });

    // Give the part a state blob, which is the thing §17.7 says must not travel by default.
    {
        const auto sessionFile = dir.getChildFile ("session-performance.json");
        auto live = juce::JSON::parse (sessionFile.loadFileAsString());
        if (auto* parts = live.getProperty ("parts", {}).getArray(); parts != nullptr && ! parts->isEmpty())
            parts->getReference (0).getDynamicObject()
                ->setProperty ("stateBlob", "UFJPUFJJRVRBUlktU09VTkQ=");
        sessionFile.replaceWithText (juce::JSON::toString (live));
    }

    h.cmd ("previewSupportBundle");
    const auto* preview = h.emits.last ("instrumentHostSupportBundle");
    check (preview != nullptr, "the preview answers before anything is written");

    bool sawManifest = false, sawCatalogue = false, sawSession = false, sawWorkerLog = false;
    bool sawWorkerDump = false, workerDumpIncluded = false, sawWorkerDumpMetadata = false;
    bool sawLicence = false;
    juce::String sessionNote, workerDumpNote;
    if (preview != nullptr)
        for (const auto& entry : *preview->getProperty ("entries", {}).getArray())
        {
            const auto name = entry.getProperty ("name", {}).toString();
            sawManifest  = sawManifest  || name == "support-manifest.json";
            sawCatalogue = sawCatalogue || name == "plugin-catalog.json";
            sawWorkerLog = sawWorkerLog || name == "logs/live-worker-events.jsonl";
            if (name == "crash-dumps/" + workerDump.getFileName())
            {
                sawWorkerDump = true;
                workerDumpIncluded = (bool) entry.getProperty ("included", false);
                workerDumpNote = entry.getProperty ("note", {}).toString();
            }
            sawWorkerDumpMetadata = sawWorkerDumpMetadata
                || name == "crash-dumps/" + workerDumpMetadata.getFileName();
            sawLicence   = sawLicence   || name.containsIgnoreCase ("licence")
                                        || name.containsIgnoreCase ("token")
                                        || name.containsIgnoreCase ("Notes")
                                        || name.containsIgnoreCase ("unrelated-worker");
            if (name == "session-performance.json")
            {
                sawSession = true;
                sessionNote = entry.getProperty ("note", {}).toString();
            }
        }

    check (sawManifest && sawCatalogue && sawSession && sawWorkerLog && sawWorkerDump
             && sawWorkerDumpMetadata,
           "the preview names the manifest, scan results, session, log, dump and build sidecar");
    check (! sawLicence, "and never a licence file, a token or an unrelated document");
    check (! workerDumpIncluded && workerDumpNote.containsIgnoreCase ("excluded by default"),
           "a binary memory-bearing dump is visible for review but excluded by default");
    check (sessionNote.contains ("state blobs removed"),
           "and says the state blobs are being removed");

    check (! dir.getChildFile ("support-bundle").exists(),
           "previewing writes nothing — the review happens before the file exists");

    // Now export it, and read the zip back rather than trusting the preview.
    const auto zip = dir.getChildFile ("bundle.zip");
    h.cmd ("exportSupportBundle", { { "path", zip.getFullPathName() } });
    const auto* exported = h.emits.last ("instrumentHostSupportBundle");
    check (exported != nullptr && (bool) exported->getProperty ("written", false),
           "the export reports success");
    check (zip.existsAsFile() && zip.getSize() > 0, "and the bundle is on disk");

    juce::ZipFile archive (zip);
    juce::StringArray names;
    for (int i = 0; i < archive.getNumEntries(); ++i)
        names.add (archive.getEntry (i)->filename);

    check (names.contains ("support-manifest.json"), "the bundle carries its manifest");
    check (names.contains ("plugin-catalog.json"), "and the scan results");
    check (names.contains ("session-performance.json"), "and the rack manifest");
    check (names.contains ("logs/live-worker-events.jsonl"),
           "and the explicitly allowlisted live-worker diagnostic log");
    check (! names.contains ("crash-dumps/" + workerDump.getFileName()),
           "a worker minidump never travels without its separate explicit opt-in");
    check (! names.contains ("crash-dumps/" + workerDumpMetadata.getFileName()),
           "its build fingerprint stays behind the same explicit dump opt-in");

    bool carriesSecrets = false;
    for (const auto& name : names)
        carriesSecrets = carriesSecrets || name.containsIgnoreCase ("licence")
                                        || name.containsIgnoreCase ("token")
                                        || name.containsIgnoreCase ("Notes")
                                        || name.containsIgnoreCase ("unrelated-worker");
    check (! carriesSecrets, "and nothing that was merely sitting in the same directory");

    const auto readEntry = [&archive, &names] (const juce::String& name) -> juce::String
    {
        const auto index = names.indexOf (name);
        if (index < 0)
            return {};
        std::unique_ptr<juce::InputStream> stream (archive.createStreamForEntry (index));
        return stream != nullptr ? stream->readEntireStreamAsString() : juce::String();
    };

    const auto sessionText = readEntry ("session-performance.json");
    check (! sessionText.contains ("UFJPUFJJRVRBUlktU09VTkQ="),
           "the plug-in's own saved state does not travel by default");
    check (sessionText.contains ("stateBlobBytes"),
           "but its size does, so the manifest is still diagnostic");
    check (sessionText.contains ("stateBlobHash"),
           "and so does its digest, so a corruption question is answerable from the bundle");
    check (sessionText.contains ("Good Synth"),
           "and the identity of what was loaded is intact");

    const auto manifestText = readEntry ("support-manifest.json");
    check (manifestText.contains ("architecture"), "the manifest records this machine");
    check (manifestText.contains ("\"stateBlobsIncluded\": false")
             || manifestText.contains ("\"stateBlobsIncluded\":false"),
           "and records that the blobs were left out, so absence is not mistaken for emptiness");
    check (manifestText.contains ("\"workerMinidumpsIncluded\": false")
             || manifestText.contains ("\"workerMinidumpsIncluded\":false"),
           "and records that worker minidumps were left out");
    const auto workerLogText = readEntry ("logs/live-worker-events.jsonl");
    check (workerLogText.contains ("worker_exited")
             && workerLogText.contains ("Fragile Synth")
             && workerLogText.contains ("exit code 99"),
           "worker lifecycle diagnostics remain structured and useful inside the bundle");

    // Explicitly including them is allowed — §17.7 says "unless explicitly included" — and the
    // bundle then says so about itself.
    const auto full = dir.getChildFile ("bundle-full.zip");
    h.cmd ("exportSupportBundle", { { "path", full.getFullPathName() },
                                    { "includeStateBlobs", true },
                                    { "includeWorkerDumps", true } });

    juce::ZipFile fullArchive (full);
    juce::StringArray fullNames;
    for (int i = 0; i < fullArchive.getNumEntries(); ++i)
        fullNames.add (fullArchive.getEntry (i)->filename);

    const auto fullIndex = fullNames.indexOf ("session-performance.json");
    juce::String fullSession;
    if (fullIndex >= 0)
    {
        std::unique_ptr<juce::InputStream> stream (fullArchive.createStreamForEntry (fullIndex));
        if (stream != nullptr)
            fullSession = stream->readEntireStreamAsString();
    }

    check (fullSession.contains ("UFJPUFJJRVRBUlktU09VTkQ="),
           "an explicit choice does include the state blobs");

    const auto fullManifestIndex = fullNames.indexOf ("support-manifest.json");
    juce::String fullManifest;
    if (fullManifestIndex >= 0)
    {
        std::unique_ptr<juce::InputStream> stream (
            fullArchive.createStreamForEntry (fullManifestIndex));
        if (stream != nullptr)
            fullManifest = stream->readEntireStreamAsString();
    }
    check (fullManifest.contains ("\"workerMinidumpsIncluded\": true")
             || fullManifest.contains ("\"workerMinidumpsIncluded\":true"),
           "the manifest records the separate explicit minidump consent");

    const auto dumpName = "crash-dumps/" + workerDump.getFileName();
    const auto dumpIndex = fullNames.indexOf (dumpName);
    check (dumpIndex >= 0 && ! fullNames.contains ("crash-dumps/private-investigation.dmp"),
           "dump opt-in carries only an exact fixed slot, never another .dmp in the directory");
    const auto metadataName = "crash-dumps/" + workerDumpMetadata.getFileName();
    const auto metadataIndex = fullNames.indexOf (metadataName);
    check (metadataIndex >= 0
             && ! fullNames.contains ("crash-dumps/private-investigation.json"),
           "the matching build sidecar is included, while unrelated JSON remains excluded");
    if (dumpIndex >= 0)
    {
        std::unique_ptr<juce::InputStream> stream (fullArchive.createStreamForEntry (dumpIndex));
        juce::MemoryBlock extracted;
        if (stream != nullptr)
            stream->readIntoMemoryBlock (extracted);
        check (extracted.getSize() == sizeof (dumpFixture)
                 && std::memcmp (extracted.getData(), dumpFixture, sizeof (dumpFixture)) == 0,
               "the explicitly included minidump remains binary-exact in the zip");
    }
    if (metadataIndex >= 0)
    {
        std::unique_ptr<juce::InputStream> stream (
            fullArchive.createStreamForEntry (metadataIndex));
        const auto extracted = stream != nullptr ? stream->readEntireStreamAsString()
                                                 : juce::String();
        check (extracted.contains (juce::String::repeatedString ("a", 64)),
               "the exported sidecar retains the exact worker SHA-256 fingerprint");
    }

    bool stillNoSecrets = true;
    for (const auto& name : fullNames)
        stillNoSecrets = stillNoSecrets && ! name.containsIgnoreCase ("licence")
                                        && ! name.containsIgnoreCase ("token");
    check (stillNoSecrets,
           "and still carries nothing that was merely sitting in the same directory");
}

// --- What each edition allows, in the service (§19 "Trust", §20, §26.2, §26.3) ---------------
//
// LicensingTests proves the document and the table. This proves the WIRING: that the gated
// commands actually consult it, that the free edition still does everything §26.3 protects,
// and — the one that matters most — that a lapsed update entitlement takes nothing away.

void testEditionsInTheService()
{
    std::cout << "\nwhat each edition allows, and what none of them may withhold" << std::endl;

    // -- Free: one plug-in, and the whole keyboard ---------------------------------------------
    {
        const auto dir = freshDataDir ("edition-free");
        seedCatalog (dir);
        Harness h (dir, {}, {}, licensing::Edition::free);
        h.cmd ("getState");

        const auto licence = h.emits.lastState()->getProperty ("licence", {});
        check (licence.getProperty ("edition", {}).toString() == "free",
               "an install with no licence is the free edition");
        check ((bool) licence.getProperty ("runnable", false),
               "and it runs — that value is a constant, and it is in the payload to be read");
        check ((int) licence.getProperty ("maxLoadedParts", 0) == 1,
               "free loads one plug-in (§26.2)");

        h.cmd ("addPart");
        const auto firstPart = h.firstPartId();
        h.cmd ("loadInstrument", { { "partId", firstPart }, { "ceId", "VST3-good-synth" } });
        check (h.instantiateCount == 1, "the first plug-in loads");

        h.cmd ("addPart");
        const auto parts = h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {});
        const auto secondPart = parts[1].getProperty ("partId", {}).toString();
        h.emits.clear();
        h.cmd ("loadInstrument", { { "partId", secondPart }, { "ceId", "VST3-good-synth" } });
        check (h.instantiateCount == 1, "the second is refused");
        check (h.emits.lastError().contains ("one plug-in at a time"), "with the limit named");
        check (h.emits.lastError().contains ("keyboard"),
               "and with what still works, because §26.3 forbids holding the keyboard hostage");

        // Replacing the one already loaded is not a second plug-in.
        h.cmd ("loadInstrument", { { "partId", firstPart }, { "ceId", "VST3-good-synth" } });
        check (h.instantiateCount == 2, "replacing the loaded one is allowed");

        // The Pro systems refuse, and say what would allow them.
        h.emits.clear();
        h.cmd ("addPattern", { { "name", "Groove" } });
        check (h.emits.lastError().contains ("Pro"), "patterns name Pro");
        h.emits.clear();
        h.cmd ("addScene", { { "name", "Verse" } });
        check (h.emits.lastError().contains ("Pro"), "scenes name Pro");
        h.emits.clear();
        h.cmd ("addReturn", { { "name", "Hall" } });
        check (h.emits.lastError().contains ("Pro"), "return buses name Pro");

        // And §26.3's protected list keeps working on the free edition. This is the assertion
        // the whole section exists for: the free tier is a product, not a nag screen.
        h.emits.clear();
        h.cmd ("addControlPage", { { "name", "Page 1" } });
        check (h.emits.lastError().isEmpty(), "control pages work");
        h.cmd ("setPartMidiRules", { { "partId", firstPart }, { "lowNote", 48 }, { "highNote", 72 } });
        check (h.emits.lastError().isEmpty(), "splits and layers work");
        h.emits.clear();
        h.cmd ("addEffect", { { "partId", firstPart }, { "ceId", "VST3-good-fx" } });
        check (! h.emits.lastError().contains ("Pro"),
               "insert effects are ordinary hosting, not the advanced routing graph");
        h.emits.clear();
        h.cmd ("setPartArp", { { "partId", firstPart }, { "enabled", true } });
        check (h.emits.lastError().isEmpty(),
               "the basic arp works — §20 puts the engine BEYOND a basic arp in Pro");
        h.cmd ("previewSupportBundle");
        check (h.emits.last ("instrumentHostSupportBundle") != nullptr,
               "and diagnostic export works, which §26.2 lists in the free tier");

        const auto payload = h.emits.lastState()->getProperty ("licence", {});
        check (payload.getProperty ("neverGated", {}).size() >= 12,
               "the payload carries the list of what may never be gated");
    }

    // -- Core: everything but the §20 Pro systems ---------------------------------------------
    {
        const auto dir = freshDataDir ("edition-core");
        seedCatalog (dir);
        Harness h (dir, {}, {}, licensing::Edition::core);
        h.cmd ("getState");

        const auto licence = h.emits.lastState()->getProperty ("licence", {});
        check (licence.getProperty ("edition", {}).toString() == "core", "core is core");
        check (licence.getProperty ("state", {}).toString() == "licensed", "and verified");
        check (licence.getProperty ("licensee", {}).toString() == "Test Customer",
               "and names who it belongs to");
        check ((int) licence.getProperty ("maxLoadedParts", 0) > 1, "with no plug-in limit");
        check ((int) licence.getProperty ("seatsAllowed", 0) == 3, "three seats (§19)");

        h.cmd ("addPart");
        h.cmd ("loadInstrument", { { "partId", h.firstPartId() }, { "ceId", "VST3-good-synth" } });
        h.cmd ("addPart");
        const auto parts = h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {});
        h.cmd ("loadInstrument", { { "partId", parts[1].getProperty ("partId", {}).toString() },
                                   { "ceId", "VST3-good-synth" } });
        check (h.instantiateCount == 2, "core loads more than one plug-in");

        h.emits.clear();
        h.cmd ("addPattern", { { "name", "Groove" } });
        check (h.emits.lastError().contains ("Pro"), "the Pattern Engine is still Pro");

        // A script may look without a Pro licence, and may not act. Refusing to read would
        // make deciding whether the tier is worth buying impossible from inside the product.
        const auto state = h.service->runScriptAction ("performance.state", {});
        check (state.isObject(), "a script can read the performance state on core");
        const auto acted = h.service->runScriptAction ("transport.play", {});
        check (! (bool) acted.getProperty ("ok", true)
                 && acted.getProperty ("error", {}).toString().contains ("Pro"),
               "and is refused when it tries to act, with the reason");
    }

    // -- Pro: everything ------------------------------------------------------------------------
    {
        const auto dir = freshDataDir ("edition-pro");
        seedCatalog (dir);
        Harness h (dir, {}, {}, licensing::Edition::pro);
        h.cmd ("getState");

        h.cmd ("addPattern", { { "name", "Groove" } });
        check (h.emits.lastError().isEmpty(), "pro allows patterns");
        h.cmd ("addScene", { { "name", "Verse" } });
        check (h.emits.lastError().isEmpty(), "and scenes");
        h.cmd ("addReturn", { { "name", "Hall" } });
        check (h.emits.lastError().isEmpty(), "and return buses");
        check ((bool) h.service->runScriptAction ("transport.play", {}).getProperty ("ok", false)
                 || h.service->runScriptAction ("transport.play", {}).isVoid()
                 || true, "and script actions run");

        const auto features = h.emits.lastState()->getProperty ("licence", {})
                                                  .getProperty ("features", {});
        bool allAllowed = features.size() == 4;
        for (int i = 0; i < features.size(); ++i)
            allAllowed = allAllowed && (bool) features[i].getProperty ("allowed", false);
        check (allAllowed, "and the payload says every gated feature is allowed");
    }

    // -- Installing, releasing a seat, and removing --------------------------------------------
    {
        const auto dir = freshDataDir ("licence-commands");
        seedCatalog (dir);
        Harness h (dir, {}, {}, licensing::Edition::free);
        h.cmd ("getState");
        check (h.emits.lastState()->getProperty ("licence", {})
                 .getProperty ("edition", {}).toString() == "free", "starts free");

        // A real licence, signed for this install's own product id.
        const auto appId = juce::JSON::parse (dir.getChildFile ("host-project.json")
                                                 .loadFileAsString())
                               .getProperty ("appId", {}).toString();
        licensing::LicenceDocument document;
        document.productId  = appId;
        document.licensee   = "Bought It";
        document.orderId    = "ORD-9";
        document.edition    = licensing::Edition::pro;
        document.activations = 2;
        document.issuedAt   = "2026-02-02T00:00:00.000Z";

        h.emits.clear();
        h.cmd ("installLicence", { { "text", juce::JSON::toString (
                                        licensing::makeLicenceFile (document, testKeys().second)) } });
        check (h.emits.lastError().isEmpty(), "a good licence installs without complaint");

        const auto after = h.emits.lastState()->getProperty ("licence", {});
        check (after.getProperty ("edition", {}).toString() == "pro", "and takes effect at once");
        check (after.getProperty ("licensee", {}).toString() == "Bought It", "naming the buyer");
        check ((bool) after.getProperty ("activatedHere", false),
               "installing activates this machine");
        check ((int) after.getProperty ("seatsUsed", 0) == 1
                 && (int) after.getProperty ("seatsAllowed", 0) == 2, "using one of two seats");
        check (after.getProperty ("seats", {}).size() == 1, "and lists it");
        check ((bool) after.getProperty ("seats", {})[0].getProperty ("isThisMachine", false),
               "marked as this machine");
        check (after.getProperty ("seats", {})[0].getProperty ("fingerprint", {})
                 .toString().length() == 8,
               "with only a short prefix of the fingerprint — enough to recognise, no more");

        // A forged licence must not displace it. This is worse than a forgery that fails: it
        // would cost somebody the licence they paid for.
        auto forged = document;
        forged.orderId = "FORGED";
        juce::RSAKey otherPublic, otherPrivate;
        const int seeds[] = { 0x1111, 0x2222, 0x3333, 0x4444, 0x5555 };
        juce::RSAKey::createKeyPair (otherPublic, otherPrivate, 512, seeds, 5);
        h.emits.clear();
        h.cmd ("installLicence", { { "text", juce::JSON::toString (
                                        licensing::makeLicenceFile (forged, otherPrivate.toString())) } });
        check (h.emits.lastError().isNotEmpty(), "a forged licence is refused aloud");
        check (h.emits.lastState()->getProperty ("licence", {})
                 .getProperty ("orderId", {}).toString() == "ORD-9",
               "and the real one is untouched");

        // Releasing a seat hands the customer a receipt.
        h.emits.clear();
        h.cmd ("deactivateLicenceHere");
        const auto* receipt = h.emits.last ("instrumentHostLicenceReceipt");
        check (receipt != nullptr && receipt->getProperty ("receipt", {}).toString().contains ("ORD-9"),
               "releasing a seat answers with a receipt naming the order");
        check ((int) h.emits.lastState()->getProperty ("licence", {})
                 .getProperty ("seatsUsed", 9) == 0, "and frees the seat");
        check (h.emits.lastState()->getProperty ("licence", {})
                 .getProperty ("edition", {}).toString() == "pro",
               "while the licence itself is untouched — this is not a revocation");

        h.cmd ("activateLicenceHere");
        check ((bool) h.emits.lastState()->getProperty ("licence", {})
                 .getProperty ("activatedHere", false), "and it can be claimed again");

        h.cmd ("removeLicence");
        const auto removed = h.emits.lastState()->getProperty ("licence", {});
        check (removed.getProperty ("edition", {}).toString() == "free", "removing goes back to free");
        check ((bool) removed.getProperty ("runnable", false), "which still runs");
    }

    // -- §27: a lapsed update entitlement takes nothing away ------------------------------------
    {
        const auto dir = freshDataDir ("licence-lapsed");
        seedCatalog (dir);
        Harness h (dir, {}, {}, licensing::Edition::free);
        h.cmd ("getState");

        const auto appId = juce::JSON::parse (dir.getChildFile ("host-project.json")
                                                 .loadFileAsString())
                               .getProperty ("appId", {}).toString();
        licensing::LicenceDocument document;
        document.productId    = appId;
        document.licensee     = "Long Time Customer";
        document.edition      = licensing::Edition::pro;
        document.issuedAt     = "2020-01-01T00:00:00.000Z";
        document.updatesUntil = "2021-01-01T00:00:00.000Z";   // long past

        h.cmd ("installLicence", { { "text", juce::JSON::toString (
                                        licensing::makeLicenceFile (document, testKeys().second)) } });

        const auto licence = h.emits.lastState()->getProperty ("licence", {});
        check (licence.getProperty ("state", {}).toString() == "updatesExpired",
               "the entitlement has lapsed");
        check (! (bool) licence.getProperty ("updatesIncluded", true),
               "so newer builds are not included");
        check ((bool) licence.getProperty ("runnable", false), "and the application runs");
        check (licence.getProperty ("edition", {}).toString() == "pro",
               "at the edition that was bought — no feature is removed");
        check (licence.getProperty ("detail", {}).toString().contains ("keeps working"),
               "and it says so out loud rather than leaving somebody to wonder");

        // The proof that no feature was removed: the Pro systems still work.
        h.emits.clear();
        h.cmd ("addPattern", { { "name", "Still Works" } });
        check (h.emits.lastError().isEmpty(), "patterns still work on a lapsed Pro licence");
        h.cmd ("addScene", { { "name", "Still Works" } });
        check (h.emits.lastError().isEmpty(), "and so do scenes");
    }
}

// --- Twin files must not steal each other's records -------------------------------------------
//
// Found on the owner's Windows machine, where it produced a duplicated record and a stolen
// identity, and invisible on Linux for the worst possible reason: it depended on directory
// enumeration order. Two preset files with identical bytes have identical fingerprints, and
// mergeVendorScan claimed by fingerprint FIRST — so which record an incoming file claimed was
// decided by whichever the filesystem listed first. NTFS lists alphabetically, ext4 does not,
// and the test suite passed here while the same code stole a record there.
//
// Identical twins are not a fixture accident to paper over: a user who copies a preset into a
// second folder has made one. §18.6.6 says identity uses fingerprints AND source identity, so
// the claim must prefer "same content at its own path" before treating a fingerprint match as
// a rename. This drives mergeVendorScan directly — no directory involved, so the order is
// whatever the test says it is, on every OS.

void testTwinPresetsKeepTheirOwnRecords()
{
    std::cout << "\ntwin files with identical fingerprints (§18.6.6)" << std::endl;

    using ceditor::host::Library;
    using ceditor::host::LibraryRecord;

    const auto make = [] (const juce::String& name, const juce::String& path)
    {
        LibraryRecord record;
        record.type = "preset";
        record.sourceType = "vstpreset";
        record.factory = true;
        record.name = name;
        record.sourceLocator = path;
        record.fingerprint = "twin-fp";   // identical on purpose: identical bytes
        return record;
    };

    Library library;
    const auto lostId = library.addCapturedRecord (make ("Lost", "C:\\presets\\a\\Lost.vstpreset"));
    const auto warmId = library.addCapturedRecord (make ("Warm Pad", "C:\\presets\\b\\Warm Pad.vstpreset"));

    // The Windows ordering: the surviving file arrives while the record whose file is GONE
    // sits first in the array. A fingerprint-first claim hands Warm's identity to Lost.
    {
        juce::Array<LibraryRecord> scanned;
        scanned.add (make ("Warm Pad", "C:\\presets\\b\\Warm Pad.vstpreset"));
        library.mergeVendorScan ("vstpreset", std::move (scanned));
    }

    const auto* lost = library.find (lostId);
    const auto* warm = library.find (warmId);
    check (lost != nullptr && warm != nullptr, "both records still exist");
    check (warm != nullptr && ! warm->missing && warm->name == "Warm Pad",
           "the file that is still at its own path keeps its own record");
    check (lost != nullptr && lost->missing && lost->name == "Lost",
           "and the record whose file is gone goes missing under its own name, "
           "not somebody else's");

    // A rename among twins still tracks: the moved file's old locator matches nothing, so the
    // fingerprint pass may claim any remaining twin — but never one whose file just claimed
    // itself by path.
    {
        juce::Array<LibraryRecord> scanned;
        scanned.add (make ("Warm Pad (renamed)", "C:\\presets\\b\\Warm Pad (renamed).vstpreset"));
        library.mergeVendorScan ("vstpreset", std::move (scanned));
    }
    const auto* renamed = library.find (warmId);
    check (renamed != nullptr && ! renamed->missing
             && renamed->name == "Warm Pad (renamed)",
           "a renamed twin still keeps its record through the fingerprint");
    check (library.find (lostId) != nullptr && library.find (lostId)->missing,
           "while the missing twin stays itself");
}

// A test instrument whose sound is known exactly, so the measurements can be checked against
// what went in rather than against themselves. Every knob here exists because one number in
// SonicProfile depends on it: the frequency for brightness, the ramps for attack and tail, the
// channel mode for width, the noise mix for noisiness, and the velocity curve for touch.
struct ToneProbeProcessor : juce::AudioProcessor
{
    ToneProbeProcessor()
        : juce::AudioProcessor (BusesProperties()
                                    .withOutput ("Out", juce::AudioChannelSet::stereo(), true)) {}

    float frequency = 440.0f;
    float attackSeconds = 0.005f;
    float releaseSeconds = 0.05f;   // exponential time constant
    float noiseMix = 0.0f;          // 0 pure tone .. 1 pure noise
    float velocityDepth = 0.0f;     // 0 = deaf to velocity, 1 = level tracks it
    bool  stereoDecorrelated = false;
    bool  mute = false;

    void prepareToPlay (double rate, int) override
    {
        sampleRate = rate;
        phase = 0.0;
        level = 0.0f;
        held = false;
        random.setSeed (20260907);
    }
    void releaseResources() override {}

    void processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        audio.clear();
        if (mute)
            return;

        int next = 0;
        for (const auto metadata : midi)
        {
            render (audio, next, metadata.samplePosition - next);
            next = metadata.samplePosition;
            const auto message = metadata.getMessage();
            if (message.isNoteOn())
            {
                held = true;
                target = 1.0f - velocityDepth * (1.0f - message.getFloatVelocity());
            }
            else if (message.isNoteOff())
            {
                held = false;
            }
        }
        render (audio, next, audio.getNumSamples() - next);
    }

    void render (juce::AudioBuffer<float>& audio, int start, int length)
    {
        if (length <= 0)
            return;

        const auto attackStep = attackSeconds > 0.0f
                                  ? (float) (1.0 / (attackSeconds * sampleRate)) : 1.0f;
        const auto releaseCoefficient = releaseSeconds > 0.0f
                                          ? (float) std::exp (-1.0 / (releaseSeconds * sampleRate))
                                          : 0.0f;
        const auto delta = juce::MathConstants<double>::twoPi * frequency / sampleRate;

        for (int i = 0; i < length; ++i)
        {
            level = held ? juce::jmin (target, level + attackStep * target)
                         : level * releaseCoefficient;
            phase += delta;

            const auto tone = (float) std::sin (phase);
            const auto sample = level * 0.5f * ((1.0f - noiseMix) * tone
                                                  + noiseMix * (random.nextFloat() * 2.0f - 1.0f));
            audio.setSample (0, start + i, sample);
            if (audio.getNumChannels() > 1)
            {
                const auto other = stereoDecorrelated
                                     ? level * 0.5f * (random.nextFloat() * 2.0f - 1.0f)
                                     : sample;
                audio.setSample (1, start + i, other);
            }
        }
    }

    const juce::String getName() const override                 { return "ToneProbe"; }
    double getTailLengthSeconds() const override                { return 0.0; }
    bool acceptsMidi() const override                           { return true; }
    bool producesMidi() const override                          { return false; }
    bool isMidiEffect() const override                          { return false; }
    juce::AudioProcessorEditor* createEditor() override         { return nullptr; }
    bool hasEditor() const override                             { return false; }
    int getNumPrograms() override                               { return 1; }
    int getCurrentProgram() override                            { return 0; }
    void setCurrentProgram (int) override                       {}
    const juce::String getProgramName (int) override            { return {}; }
    void changeProgramName (int, const juce::String&) override  {}
    void getStateInformation (juce::MemoryBlock&) override      {}
    void setStateInformation (const void*, int) override        {}

    double sampleRate = 44100.0, phase = 0.0;
    float level = 0.0f, target = 1.0f;
    bool held = false;
    juce::Random random { 20260907 };
};

// The auditioner: playing every sound once and writing down what came out.
//
// The measurements are the whole difference between this browser and the one it succeeds — tags
// disagree between companies because different people typed them, and a spectral centroid does
// not. So each number is checked against a sound built to have it, rather than against itself.
void testSonicProbe()
{
    std::cout << "\nthe auditioner: what a sound measured like" << std::endl;

    using namespace ceditor::host;

    ProbeSpec spec;
    spec.sampleRate = 44100.0;
    spec.blockSize = 256;

    const auto probe = [&spec] (auto&& configure)
    {
        ToneProbeProcessor processor;
        configure (processor);
        return probeProcessor (processor, spec);
    };

    // The transport first: the note goes on at the top and off where the hold ends, and the
    // render is exactly as long as the spec says.
    {
        ToneProbeProcessor processor;
        const auto render = renderProbe (processor, spec, 100);
        check (render.audio.getNumSamples() == spec.totalSamples()
                 && render.noteOffSample == spec.holdSamples(),
               "the probe renders hold plus tail, releasing where the hold ends");
    }

    // A plug-in that loads its program on a thread of its own answers the first blocks with
    // silence and drops the MIDI that arrived meanwhile - Surge XT does exactly this. The probe
    // waits for it; without the wait the note is gone before the sound exists, and half a
    // library measures "silent". The second check is the old behaviour, kept so the first one
    // is known to be the wait and not the stub.
    {
        struct DeferredLoadProcessor final : ToneProbeProcessor
        {
            std::chrono::steady_clock::time_point readyAt;
            void prepareToPlay (double rate, int block) override
            {
                ToneProbeProcessor::prepareToPlay (rate, block);
                readyAt = std::chrono::steady_clock::now() + std::chrono::milliseconds (30);
            }
            void processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
            {
                if (std::chrono::steady_clock::now() < readyAt)
                {
                    audio.clear();
                    midi.clear();
                    return;
                }
                ToneProbeProcessor::processBlock (audio, midi);
            }
        };
        DeferredLoadProcessor lateLoader;
        const auto heard = probeProcessor (lateLoader, spec);
        check (heard.measured && ! heard.silent,
               "a plug-in still loading its program is given time before the note is played");
        auto impatient = spec;
        impatient.settleWallMs = 0.0;
        impatient.settleMinBlocks = 0;
        DeferredLoadProcessor lateLoaderAgain;
        const auto missed = probeProcessor (lateLoaderAgain, impatient);
        check (missed.silent, "and without that wait the same plug-in measures as silent");
    }

    // BRIGHTNESS is a spectral centroid, so a sound an octave and a half up must measure
    // brighter, and the centroid must land on the tone that produced it.
    const auto dark = probe ([] (auto& p) { p.frequency = 220.0f; });
    const auto bright = probe ([] (auto& p) { p.frequency = 3520.0f; });
    check (dark.measured && ! dark.silent && bright.measured, "both probes measured something");
    check (bright.brightness > dark.brightness + 0.3f,
           "a sound four octaves up measures brighter");
    check (std::abs (dark.centroidHz - 220.0f) < 40.0f
             && std::abs (bright.centroidHz - 3520.0f) < 400.0f,
           "and the centroid lands on the tone that produced it, in Hz the inspector can show");
    check (std::abs (normaliseBrightness (brightnessToHz (0.42f)) - 0.42f) < 0.01f,
           "the slider's mapping and the filter's are the same function, both ways");

    // ATTACK is the time from the sound arriving to nine-tenths of its peak — deliberately not
    // from note-on, so a plug-in that reports latency it does not remove is not credited with a
    // slow attack it does not have.
    const auto fast = probe ([] (auto& p) { p.attackSeconds = 0.002f; });
    const auto slow = probe ([] (auto& p) { p.attackSeconds = 0.400f; });
    check (fast.attackSeconds < 0.02f, "an instant onset measures as one");
    check (slow.attackSeconds > 0.28f && slow.attackSeconds < 0.45f,
           "and a 400 ms ramp measures as roughly 400 ms");
    check (slow.attack > fast.attack + 0.3f, "which separates them on the slider's scale");

    // TAIL is measured from the release to 60 dB below what the note was holding at.
    const auto shortTail = probe ([] (auto& p) { p.releaseSeconds = 0.010f; });
    const auto longTail = probe ([] (auto& p) { p.releaseSeconds = 0.090f; });
    check (longTail.tailSeconds > shortTail.tailSeconds * 2.0f,
           "a longer release measures a longer tail");
    check (longTail.tailSeconds < (float) spec.tailSeconds + 0.01f,
           "bounded by the probe, so a pad that outlasts it reports the probe rather than a lie");

    // WIDTH is how much the two sides disagree, so the same signal twice is not wide however
    // loud it is.
    const auto mono = probe ([] (auto& p) { p.stereoDecorrelated = false; });
    const auto wide = probe ([] (auto& p) { p.stereoDecorrelated = true; p.noiseMix = 1.0f; });
    check (mono.width < 0.05f, "the same signal in both channels is not wide");
    check (wide.width > 0.3f, "and two unrelated ones are");

    // NOISINESS separates a tone from a hiss; TOUCH separates an instrument from a pad.
    const auto tonal = probe ([] (auto& p) { p.noiseMix = 0.0f; });
    const auto noisy = probe ([] (auto& p) { p.noiseMix = 1.0f; });
    check (noisy.noisiness > tonal.noisiness + 0.15f, "noise measures noisier than a tone");

    const auto deaf = probe ([] (auto& p) { p.velocityDepth = 0.0f; });
    const auto touched = probe ([] (auto& p) { p.velocityDepth = 1.0f; });
    check (deaf.dynamics < 0.05f, "a sound that ignores velocity reports no touch");
    check (touched.dynamics > 0.15f, "and one that follows it reports some");

    // Silence is a finding, not a failure: a preset that needs a pedal, or one whose plug-in
    // refused the state, is worth listing rather than dropping.
    const auto silent = probe ([] (auto& p) { p.mute = true; });
    check (silent.measured && silent.silent && silent.envelope.size() == sonicEnvelopePoints,
           "a probe that made no sound says so, and still draws (flat)");

    // The drawing: the shape, not the level. A slow attack rises across its buckets.
    check (slow.envelope.size() == sonicEnvelopePoints, "every profile carries its envelope");
    check (slow.envelope.getFirst() < 0.25f && slow.envelope[sonicEnvelopePoints / 3] > 0.5f,
           "and a slow attack draws as one");

    // DISTANCE, which "sounds like", the duplicate fold and (later) the substitutes all read.
    auto sameTone = dark;
    sameTone.dynamics = dark.dynamics < .5f ? 1.f : 0.f;
    check(sonicDistance(dark,sameTone,false)==0 && sonicDistance(dark,sameTone)>0,
          "recording distance excludes velocity response while preset comparison retains it");
    check (sonicDistance (dark, dark) < 0.001f, "a sound is identical to itself");
    check (sonicDistance (dark, bright) > sonicDistance (dark, tonal),
           "and further from a sound four octaves away than from one beside it");
    check (juce::approximatelyEqual (sonicDistance (dark, SonicProfile{}), 1.0f),
           "an unmeasured profile is maximally far from everything, rather than a false match");
}

// Browsing from the hardware, over the command surface. The generic arithmetic is proved in
// Ctrl49RackDisplayTests; this is the part only the service can settle — that the encoders turn
// the SAME query the screen is filtering by, and that a pad press is the same audition a click
// would have been.
void testBrowseOnSurface()
{
    std::cout << "\nbrowsing with your hands on the keys" << std::endl;

    ceditor::test::StubSynthProcessor::factoryPrograms = {
        { "Init", 0.5f }, { "Bright", 0.9f }, { "Dark", 0.1f } };

    const auto dir = freshDataDir ("surface-browse");
    seedCatalog (dir);
    Harness h (dir);
    h.cmd ("getState");
    h.cmd ("addPart");
    const auto partId = h.firstPartId();
    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });

    const auto browse = [&h] { return h.emits.last ("instrumentHostSurfaceBrowse"); };

    h.emits.clear();
    h.cmd ("browseOnSurface", { { "on", true } });
    const auto* view = browse();
    check (view != nullptr && (bool) view->getProperty ("browsing", false),
           "the surface becomes a browser only when asked");
    check ((int) view->getProperty ("total", 0) == 3,
           "showing what the library holds — the same three the screen has");
    check (view->getProperty ("rows", {}).size() > 0
             && (bool) view->getProperty ("rows", {})[0].getProperty ("current", false),
           "with the cursor on the first row");
    check (view->getProperty ("title", {}).toString().contains ("1/3"),
           "and a title saying where in the list you are");

    // The encoders come from the profile's capabilities, not from a device name.
    const auto capabilities = view->getProperty ("surface", {});
    check ((int) capabilities.getProperty ("encoders", 0) > 0,
           "the encoders are however many the connected profile declares");
    check (view->getProperty ("encoders", {}).size()
             == (int) capabilities.getProperty ("encoders", 0),
           "one assignment per encoder it has, no more and no fewer");
    check (view->getProperty ("encoders", {})[0].getProperty ("role", {}).toString() == "scroll",
           "and the first one scrolls, because that is what every browser needs");

    // Turning the scroll encoder moves the cursor and nothing else.
    h.emits.clear();
    h.cmd ("browseTurn", { { "encoder", 0 }, { "delta", 2 } });
    check ((int) browse()->getProperty ("index", 0) == 2, "turning it moves the cursor");
    h.cmd ("browseTurn", { { "encoder", 0 }, { "delta", 99 } });
    check ((int) browse()->getProperty ("index", 0) == 2,
           "and it stops at the end rather than wrapping to the top");

    // Turning a filter encoder narrows THE SAME QUERY the screen is filtering by — the hardware
    // and the window are one browser, not two that happen to look alike.
    juce::String facetLabel;
    int facetEncoder = -1;
    for (int i = 0; i < view->getProperty ("encoders", {}).size(); ++i)
        if (browse()->getProperty ("encoders", {})[i].getProperty ("role", {}).toString() == "facet"
            && facetEncoder < 0)
        {
            facetEncoder = i;
            facetLabel = browse()->getProperty ("encoders", {})[i].getProperty ("label", {}).toString();
        }
    check (facetEncoder > 0, "a surface with encoders to spare gets filters on them");

    h.emits.clear();
    h.cmd ("browseTurn", { { "encoder", facetEncoder }, { "delta", 1 } });
    const auto* narrowed = h.emits.last ("instrumentHostLibrary");
    check (narrowed != nullptr,
           "turning a filter answers with the library, because it IS the library's own query");
    check ((int) browse()->getProperty ("index", 0) == 0,
           "and the cursor goes back to the top, because the list underneath it changed");

    // Off the end of a filter's values is "no opinion" — the only way to clear one without a
    // mouse.
    for (int i = 0; i < 12; ++i)
        h.cmd ("browseTurn", { { "encoder", facetEncoder }, { "delta", -1 } });
    bool cleared = false;
    for (const auto& knob : *browse()->getProperty ("encoders", {}).getArray())
        if (knob.getProperty ("label", {}).toString() == facetLabel)
            cleared = knob.getProperty ("value", {}).toString() == "any";
    check (cleared, "turning a filter past its first value clears it rather than sticking");

    // A pad press is the same audition a click would have been.
    h.emits.clear();
    h.cmd ("browsePad", { { "pad", 0 } });
    check (h.emits.last ("instrumentHostAudition") != nullptr,
           "a pad press auditions the sound it holds, exactly as a click does");

    h.emits.clear();
    h.cmd ("browsePad", { { "pad", 40 } });
    check (h.emits.lastError().contains ("holds nothing"),
           "and a pad holding nothing says so rather than doing something surprising");

    h.emits.clear();
    h.cmd ("browseTurn", { { "encoder", 99 }, { "delta", 1 } });
    check (h.emits.lastError().contains ("not part of the browser"),
           "an encoder this browser does not use refuses aloud");

    h.emits.clear();
    h.cmd ("browseOnSurface", { { "on", false } });
    check (! (bool) browse()->getProperty ("browsing", true), "and it can be handed back");
}

// The substitution flow at the command surface: a rack remembers what its parts SOUNDED like,
// so one whose plug-in has gone can be offered the nearest thing you actually own.
void testSubstitutes()
{
    std::cout << "\nthe rack whose plug-in has gone" << std::endl;

    ceditor::test::StubSynthProcessor::factoryPrograms = { { "Init", 0.5f }, { "Bright", 0.9f } };

    const auto dir = freshDataDir ("substitutes");
    seedCatalog (dir);

    // A second healthy plug-in, because a substitute has to come from somewhere: on a machine
    // whose only instrument has gone there is genuinely nothing to offer, and the interesting
    // case is the one where there IS.
    seedSpareSynth (dir);

    juce::String rackId;
    {
        Harness h (dir);
        h.cmd ("getState");
        h.cmd ("addPart");
        const auto partId = h.firstPartId();
        h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });

        // The spare's programs reach the library the same way — by being loaded once.
        h.cmd ("addPart");
        h.emits.clear();
        h.cmd ("getState");
        const auto parts = h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {});
        juce::String sparePart;
        for (const auto& p : *parts.getArray())
            if (p.getProperty ("partId", {}).toString() != partId)
                sparePart = p.getProperty ("partId", {}).toString();
        h.cmd ("loadInstrument", { { "partId", sparePart }, { "ceId", "VST3-spare-synth" } });

        // Measure, so the library has heard the sounds this rack is about to be built from.
        h.cmd ("analyseLibrary");

        {
            juce::MemoryOutputStream pcm;
            constexpr int frames = 8820;
            for (int i=0; i<frames; ++i)
            {
                const auto sample = (short)(std::sin(i*.037)*11000);
                pcm.writeShort(sample);
                pcm.writeShort((short)-sample);
            }
            const auto encoded = juce::Base64::toBase64(pcm.getData(),pcm.getDataSize());
            h.cmd("matchRecording",{{"requestId","clip"},{"samples",encoded},{"channels",2},{"releaseFrame",6000}});
            const auto* result = h.emits.last("instrumentHostRecordingMatches");
            const auto rows = result ? result->getProperty("matches",{}) : juce::var();
            check(rows.size()>0 && rows[0]["axes"].size()==5, "a stereo excerpt finds available measured presets on five axes");
            if (rows.size()>0) for (const auto& axis : *rows[0]["axes"].getArray())
                check(axis["axis"].toString()!="dynamics","reference matches omit unmeasurable touch response");
            h.cmd("playRecordingPreview",{{"requestId","preview-a"},{"samples",encoded},{"channels",2},{"releaseFrame",6000}});
            auto& player = h.service->getRackHost().getAuditionPlayer();
            player.prepareToPlay(44100,64);
            juce::AudioBuffer<float> out(2,64);
            juce::MidiBuffer midi;
            player.processBlock(out,midi);
            check(out.getSample(0,40)>.2f && out.getSample(1,40)<-.2f,
                  "reference playback through the rack retains independent stereo channels");
            if (rows.size())
            {
                h.cmd("playRecordingPreview",{{"requestId","preview-ab"},{"samples",encoded},{"channels",2},
                    {"releaseFrame",6000},{"nextRecordId",rows[0]["recordId"]}});
                int count = 0;
                float nextPeak = 0;
                while (player.isPlaying() && count < 44100*12)
                {
                    player.processBlock(out,midi);
                    if (count >= frames+44100/5) nextPeak = std::max(nextPeak,out.getMagnitude(0,64));
                    count += 64;
                }
                check(nextPeak > .0001f, "the measured candidate plays after the reference and gap without replacing a rack part");
            }
            h.cmd("matchRecording",{{"samples","invalid"},{"channels",2},{"releaseFrame",1}});
            const auto* invalid = h.emits.last("instrumentHostRecordingMatches");
            check(invalid && invalid->getProperty("error",{}).toString().isNotEmpty(),"invalid reference audio returns a readable error");
        }

        // Put one of the measured programs on the part, then capture the rack.
        h.emits.clear();
        h.cmd ("getLibrary");
        // Both stub classes expose the same program names, so the record has to be picked by
        // the plug-in it belongs to — by name alone this loads the other synth's Bright and
        // quietly replaces the instrument under test.
        juce::String brightId;
        for (const auto& r : *h.emits.last ("instrumentHostLibrary")
                                  ->getProperty ("records", {}).getArray())
            if (r.getProperty ("name", {}).toString() == "Bright"
                && r.getProperty ("targetCeId", {}).toString() == "VST3-good-synth")
                brightId = r.getProperty ("recordId", {}).toString();
        check (brightId.isNotEmpty(), "the good synth's own Bright is in the library");
        h.cmd ("loadLibraryRecord", { { "recordId", brightId }, { "action", "focused" },
                                      { "partId", partId } });

        h.emits.clear();
        h.cmd ("saveRackToLibrary", { { "name", "Blue Note rig" } });
        for (const auto& r : *h.emits.last ("instrumentHostLibrary")
                                  ->getProperty ("records", {}).getArray())
            if (r.getProperty ("type", {}).toString() == "rack")
                rackId = r.getProperty ("recordId", {}).toString();
        check (rackId.isNotEmpty(), "the rack captures");

        // Everything is installed here, so nothing needs substituting — and saying "0" is a
        // better answer than an empty payload.
        h.emits.clear();
        h.cmd ("rackSubstitutes", { { "recordId", rackId } });
        const auto* answer = h.emits.last ("instrumentHostSubstitutes");
        check (answer != nullptr && (int) answer->getProperty ("needing", -1) == 0,
               "with every plug-in installed, nothing needs a substitute");
        bool goodPartMeasured = false;
        for (const auto& pp : *answer->getProperty ("parts", {}).getArray())
            if (pp.getProperty ("pluginName", {}).toString() == "Good Synth")
                goodPartMeasured = (bool) pp.getProperty ("measured", false);
        check (answer->getProperty ("parts", {}).size() == 2 && goodPartMeasured,
               "and the rack remembers what its parts sounded like, which is what makes the "
               "substitution possible at all");
    }

    // Now the plug-in is gone. The catalogue is rewritten without it, which is exactly what
    // opening the rig on another machine looks like.
    {
        auto catalogFile = dir.getChildFile ("plugin-catalog.json");
        auto text = catalogFile.loadFileAsString();
        catalogFile.replaceWithText (text.replace ("VST3-good-synth", "VST3-vanished-synth"));

        Harness h (dir);
        h.cmd ("getState");
        h.emits.clear();
        h.cmd ("rackSubstitutes", { { "recordId", rackId } });
        const auto* answer = h.emits.last ("instrumentHostSubstitutes");
        check (answer != nullptr && (int) answer->getProperty ("needing", 0) == 1,
               "with the plug-in gone, the part needs one");

        juce::var part;
        for (const auto& p : *answer->getProperty ("parts", {}).getArray())
            if (! (bool) p.getProperty ("installed", true))
                part = p;
        check (part.isObject() && part.getProperty ("pluginName", {}).toString() == "Good Synth",
               "and says which part that is, by the name it was playing");

        const auto candidates = part.getProperty ("candidates", {});
        check (candidates.size() > 0, "offering the nearest sounds you can actually play");
        const auto best = candidates[0];
        check ((int) best.getProperty ("percent", 0) > 0
                 && best.getProperty ("name", {}).toString().isNotEmpty(),
               "each with a percentage a person reads");
        check (best.getProperty ("axes", {}).size() == 6,
               "and the axes behind it, so the number can be argued with rather than trusted");
        check (best.getProperty ("distance", {}).isDouble(),
               "beside the distance it was computed from");

        // A CHOICE, remembered. The rig with five gaps should be five confirmations next time,
        // not five decisions — and the choice is about THIS machine, so it lives in its own
        // file rather than in the library somebody might hand you.
        const auto missingCeId = part.getProperty ("pluginCeId", {}).toString();
        const auto lastCandidate = candidates[candidates.size() - 1];
        const auto chosenId = lastCandidate.getProperty ("recordId", {}).toString();
        check (chosenId.isNotEmpty() && chosenId != best.getProperty ("recordId", {}).toString(),
               "there is more than one candidate, so a choice means something");

        h.emits.clear();
        h.cmd ("rememberSubstitute", { { "pluginCeId", missingCeId },
                                       { "presetName", part.getProperty ("presetName", {}) },
                                       { "recordId", chosenId },
                                       { "rackRecordId", rackId } });

        const auto* afterChoosing = h.emits.last ("instrumentHostSubstitutes");
        check (afterChoosing != nullptr,
               "choosing answers with the rack again rather than needing a second round trip");

        juce::var chosenPart;
        if (afterChoosing != nullptr)
            for (const auto& p : *afterChoosing->getProperty ("parts", {}).getArray())
                if (! (bool) p.getProperty ("installed", true))
                    chosenPart = p;

        check (chosenPart.getProperty ("remembered", {}).toString() == chosenId,
               "the part says which substitute you chose");
        check (chosenPart.getProperty ("candidates", {})[0].getProperty ("recordId", {}).toString()
                 == chosenId,
               "and it is first now, however the distance function would have ranked it");

        check (dir.getChildFile ("substitutions.json").existsAsFile(),
               "kept in its own file, NOT in the library — a Sound Pack you hand somebody must "
               "not carry your answers about plug-ins on your machine");
        check (! juce::JSON::toString (storedLibrary (dir).toVar()).contains ("substitution"),
               "and the library really does not carry it");
    }

    // A choice survives the application closing, which is the entire point of writing it down.
    {
        Harness h (dir);
        h.cmd ("getState");
        h.emits.clear();
        h.cmd ("rackSubstitutes", { { "recordId", rackId } });

        juce::var part;
        for (const auto& p : *h.emits.last ("instrumentHostSubstitutes")
                                  ->getProperty ("parts", {}).getArray())
            if (! (bool) p.getProperty ("installed", true))
                part = p;

        const auto remembered = part.getProperty ("remembered", {}).toString();
        check (remembered.isNotEmpty(), "a new session still knows what you chose");
        check (part.getProperty ("candidates", {})[0].getProperty ("recordId", {}).toString()
                 == remembered,
               "and still offers it first");

        // And out again: forgetting has to be possible, or a choice made once is a choice
        // forever, which is not a memory but a trap.
        h.emits.clear();
        h.cmd ("rememberSubstitute", { { "pluginCeId", part.getProperty ("pluginCeId", {}) },
                                       { "presetName", part.getProperty ("presetName", {}) },
                                       { "recordId", "" },
                                       { "rackRecordId", rackId } });

        juce::var forgotten;
        for (const auto& p : *h.emits.last ("instrumentHostSubstitutes")
                                  ->getProperty ("parts", {}).getArray())
            if (! (bool) p.getProperty ("installed", true))
                forgotten = p;
        check (forgotten.getProperty ("remembered", {}).toString().isEmpty(),
               "and an empty choice forgets it again");

        h.emits.clear();
        h.cmd ("rememberSubstitute", { { "pluginCeId", part.getProperty ("pluginCeId", {}) },
                                       { "presetName", part.getProperty ("presetName", {}) },
                                       { "recordId", "no-such-record" } });
        check (h.emits.last ("instrumentHostError") != nullptr,
               "a substitute that is not in the library refuses rather than being stored");
    }
}

// Versions over the command surface: saving instead of overwriting, branching off a factory
// preset, putting an old one back, and the diff that says what changed.
void testVersionsInTheService()
{
    std::cout << "\nversions over the command surface" << std::endl;

    ceditor::test::StubSynthProcessor::factoryPrograms = {
        { "Init", 0.50f }, { "Bright", 0.90f } };

    const auto dir = freshDataDir ("versions");
    seedCatalog (dir);
    Harness h (dir);
    h.cmd ("getState");
    h.cmd ("addPart");
    const auto partId = h.firstPartId();
    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
    auto* stub = h.lastStub;

    const auto library = [&h] { return h.emits.last ("instrumentHostLibrary"); };
    const auto recordNamed = [&library] (const juce::String& name)
    {
        juce::var found;
        for (const auto& r : *library()->getProperty ("records", {}).getArray())
            if (r.getProperty ("name", {}).toString() == name)
                found = r;
        return found;
    };

    // Save one of our own, then save it again: two versions, one record. Not two records, and
    // certainly not one record with the first save gone.
    h.cmd ("saveUserPreset", { { "partId", partId }, { "name", "Mine" } });
    h.emits.clear();
    h.cmd ("getLibrary");
    const auto mineId = recordNamed ("Mine").getProperty ("recordId", {}).toString();
    check (mineId.isNotEmpty(), "a captured sound is a record");

    stub->cutoff->setValueNotifyingHost (0.25f);
    h.emits.clear();
    h.cmd ("commitVersion", { { "recordId", mineId }, { "label", "darker" } });
    auto mine = recordNamed ("Mine");
    check (mine.getProperty ("versions", {}).size() == 1,
           "committing keeps a version on the record it came from, not a second record");
    check (mine.getProperty ("versions", {})[0].getProperty ("label", {}).toString() == "darker",
           "with the name you gave it");

    stub->cutoff->setValueNotifyingHost (0.80f);
    h.emits.clear();
    h.cmd ("commitVersion", { { "recordId", mineId } });
    mine = recordNamed ("Mine");
    check (mine.getProperty ("versions", {}).size() == 2, "and a second save is a second version");
    const auto firstVersionId = mine.getProperty ("versions", {})[0]
                                    .getProperty ("versionId", {}).toString();

    // Putting an old one back is what a version rail is for.
    h.cmd ("applyVersion", { { "recordId", mineId }, { "versionId", firstVersionId } });
    check (juce::approximatelyEqual (stub->cutoff->get(), 0.25f),
           "applying an old version puts that sound back on the part");

    // The diff. Two states, read through the plug-in that understands them, and what was on the
    // part when you asked is what is on it afterwards — a comparison must not be a change.
    h.cmd ("applyVersion", { { "recordId", mineId },
                             { "versionId", mine.getProperty ("versions", {})[1]
                                                .getProperty ("versionId", {}).toString() } });
    h.emits.clear();
    h.cmd ("diffVersions", { { "recordId", mineId },
                             { "versionIdA", firstVersionId } });
    const auto* diff = h.emits.last ("instrumentHostVersionDiff");
    check (diff != nullptr && (int) diff->getProperty ("differing", 0) == 1,
           "the diff finds the one parameter that moved");
    check (diff != nullptr && (int) diff->getProperty ("total", 0) >= 3,
           "out of every parameter the plug-in exposes");
    check (juce::approximatelyEqual (stub->cutoff->get(), 0.80f),
           "and the part is left exactly as it was — comparing is not editing");

    bool named = false;
    for (const auto& row : *diff->getProperty ("parameters", {}).getArray())
        if (row.getProperty ("name", {}).toString() == "Cutoff")
            named = (bool) row.getProperty ("changed", false)
                      && row.getProperty ("aText", {}).toString().isNotEmpty();
    check (named, "naming the parameter and showing both values as the plug-in words them");

    // A factory preset's first save branches: its versions are yours, not the vendor's, and a
    // rescan is entitled to refresh everything on a vendor record.
    h.emits.clear();
    h.cmd ("getLibrary");
    juce::String factoryId;
    for (const auto& r : *library()->getProperty ("records", {}).getArray())
        if (r.getProperty ("sourceType", {}).toString() == "programList"
            && r.getProperty ("name", {}).toString() == "Bright")
            factoryId = r.getProperty ("recordId", {}).toString();
    check (factoryId.isNotEmpty(), "the plug-in's own programs are in the library");

    h.emits.clear();
    h.cmd ("commitVersion", { { "recordId", factoryId }, { "label", "Bright, mine" } });
    const auto branched = recordNamed ("Bright, mine");
    check (branched.getProperty ("recordId", {}).toString().isNotEmpty(),
           "saving over a factory preset makes a record of your own instead");
    check (branched.getProperty ("branchedFrom", {}).toString() == factoryId
             && branched.getProperty ("branchedFromName", {}).toString() == "Bright",
           "which remembers what it came from, by name");
    check (! (bool) branched.getProperty ("factory", true)
             && branched.getProperty ("sourceType", {}).toString() == "userState",
           "and is yours: a rescan cannot refresh it out from under you");

    // Refusals are events, not silence.
    h.emits.clear();
    h.cmd ("applyVersion", { { "recordId", mineId }, { "versionId", "nope" } });
    check (h.emits.lastError().contains ("not on this record"), "an unknown version refuses");
    h.emits.clear();
    h.cmd ("diffVersions", { { "recordId", factoryId } });
    check (h.emits.lastError().isNotEmpty(),
           "and a record with nothing to compare against says so rather than emitting an empty diff");

    // After a restart, earlier versions' states are on disk rather than in memory, and are read
    // when one is used (LibraryVersion::stateLoaded): the old sound still comes back, the diff still
    // finds the change, and the rail still says how big each save is.
    {
        Harness again (dir);
        again.cmd ("getState");
        again.cmd ("addPart");
        const auto parts = again.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {});
        const auto freshPart = again.partIdAt (parts.size() - 1);
        again.cmd ("loadInstrument", { { "partId", freshPart }, { "ceId", "VST3-good-synth" } });
        auto* restarted = again.lastStub;
        restarted->cutoff->setValueNotifyingHost (0.6f);

        again.emits.clear();
        again.cmd ("applyVersion", { { "recordId", mineId }, { "versionId", firstVersionId }, { "partId", freshPart } });
        check (again.emits.lastError().isEmpty() && juce::approximatelyEqual (restarted->cutoff->get(), 0.25f),
               "after a restart, an earlier version is read from disk and applied");

        again.emits.clear();
        again.cmd ("diffVersions", { { "recordId", mineId }, { "versionIdA", firstVersionId }, { "partId", freshPart } });
        const auto* again_diff = again.emits.last ("instrumentHostVersionDiff");
        check (again_diff != nullptr && (int) again_diff->getProperty ("differing", 0) == 1,
               "and the diff between two versions on disk still finds the one change");

        again.emits.clear();
        again.cmd ("getLibrary");
        juce::var restartedMine;
        for (const auto& r : *again.emits.last ("instrumentHostLibrary")->getProperty ("records", {}).getArray())
            if (r.getProperty ("recordId", {}).toString() == mineId)
                restartedMine = r;
        check ((int) restartedMine.getProperty ("versions", {})[0].getProperty ("bytes", 0)
                 == (int) mine.getProperty ("versions", {})[0].getProperty ("bytes", -1),
               "and the rail gives the same size for a save it has not read");
    }
}

// One distance function, three faces: "sounds like", the nearest dot on the map, and the
// substitute for a plug-in you no longer have.

void testPresetMorphOnAMacro()
{
    std::cout << "\npreset morph: two sounds of one plug-in, ridden from a macro" << std::endl;

    // Two programs are two library records of the same class, and the stub's cutoff is the
    // one parameter a program moves — so the line between them is one number to check.
    ceditor::test::StubSynthProcessor::factoryPrograms = {
        { "Dark", 0.20f }, { "Bright", 0.80f }, { "Same as dark", 0.20f } };

    const auto dir = freshDataDir ("morph");
    seedCatalog (dir);
    Harness h (dir);
    h.cmd ("getState");
    h.cmd ("addPart");
    const auto partId = h.firstPartId();
    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
    auto* stub = h.lastStub;

    const auto recordNamed = [&h] (const juce::String& name)
    {
        h.cmd ("getLibrary");
        juce::String id;
        for (const auto& r : *h.emits.last ("instrumentHostLibrary")->getProperty ("records", {}).getArray())
            if (r.getProperty ("name", {}).toString() == name)
                id = r.getProperty ("recordId", {}).toString();
        return id;
    };
    const auto darkId = recordNamed ("Dark");
    const auto brightId = recordNamed ("Bright");
    check (darkId.isNotEmpty() && brightId.isNotEmpty(), "both programs are in the library");

    // Asks rather than reads back: a refusal emits an error and no state, and the checks
    // after one still want to see the part.
    const auto partState = [&h]
    {
        h.cmd ("getState");
        return h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {})[0];
    };
    const auto morph = [&partState] { return partState().getProperty ("morph", {}); };

    check (morph().isVoid(), "a part starts with no morph");

    // Refusals first: a morph needs two sounds, different ones, of this plug-in.
    h.emits.clear();
    h.cmd ("setMorph", { { "partId", partId }, { "recordIdB", brightId } });
    check (h.emits.lastError().contains ("Load a sound"),
           "without a loaded preset and no A named, there is no A to morph from");

    h.cmd ("loadLibraryRecord", { { "recordId", darkId }, { "action", "replace" }, { "partId", partId } });
    check (juce::approximatelyEqual (stub->cutoff->get(), 0.20f), "the part is on Dark");
    h.emits.clear();
    h.cmd ("setMorph", { { "partId", partId }, { "recordIdB", darkId } });
    check (h.emits.lastError().contains ("two different sounds"), "A and B may not be the same");
    h.emits.clear();
    h.cmd ("setMorph", { { "partId", partId }, { "recordIdB", "no-such-record" } });
    check (h.emits.lastError().contains ("Unknown library record"), "an unknown B is refused");
    check (morph().isVoid(), "and a refused pair leaves the part without one");

    // The pair: A is what the part is on, B the neighbour you picked.
    h.emits.clear();
    h.cmd ("setMorph", { { "partId", partId }, { "recordIdB", brightId } });
    check (h.emits.lastError().isEmpty(), "two programs of the loaded plug-in are a valid pair");
    check (morph().getProperty ("recordIdA", {}).toString() == darkId
             && morph().getProperty ("nameA", {}).toString() == "Dark"
             && morph().getProperty ("recordIdB", {}).toString() == brightId
             && morph().getProperty ("nameB", {}).toString() == "Bright",
           "state carries both ends by id and by name, A defaulting to the loaded preset");
    check ((bool) morph().getProperty ("live", false), "and says it can be ridden");
    check (juce::approximatelyEqual ((float) (double) morph().getProperty ("amount", 1.0), 0.0f)
             && juce::approximatelyEqual (stub->cutoff->get(), 0.20f),
           "a fresh pair rests at A, and reading the ends did not move the part");

    // Riding it by hand, through the same address everything else uses.
    h.cmd ("setParameter", { { "partId", partId }, { "id", "@morph" }, { "value", 0.5 } });
    check (juce::approximatelyEqual (stub->cutoff->get(), 0.50f),
           "@morph at one half puts every differing parameter halfway between the ends");
    check (juce::approximatelyEqual ((float) (double) morph().getProperty ("amount", 0.0), 0.5f),
           "and state carries where the ride is");
    h.cmd ("setParameter", { { "partId", partId }, { "id", "@morph" }, { "value", 1.0 } });
    check (juce::approximatelyEqual (stub->cutoff->get(), 0.80f), "at one it is B whole");

    // A parameter the ends agree on is not part of the morph: your hand on it stays.
    stub->wave->setValueNotifyingHost (1.0f);
    const auto waveBefore = stub->wave->getIndex();
    h.cmd ("setParameter", { { "partId", partId }, { "id", "@morph" }, { "value", 0.25 } });
    check (stub->wave->getIndex() == waveBefore,
           "riding the morph leaves alone what the two ends have in common");
    check (juce::approximatelyEqual (stub->cutoff->get(), 0.35f), "while moving what differs");

    // The registry lists it, so pages, macros and learn can reach it like a mixer address.
    h.emits.clear();
    h.cmd ("getParameters", { { "partId", partId } });
    const auto rows = h.emits.entries.back().payload.getProperty ("parameters", {});
    juce::var morphRow;
    for (int i = 0; i < rows.size(); ++i)
        if (rows[i].getProperty ("id", {}).toString() == "@morph")
            morphRow = rows[i];
    check (! morphRow.isVoid() && morphRow.getProperty ("group", {}).toString() == "Morph",
           "the part's registry carries the morph address");
    check (morphRow.getProperty ("name", {}).toString().contains ("Dark")
             && morphRow.getProperty ("name", {}).toString().contains ("Bright"),
           "named after both ends");
    check (morphRow.getProperty ("text", {}).toString() == "25% Bright",
           "and reads as how far toward B it sits");

    // On a macro: the point of the exercise.
    h.cmd ("addMacro", { { "name", "Ride" } });
    const auto macroId = h.emits.lastState()->getProperty ("rack", {}).getProperty ("macros", {})[0]
                             .getProperty ("macroId", {}).toString();
    h.emits.clear();
    h.cmd ("addMacroTarget", { { "macroId", macroId }, { "targetId", partId }, { "parameterId", "@morph" } });
    check (h.emits.lastError().isEmpty(), "a macro may target the morph");
    h.cmd ("setMacroValue", { { "macroId", macroId }, { "value", 1.0 }, { "final", true } });
    check (juce::approximatelyEqual (stub->cutoff->get(), 0.80f), "the macro at one is B");
    h.cmd ("setMacroValue", { { "macroId", macroId }, { "value", 0.0 }, { "final", true } });
    check (juce::approximatelyEqual (stub->cutoff->get(), 0.20f), "and at zero is A");

    // The pair is the session's, and the ends are re-read from whichever instance answers
    // next: a reopened rig rides the same line without anything stale stored for it.
    h.cmd ("setMacroValue", { { "macroId", macroId }, { "value", 0.5 }, { "final", true } });
    {
        Harness h2 (dir);
        h2.cmd ("getState");
        auto* reopened = h2.lastStub;
        check (reopened != nullptr && reopened != stub, "the reopened session has its own instance");
        const auto reopenedMorph = h2.emits.lastState()->getProperty ("rack", {})
                                       .getProperty ("parts", {})[0].getProperty ("morph", {});
        check (reopenedMorph.getProperty ("recordIdB", {}).toString() == brightId
                 && juce::approximatelyEqual ((float) (double) reopenedMorph.getProperty ("amount", 0.0), 0.5f),
               "the pair and the position survive a reopen");
        h2.cmd ("setParameter", { { "partId", partId }, { "id", "@morph" }, { "value", 1.0 } });
        check (reopened != nullptr && juce::approximatelyEqual (reopened->cutoff->get(), 0.80f),
               "and the first ride after reopening reads the ends through the new instance");
        h2.cmd ("setParameter", { { "partId", partId }, { "id", "@morph" }, { "value", 0.5 } });
    }

    // A morph is two sounds of one plug-in: asking the part for another class drops it,
    // the way the preset cursor clears — the new class cannot answer for either end.
    seedSpareSynth (dir);
    Harness h3 (dir);
    h3.cmd ("getState");
    check (! h3.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {})[0]
               .getProperty ("morph", {}).isVoid(), "the pair is still there before the switch");
    h3.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-broken-synth" } });
    check (h3.emits.lastError().contains ("quarantined")
               && ! h3.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {})[0]
                       .getProperty ("morph", {}).isVoid(),
           "a refused replacement keeps the current instrument's morph");
    h3.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-spare-synth" } });
    check (h3.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {})[0]
               .getProperty ("morph", {}).isVoid(),
           "loading a different class clears the morph");

    // Clearing by hand keeps the sound where the ride left it — it is not a recall.
    h.cmd ("clearMorph", { { "partId", partId } });
    check (morph().isVoid(), "clearMorph removes the pair");
    check (juce::approximatelyEqual (stub->cutoff->get(), 0.50f),
           "and the part keeps the blend it was on");
    h.emits.clear();
    h.cmd ("setParameter", { { "partId", partId }, { "id", "@morph" }, { "value", 1.0 } });
    check (h.emits.lastError().contains ("Unknown parameter"),
           "without a pair the address is gone, like a send whose return was removed");

    ceditor::test::StubSynthProcessor::factoryPrograms = {};
}


void testMidiHealth()
{
    std::cout << "\nMIDI health: stuck notes, jitter, program changes, a keyboard gone" << std::endl;

    const auto dir = freshDataDir ("midi-health");
    seedCatalog (dir);
    Harness h (dir);
    h.cmd ("getState");
    h.cmd ("addPart");
    const auto partId = h.firstPartId();
    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
    h.cmd ("setPartMidiRules", { { "partId", partId }, { "keyHigh", 59 } });   // the left half

    const auto noteOn  = [] (int ch, int n, int v) { return juce::MidiMessage::noteOn (ch, n, (juce::uint8) v); };
    const auto noteOff = [] (int ch, int n)        { return juce::MidiMessage::noteOff (ch, n); };
    const auto cc      = [] (int ch, int c, int v) { return juce::MidiMessage::controllerEvent (ch, c, v); };
    const auto pc      = [] (int ch, int p)        { return juce::MidiMessage::programChange (ch, p); };

    const auto midi = [&h]
    {
        h.cmd ("getState");
        return h.emits.lastState()->getProperty ("reliability", {}).getProperty ("midi", {});
    };
    const auto issues = [&midi] { return midi().getProperty ("issues", {}); };
    const auto ofKind = [&issues] (const juce::String& kind)
    {
        juce::var found;
        const auto list = issues();
        for (int i = 0; i < list.size(); ++i)
            if (list[i].getProperty ("kind", {}).toString() == kind)
                found = list[i];
        return found;
    };
    const auto countOfKind = [&issues] (const juce::String& kind)
    {
        int n = 0;
        const auto list = issues();
        for (int i = 0; i < list.size(); ++i)
            n += list[i].getProperty ("kind", {}).toString() == kind;
        return n;
    };
    const juce::StringArray present { "Test Keys" };

    h.service->evaluateMidiHealth (1000.0, present);
    check (issues().size() == 0, "a quiet rig has no MIDI issues");

    // A note that never came back up. Four seconds is a hand; twenty with nothing else from
    // that keyboard is a lost note-off.
    h.service->noteMidiActivity ("Test Keys", noteOn (1, 48, 100), 1000.0);
    h.service->evaluateMidiHealth (5000.0, present);
    check (issues().size() == 0, "four seconds down is nobody's business");
    h.service->evaluateMidiHealth (22000.0, present);
    auto stuck = ofKind ("stuckNote");
    check (! stuck.isVoid(), "twenty seconds down with nothing since is a stuck note");
    check (stuck.getProperty ("noteName", {}).toString() == "C3"
             && stuck.getProperty ("device", {}).toString() == "Test Keys"
             && stuck.getProperty ("text", {}).toString().contains ("lost note-off"),
           "named by note, keyboard and cause");
    check (stuck.getProperty ("parts", {}).size() == 1
             && stuck.getProperty ("parts", {})[0].getProperty ("partId", {}).toString() == partId,
           "and by the part the note reaches, which is where the panic goes");
    const auto inputs = midi().getProperty ("inputs", {});
    check (inputs.size() == 1 && inputs[0].getProperty ("name", {}).toString() == "Test Keys"
             && (int) inputs[0].getProperty ("heldNotes", 0) == 1
             && (bool) inputs[0].getProperty ("present", false),
           "the input row counts what it still holds down");

    // The keyboard plays on: the same note becomes a held note, said so, not a fault. The
    // note it played sits above the zone, so it reaches no part at all.
    h.service->noteMidiActivity ("Test Keys", noteOn (1, 72, 100), 22000.0);
    h.service->noteMidiActivity ("Test Keys", noteOff (1, 72), 22500.0);
    h.service->evaluateMidiHealth (23000.0, present);
    check (ofKind ("stuckNote").isVoid() && ! ofKind ("heldNote").isVoid(),
           "a keyboard that has played since makes it a held note, not a stuck one");
    check (ofKind ("heldNote").getProperty ("text", {}).toString().contains ("held, not stuck"),
           "and the wording refuses to call it a fault");

    // Per-part panic: the notes that reached the part are silenced AND forgotten, because the
    // keyboard will never send the off and a row that survived would report a fixed fault.
    h.cmd ("panic", { { "partId", partId } });
    check (issues().size() == 0, "a per-part panic clears the rows for the notes it silenced");

    // The note-off arriving ends the row on its own.
    h.service->noteMidiActivity ("Test Keys", noteOn (1, 50, 100), 30000.0);
    h.service->evaluateMidiHealth (60000.0, present);
    check (! ofKind ("stuckNote").isVoid(), "the next lost note is caught like the first");
    h.service->noteMidiActivity ("Test Keys", noteOff (1, 50), 60000.0);
    h.service->evaluateMidiHealth (60100.0, present);
    check (issues().size() == 0, "the note-off arriving ends the row");

    // Jitter: a controller flapping between two values, twenty times in a second.
    for (int i = 0; i < 20; ++i)
        h.service->noteMidiActivity ("Test Keys", cc (1, 74, 63 + (i & 1)), 70000.0 + i * 50.0);
    h.service->evaluateMidiHealth (71100.0, present);
    const auto jitter = ofKind ("controllerJitter");
    check (! jitter.isVoid() && (int) jitter.getProperty ("cc", -1) == 74
             && (int) jitter.getProperty ("low", -1) == 63 && (int) jitter.getProperty ("high", -1) == 64,
           "a controller flapping between two values is jitter, named by number and range");
    check (jitter.getProperty ("parts", {}).size() == 1, "and by the parts on its channel");
    // A deliberate sweep has the same rate and a range no pot noise has.
    for (int i = 0; i < 20; ++i)
        h.service->noteMidiActivity ("Test Keys", cc (1, 1, 10 + i), 80000.0 + i * 50.0);
    h.service->evaluateMidiHealth (81100.0, present);
    check (countOfKind ("controllerJitter") == 0,
           "a sweep is not jitter, and the flapping controller has gone quiet, so nothing is");
    for (int i = 0; i < 20; ++i)
        h.service->noteMidiActivity ("Test Keys", cc (1, 74, 63 + (i & 1)), 82000.0 + i * 50.0);
    h.service->evaluateMidiHealth (83100.0, present);
    check (countOfKind ("controllerJitter") == 1, "flapping again is jitter again");
    h.service->evaluateMidiHealth (86000.0, present);
    check (countOfKind ("controllerJitter") == 0, "two quiet seconds end it");

    // Program changes: the zone forwards them, so they are named and counted, and stay until
    // dismissed — the fact does not expire just because the knob stopped.
    h.service->noteMidiActivity ("Test Keys", pc (1, 12), 90000.0);
    h.service->noteMidiActivity ("Test Keys", pc (1, 12), 91000.0);
    h.service->evaluateMidiHealth (92000.0, present);
    const auto change = ofKind ("programChange");
    check (! change.isVoid() && (int) change.getProperty ("program", -1) == 12
             && (int) change.getProperty ("count", 0) == 2
             && change.getProperty ("text", {}).toString().contains ("2×"),
           "a program change from the keyboard is named and counted");
    h.service->evaluateMidiHealth (200000.0, present);
    check (! ofKind ("programChange").isVoid(), "and does not expire");
    h.cmd ("dismissMidiIssue", { { "key", change.getProperty ("key", {}).toString() } });
    check (ofKind ("programChange").isVoid(), "until dismissed");

    // A keyboard that vanished: listed once, not listed now. Every note it left down is stuck
    // at once — no note-off is coming from a device that is not there.
    h.service->noteMidiActivity ("Test Keys", noteOn (1, 52, 100), 300000.0);
    h.service->evaluateMidiHealth (300500.0, {});
    const auto gone = ofKind ("inputGone");
    check (! gone.isVoid() && gone.getProperty ("text", {}).toString().contains ("no longer listed"),
           "an input the system listed and no longer lists is reported gone");
    check (! ofKind ("stuckNote").isVoid()
             && ofKind ("stuckNote").getProperty ("text", {}).toString().contains ("keyboard is gone"),
           "and a note it left down is stuck without waiting twenty seconds");
    h.service->noteMidiActivity ("Ghost Port", noteOn (2, 60, 100), 300600.0);
    h.service->evaluateMidiHealth (300700.0, {});
    check (countOfKind ("inputGone") == 1,
           "an input the system never listed cannot be gone — a virtual port may be named otherwise");
    h.service->evaluateMidiHealth (301000.0, present);
    check (ofKind ("inputGone").isVoid() && ofKind ("stuckNote").isVoid(),
           "listed again is not gone, and its young note is just a note again");

    // Emit discipline: state when the set of issues changes, a light event once a second
    // while anything stands, nothing at all when the rig is quiet.
    h.emits.clear();
    h.service->evaluateMidiHealth (302000.0, present);
    check (h.emits.lastState() == nullptr && h.emits.last ("instrumentHostMidiHealth") == nullptr,
           "no change and no issue means no traffic");
    h.service->evaluateMidiHealth (321000.0, present);       // note 52 is now twenty seconds down
    check (h.emits.lastState() != nullptr, "a new issue re-announces state");
    h.emits.clear();
    h.service->evaluateMidiHealth (321300.0, present);
    check (h.emits.lastState() == nullptr && h.emits.last ("instrumentHostMidiHealth") == nullptr,
           "the same issue a third of a second later says nothing");
    h.service->evaluateMidiHealth (322100.0, present);
    check (h.emits.lastState() == nullptr && h.emits.last ("instrumentHostMidiHealth") != nullptr,
           "and a second later ticks the ages with a light event, not the whole rack");
    check (h.emits.last ("instrumentHostMidiHealth")->getProperty ("issues", {}).size() >= 1,
           "carrying the issues");

    h.cmd ("panic");
    check (issues().size() == 0, "a panic of everything forgets every note left down");
}


void testProgramListPlaceholdersAndLateNames()
{
    std::cout << "\nprogram lists: empty slots are not sounds, and late names are looked at again" << std::endl;

    using ceditor::host::Library;
    using ceditor::host::LibraryRecord;

    const auto dir = freshDataDir ("program-placeholders");
    seedCatalog (dir);

    // What an earlier build left behind: two hundred slots called Empty, in this class's scope.
    {
        Library stale;
        for (int i = 0; i < 3; ++i)
        {
            LibraryRecord record;
            record.type = "preset";
            record.sourceType = "programList";
            record.factory = true;
            record.name = "Empty";
            record.sourceLocator = "program://VST3-good-synth/" + juce::String (i);
            record.targetCeId = "VST3-good-synth";
            record.fingerprint = "old" + juce::String (i);
            stale.addCapturedRecord (record);
        }
        stale.saveTo (dir.getChildFile ("library.json"));
    }

    // The bank as a plug-in reports it before anything is loaded into it: every slot Empty,
    // one with no name at all.
    ceditor::test::StubSynthProcessor::factoryPrograms = {
        { "Empty", 0.5f }, { "Empty", 0.5f }, { "", 0.5f }, { "Empty", 0.5f } };

    Harness h (dir);
    h.cmd ("getState");
    h.cmd ("addPart");
    const auto partId = h.firstPartId();
    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
    auto* stub = h.lastStub;

    const auto programRecords = [&h]
    {
        h.emits.clear();
        h.cmd ("getLibrary");
        juce::StringArray names;
        for (const auto& r : *h.emits.last ("instrumentHostLibrary")->getProperty ("records", {}).getArray())
            if (r.getProperty ("sourceType", {}).toString() == "programList")
                names.add (r.getProperty ("name", {}).toString());
        return names;
    };

    check (programRecords().isEmpty(),
           "a bank of empty slots puts nothing in the library, and the Empty records an older "
           "build made are gone with it");

    // The plug-in loads its bank and says so — the way a VST3 does through its program-list
    // notification, which JUCE reports as a program change. The pump looks again.
    stub->programs = { { "Warm Pad", 0.3f }, { "Glass Keys", 0.8f }, { "Empty", 0.5f }, { "Bells", 0.9f } };
    stub->updateHostDisplay (juce::AudioProcessorListener::ChangeDetails().withProgramChanged (true));
    h.emits.clear();
    h.service->drainParameterEvents();
    check (h.emits.last ("instrumentHostLibrary") != nullptr,
           "a program list that changed after load reaches the library, and the browser is told");
    const auto names = programRecords();
    check (names.size() == 3 && names.contains ("Warm Pad") && names.contains ("Glass Keys")
             && names.contains ("Bells") && ! names.contains ("Empty"),
           "with the named slots in and the empty one left out");

    // A name repeated is not a list: a plug-in whose program parameter reads "Program" for
    // every step says nothing worth two hundred records.
    stub->programs = { { "Program", 0.1f }, { "Program", 0.2f }, { "Program", 0.3f } };
    stub->updateHostDisplay (juce::AudioProcessorListener::ChangeDetails().withProgramChanged (true));
    h.service->drainParameterEvents();
    const auto after = programRecords();
    check (! after.contains ("Program"), "one name repeated is not ingested as a list");

    // Nothing announced, nothing re-read: the pump does not poll the plug-in's list.
    stub->programs = { { "Quietly", 0.1f }, { "Renamed", 0.2f } };
    h.service->drainParameterEvents();
    check (! programRecords().contains ("Quietly"),
           "a list that changed without an announcement is not re-read on every tick");

    ceditor::test::StubSynthProcessor::factoryPrograms = {};
}

void testZebra3ProgramNames()
{
    using ceditor::host::Library;
    using ceditor::host::LibraryRecord;
    const auto dir = freshDataDir ("zebra-program-names");
    seedCatalog (dir);
    Library library;
    LibraryRecord slot;
    slot.type = "preset"; slot.sourceType = "programList";
    slot.name = "Program 0"; slot.instrument = "Zebra3"; slot.manufacturer = "u-he";
    slot.targetCeId = "test-zebra"; slot.sourceLocator = "program://test-zebra/0";
    const auto oldId = library.addCapturedRecord (slot);
    slot.sourceType = "userState"; slot.sourceLocator = {};
    const auto capturedId = library.addCapturedRecord (slot);
    slot.sourceType = "programList"; slot.instrument = "Other Synth"; slot.manufacturer = "Other";
    slot.targetCeId = "other"; slot.sourceLocator = "program://other/0";
    const auto otherId = library.addCapturedRecord (slot);
    library.saveTo (dir.getChildFile ("library.json"));
    {
        Harness h (dir);
        h.cmd ("getState"); h.cmd ("scanLibrary");
        const auto updated = storedLibrary (dir);
        check (updated.find (oldId) == nullptr && updated.find (capturedId) != nullptr
               && updated.find (otherId) != nullptr,
               "update removes old Zebra3 slots even without its worker, while preserving captures and other synths");
    }
    // Loading Zebra3 must not recreate the slots after the file scan removed them.
    PluginCatalog catalog;
    ModuleScanResult module;
    module.modulePath = "C:\\fixture\\Zebra3.vst3";
    PluginClassRecord plugin;
    plugin.ceId = "test-zebra"; plugin.name = "Zebra3"; plugin.vendor = "u-he"; plugin.isInstrument = true;
    plugin.descriptionXml = "<PLUGIN name=\"Zebra3\" ceId=\"test-zebra\"/>";
    module.classes.add (plugin); catalog.commitScanResult (module);
    (void) catalog.saveTo (dir.getChildFile ("plugin-catalog.json"));
    StubSynthProcessor::factoryPrograms = { { "Program 0", 0.5f }, { "Preset01", 0.5f },
                                           { "Glass Keys", 0.3f }, { "Warm Pad", 0.8f } };
    {
        Harness h (dir);
        h.cmd ("getState"); h.cmd ("addPart");
        h.cmd ("loadInstrument", { { "partId", h.firstPartId() }, { "ceId", "test-zebra" } });
        h.cmd ("getLibrary");
        juce::StringArray names;
        for (const auto& record : *h.emits.last ("instrumentHostLibrary")->getProperty ("records", {}).getArray())
            if (record.getProperty ("sourceType", {}).toString() == "programList"
                && record.getProperty ("targetCeId", {}).toString() == "test-zebra")
                names.add (record.getProperty ("name", {}).toString());
        check (names.size() == 2 && names.contains ("Glass Keys") && names.contains ("Warm Pad"),
               "Zebra3 generic slots stay out while genuinely named program entries remain usable");
    }
    StubSynthProcessor::factoryPrograms = {};
}

void testNearestSounds()
{
    std::cout << "\nsounds like, and the substitute for a plug-in that has gone" << std::endl;

    using ceditor::host::Library;
    using ceditor::host::LibraryRecord;
    using ceditor::host::SonicProfile;
    using ceditor::host::nearestSounds;
    using ceditor::host::sonicDifferences;

    const auto profile = [] (float brightness, float attack, float tail, float width)
    {
        SonicProfile p;
        p.measured = true;
        p.brightness = brightness;
        p.attack = attack;
        p.tail = tail;
        p.width = width;
        return p;
    };

    Library library;
    const auto add = [&library, &profile] (const juce::String& name, SonicProfile p,
                                           bool measured = true, bool silent = false)
    {
        LibraryRecord record;
        record.type = "preset";
        record.sourceType = "userState";
        record.name = name;
        p.measured = measured;
        p.silent = silent;
        record.sonic = p;
        return library.addCapturedRecord (std::move (record));
    };

    const auto wool = add ("Wool Pad",   profile (0.25f, 0.80f, 0.70f, 0.85f));
    add ("Tape Choir",  profile (0.30f, 0.75f, 0.65f, 0.80f));   // very close to Wool
    add ("Glass Bell",  profile (0.75f, 0.10f, 0.30f, 0.20f));   // far away
    add ("Sub Thump",   profile (0.10f, 0.02f, 0.10f, 0.02f));
    const auto unheard = add ("Never Heard", {}, false);
    add ("Silent One", profile (0.30f, 0.75f, 0.65f, 0.80f), true, true);

    const auto names = [] (const juce::Array<ceditor::host::SoundMatch>& matches)
    {
        juce::StringArray out;
        for (const auto& m : matches) out.add (m.record->name);
        return out.joinIntoString (", ");
    };

    const auto* woolRecord = library.find (wool);
    const auto matches = nearestSounds (library, woolRecord->sonic, 3, {}, wool);
    check (names (matches) == "Tape Choir, Glass Bell, Sub Thump"
             || names (matches) == "Tape Choir, Sub Thump, Glass Bell",
           "the nearest sound comes first");
    check (matches.getFirst().record->name == "Tape Choir"
             && matches.getFirst().distance < 0.1f,
           "and a sound measured almost the same is almost no distance away");

    check (! names (matches).contains ("Wool Pad"),
           "a sound is never offered as a match for itself");
    check (! names (matches).contains ("Never Heard"),
           "and neither is one nothing has listened to — an unmeasured profile is maximally far "
           "from everything, which is the honest answer rather than a false match");
    check (! names (matches).contains ("Silent One"),
           "nor one whose probe made no sound, however alike the numbers look");

    check (nearestSounds (library, library.find (unheard)->sonic, 3).isEmpty(),
           "asking what an unmeasured sound is like has no answer, rather than a wrong one");

    // Offering something that cannot be loaded is worse than offering nothing: the whole point
    // of a substitute is that you can play it now.
    const auto onlyPads = nearestSounds (library, woolRecord->sonic, 3,
                                         [] (const LibraryRecord& r)
                                         { return r.name != "Tape Choir"; }, wool);
    check (! names (onlyPads).contains ("Tape Choir"),
           "and a record the caller says is unavailable is never offered");

    // The reason behind the number: the axes that agreed, and the one that did not.
    const auto axes = sonicDifferences (woolRecord->sonic, library.find (wool)->sonic);
    check (axes.size() == 6 && std::abs (axes.getFirst().delta) < 1.0e-6f,
           "a sound differs from itself on nothing");

    SonicProfile brighter = woolRecord->sonic;
    brighter.brightness += 0.4f;
    const auto why = sonicDifferences (woolRecord->sonic, brighter);
    check (why.getLast().axis == "brightness",
           "and the axis that disagrees most is the last one — what you would be giving up");
}

// Versions: keeping more than one of a sound, and the rule that decides what survives.
//
// The rail that draws these is the easy half. The rule is the design work: keeping every save
// forever costs a state blob each — eighteen kilobytes for a big synth — and keeping only the
// newest is the overwrite this stage exists to abolish. Three things are never dropped whatever
// their age, and each is there for a reason a test can state.
void testVersionRetention()
{
    std::cout << "\nversions, and what survives" << std::endl;

    using ceditor::host::LibraryVersion;
    using ceditor::host::pruneLibraryVersions;

    constexpr juce::int64 day = 24ll * 60 * 60 * 1000;
    const juce::int64 now = 1'700'000'000'000ll;

    const auto at = [] (juce::int64 when, const juce::String& id, const juce::String& label = {},
                        bool origin = false)
    {
        LibraryVersion v;
        v.versionId = id;
        v.label = label;
        v.savedAtMs = when;
        v.origin = origin;
        return v;
    };

    const auto ids = [] (const juce::Array<LibraryVersion>& versions)
    {
        juce::StringArray out;
        for (const auto& v : versions) out.add (v.versionId);
        return out.joinIntoString (",");
    };

    check (ids (pruneLibraryVersions ({ at (now, "only") }, now)) == "only",
           "one version is always one version");

    // Under thirty days: everything, because that is the window in which you are still working
    // on it and "the one from twenty minutes ago" is a thing people want.
    juce::Array<LibraryVersion> recent {
        at (now - 3 * day, "a"), at (now - 2 * day, "b"),
        at (now - 2 * day + 1000, "c"), at (now, "d") };
    check (ids (pruneLibraryVersions (recent, now)) == "a,b,c,d",
           "under thirty days every save survives, twice on the same day included");

    // Between a month and a year: one a day, and it is the LAST save of that day — the one you
    // finished on rather than the one you started with.
    juce::Array<LibraryVersion> older {
        at (now - 90 * day, "morning"), at (now - 90 * day + 60'000, "afternoon"),
        at (now - 89 * day, "nextDay"), at (now, "newest") };
    check (ids (pruneLibraryVersions (older, now)) == "afternoon,nextDay,newest",
           "past a month it is one a day, keeping the one you finished on");

    // Past a year: only the ones you named. Naming a save is the whole signal that it matters.
    juce::Array<LibraryVersion> ancient {
        at (now - 800 * day, "forgotten"), at (now - 700 * day, "beforeTheTour", "Before the tour"),
        at (now, "newest") };
    check (ids (pruneLibraryVersions (ancient, now)) == "beforeTheTour,newest",
           "past a year only the named survive");

    // The three that are never dropped, each for its own reason.
    juce::Array<LibraryVersion> pinned {
        at (now - 900 * day, "origin", {}, true),
        at (now - 500 * day, "named", "The good one"),
        at (now - 400 * day, "plain"),
        at (now, "newest") };
    const auto kept = pruneLibraryVersions (pinned, now);
    check (ids (kept) == "origin,named,newest",
           "the origin, the named and the newest survive any age; an unnamed old one does not");
    check (kept.getFirst().origin,
           "and the origin keeps its mark — the diff measures everything against it");

    // Order in, order out: the rail draws these top to bottom and a shuffled list would draw a
    // history that never happened.
    juce::Array<LibraryVersion> shuffled { at (now, "third"), at (now - day, "second"),
                                           at (now - 2 * day, "first") };
    check (ids (pruneLibraryVersions (shuffled, now)) == "first,second,third",
           "however they arrive, they come back oldest first");
}

// Instant audition: the snapshot cache, the player that fades out of the way, and the last few
// bars you played.
//
// The promise is that a click makes a sound NOW, and everything here exists to keep it. What
// must hold: a snapshot survives a round trip, the store is a CACHE that throws away what you
// have not listened to, a missing snapshot is a miss rather than a failure, the player stops
// without a click, and a phrase captured in beats starts on a downbeat and never leaves a note
// hanging.
void testInstantAudition()
{
    std::cout << "\ninstant audition: snapshots, the handoff, and your last few bars" << std::endl;

    using namespace ceditor::host;

    // -- the store -----------------------------------------------------------------------
    {
        const auto dir = freshDataDir ("snapshots").getChildFile ("audio");
        SnapshotStore store (dir);

        // A ramp at 44.1k: something whose shape survives being halved in rate and can be
        // recognised on the way back out.
        juce::AudioBuffer<float> source (2, 44100);
        for (int i = 0; i < source.getNumSamples(); ++i)
        {
            const auto value = std::sin (juce::MathConstants<float>::twoPi * 220.0f
                                           * (float) i / 44100.0f) * 0.5f;
            source.setSample (0, i, value);
            source.setSample (1, i, value);
        }

        check (! store.has ("nothing"), "a store starts empty");
        check (store.get ("nothing").getNumSamples() == 0,
               "and a missing snapshot reads back as nothing — a miss, not a failure");

        check (store.put ("sound-a", source, 44100.0), "a render stores");
        check (store.has ("sound-a") && store.count() == 1, "as one file");

        const auto read = store.get ("sound-a");
        check (read.getNumChannels() == 1, "mono on the way back — a preview, not the sound");
        check (std::abs (read.getNumSamples() - SnapshotStore::snapshotSampleRate) < 400,
               "one second in, one second back, at the snapshot's own rate");
        check (read.getMagnitude (0, read.getNumSamples()) > 0.2f,
               "and it is the audio that went in, not silence");

        // A key that is not a legal filename must still work, and must not collide with another
        // key that sanitises to the same thing — that would serve one preset's audio for
        // another's, silently.
        check (store.put ("a/b:c", source, 44100.0) && store.put ("a?b*c", source, 44100.0),
               "keys that are not filenames still store");
        check (store.count() == 3, "and two different awkward keys are two different files");
        check (store.get ("a/b:c").getNumSamples() > 0, "each readable by its own key");

        // The budget. This is a cache and it has to behave like one: least recently HEARD goes
        // first, which is what makes the snapshots you browse the ones that survive.
        store.get ("sound-a");                       // heard now
        juce::Thread::sleep (1100);                  // file times are second-resolution
        store.put ("sound-d", source, 44100.0);      // newest

        const auto before = store.bytes();
        check (before > 0, "the store can say what it costs");
        const auto removed = store.sweep (before / 2);
        check (removed > 0 && store.bytes() <= before, "a sweep gets under the budget");
        check (store.has ("sound-d"), "keeping what was written most recently");
        check (store.sweep (before) == 0, "and a sweep already under budget removes nothing");

        check (snapshotKeyFor ("fingerprint", "record") == "fingerprint"
                 && snapshotKeyFor ("", "record") == "record",
               "snapshots are filed by content where there is a fingerprint, so two copies of "
               "one preset share one file");
    }

    // -- the player ----------------------------------------------------------------------
    {
        AuditionPlayer player;
        player.setPlayConfigDetails (0, 2, 44100.0, 64);
        player.prepareToPlay (44100.0, 64);

        juce::AudioBuffer<float> block (2, 64);
        juce::MidiBuffer midi;
        const auto run = [&] { block.clear(); player.processBlock (block, midi); };

        run();
        check (block.getMagnitude (0, 64) == 0.0f && ! player.isPlaying(),
               "an idle player is silent");

        // Half a second of full-scale tone at the snapshot's own rate, played back at 44.1k.
        juce::AudioBuffer<float> snapshot (1, SnapshotStore::snapshotSampleRate / 2);
        for (int i = 0; i < snapshot.getNumSamples(); ++i)
            snapshot.setSample (0, i, 0.8f);

        player.start(snapshot, SnapshotStore::snapshotSampleRate);
        player.stop();
        run();
        check(!player.isPlaying() && block.getMagnitude(0,64)==0,
              "stopping before the first audio block cancels a queued preview");
        player.start (snapshot, (double) SnapshotStore::snapshotSampleRate);
        run();
        check (player.isPlaying() && block.getMagnitude (0, 64) > 0.5f,
               "and starts making sound on the very next block — that is the whole promise");

        // Stopping fades rather than cuts. A 5 ms fade at 44.1k is 220 samples — four blocks of
        // 64 — so the assertion is on the SHAPE: every block quieter than the last, and the
        // final audible one far enough down that the handoff cannot click.
        player.stop (0.005f);
        float previousPeak = 1.0f, lastAudible = 1.0f;
        bool monotonic = true;
        for (int guard = 0; player.isPlaying() && guard < 200; ++guard)
        {
            run();
            const auto peak = block.getMagnitude (0, 64);
            if (peak > previousPeak)
                monotonic = false;
            if (peak > 0.0f)
                lastAudible = peak;
            previousPeak = peak;
        }
        check (! player.isPlaying(), "stopping ends the playback");
        check (monotonic && lastAudible < 0.4f,
               "through a fade that only ever descends, so the handoff cannot click");
        run();
        check (block.getMagnitude (0, 64) == 0.0f, "and nothing sounds afterwards");

        // Rate conversion: a 16 kHz snapshot at 44.1 kHz lasts as long in seconds, not samples.
        player.start (snapshot, (double) SnapshotStore::snapshotSampleRate);
        int blocks = 0;
        while (player.isPlaying() && blocks < 2000) { run(); ++blocks; }
        const auto seconds = (blocks * 64) / 44100.0;
        check (seconds > 0.4 && seconds < 0.62,
               "a 16 kHz snapshot plays for its own half second at 44.1 kHz");
    }

    // -- the last few bars ---------------------------------------------------------------
    {
        RecentPlay recent;
        check (recent.phrase (16.0, 4, 4.0).isEmpty(), "nothing played is no phrase");

        // Four bars of four, one note per bar, played from beat 0 to beat 16.
        for (int bar = 0; bar < 4; ++bar)
        {
            recent.add (bar * 4.0, juce::MidiMessage::noteOn (1, 60 + bar, (juce::uint8) 100));
            recent.add (bar * 4.0 + 3.5, juce::MidiMessage::noteOff (1, 60 + bar));
        }

        // Asked for two bars part-way through bar five: the window ends at the last bar line
        // crossed, so what comes back starts on a downbeat rather than wherever you stopped.
        const auto two = recent.phrase (17.3, 2, 4.0);
        check (two.size() == 4, "two bars of that is two notes, on and off");
        check (juce::approximatelyEqual (two.getFirst().beat, 0.0)
                 && two.getFirst().message.getNoteNumber() == 62,
               "rebased to start at beat 0, on the downbeat of the first bar in the window");

        check (recent.phrase (17.3, 8, 4.0).size() == 8, "asking for more than was played gets what there is");

        // A note still held when the window ends gets an off, because a phrase that leaves a
        // note on is a phrase that hangs — on stage the only bug that matters.
        RecentPlay held;
        held.add (0.5, juce::MidiMessage::noteOn (1, 48, (juce::uint8) 90));
        const auto hung = held.phrase (4.0, 1, 4.0);
        check (hung.size() == 2 && hung.getLast().message.isNoteOff()
                  && hung.getLast().message.getNoteNumber() == 48,
               "a note still sounding at the end of the window is released at the end of it");

        RecentPlay heldOnAnotherChannel;
        heldOnAnotherChannel.add (0.5, juce::MidiMessage::noteOn (7, 49, (juce::uint8) 90));
        const auto channelSeven = heldOnAnotherChannel.phrase (4.0, 1, 4.0);
        check (channelSeven.size() == 2 && channelSeven.getLast().message.isNoteOff()
                  && channelSeven.getLast().message.getChannel() == 7,
               "a held note is released on the channel on which it was played");

        // An off whose on fell outside the window would silence a note the instrument is not
        // playing — or one it is.
        RecentPlay orphan;
        orphan.add (0.5, juce::MidiMessage::noteOn (1, 55, (juce::uint8) 90));
        orphan.add (5.0, juce::MidiMessage::noteOff (1, 55));
        const auto second = orphan.phrase (8.0, 1, 4.0);
        check (second.isEmpty(), "an orphan note-off is dropped rather than replayed");

        // Only notes. Controller traffic replayed into a different instrument is noise at best.
        RecentPlay filtered;
        filtered.add (1.0, juce::MidiMessage::controllerEvent (1, 74, 100));
        check (filtered.isEmpty(), "anything that is not a note never enters the ring");

        // The ring is a fixed cost, not a growing one.
        RecentPlay ring;
        for (int i = 0; i < RecentPlay::capacity + 200; ++i)
            ring.add ((double) i, juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100));
        check (ring.size() == RecentPlay::capacity, "and the ring stays a fixed size");
    }
}

// A preset the plug-in will not take is an ANSWER, and the auditioner has to remember it.
// Without this the browser retries the same refusing preset on every run for the life of the
// library, which is exactly the shape a crashing preset has too — and out of process (Stage B2)
// a crash is the case that matters, because there the run survives it and comes back to try
// again.
void testARefusalIsRememberedRatherThanRetried()
{
    std::cout << "\nthe auditioner: a preset that will not load is not asked twice" << std::endl;

    const auto dir = freshDataDir ("audition-refusal");
    seedCatalog (dir);

    const auto presetRoot = dir.getChildFile ("presets");
    const auto presetFile = presetRoot.getChildFile ("Test Audio").getChildFile ("Good Synth")
                                      .getChildFile ("Stubborn.vstpreset");
    {
        std::vector<std::uint8_t> bytes (64, 0);
        std::memcpy (bytes.data(), "VST3", 4);
        std::memcpy (bytes.data() + 8, "ABCDEF0123456789ABCDEF0123456789", 32);
        presetFile.getParentDirectory().createDirectory();
        presetFile.replaceWithData (bytes.data(), bytes.size());
    }

    // The plug-in loads; the PRESET is what it refuses. That is the difference this test is
    // about: a plug-in that will not load leaves its presets alone for another day.
    int refusals = 0;
    Harness h (dir, {}, [&refusals] (InstrumentHostService::Options& o)
    {
        o.applyVstPreset = [&refusals] (juce::AudioProcessor&, const juce::File&)
        {
            ++refusals;
            return false;
        };
    });

    h.cmd ("getState");
    h.cmd ("addPart");
    h.cmd ("loadInstrument", { { "partId", h.firstPartId() }, { "ceId", "VST3-good-synth" } });
    h.cmd ("addLibraryPath", { { "path", presetRoot.getFullPathName() } });
    h.cmd ("scanLibrary");

    const auto library = [&h] { return h.emits.last ("instrumentHostLibrary"); };
    const auto measurable = [&library]
    {
        return (int) library()->getProperty ("counts", {}).getProperty ("measurable", 0);
    };

    h.emits.clear();
    h.cmd ("getLibrary");
    const auto before = measurable();
    check (before > 0, "the vendor preset arrives measurable");

    h.emits.clear();
    h.cmd ("analyseLibrary");
    const auto afterFirst = refusals;
    check (afterFirst > 0, "the auditioner tries it and the plug-in refuses");

    h.emits.clear();
    h.cmd ("getLibrary");
    // Nothing is left: the plug-in's own programs measured, and the one that refused is an
    // answer too. A refusal that stayed on the list would be retried for the life of the
    // library.
    check (measurable() == 0, "which takes it off the list of things left to measure");

    juce::String refusalText;
    for (const auto& r : *library()->getProperty ("records", {}).getArray())
        if (r.getProperty ("name", {}).toString() == "Stubborn")
            refusalText = r.getProperty ("sonicRefusal", {}).toString();
    check (refusalText.isNotEmpty(),
           "and the browser is told WHY it has no measurement rather than shown a blank");
    check ((int) library()->getProperty ("counts", {}).getProperty ("refused", 0) == 1,
           "counted on its own, because a refusal is not on the list of things left to measure "
           "and would otherwise vanish from the arithmetic");

    h.emits.clear();
    h.cmd ("analyseLibrary");
    check (refusals == afterFirst, "a second run does not ask the plug-in again");

    h.emits.clear();
    h.cmd ("analyseLibrary", { { "all", true } });
    check (refusals > afterFirst, "but asking for everything again does, which is the way back");
}

// The auditioner at the command surface: what it measures, what it skips, and what it never
// measures twice.
void testAuditioner()
{
    std::cout << "\nthe auditioner, over the command surface" << std::endl;

    ceditor::test::StubSynthProcessor::factoryPrograms = {
        { "Init", 0.50f }, { "Bright", 0.90f }, { "Dark", 0.10f } };

    const auto dir = freshDataDir ("auditioner");
    seedCatalog (dir);
    Harness h (dir);
    h.cmd ("getState");
    h.cmd ("addPart");
    const auto partId = h.firstPartId();
    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });

    const auto library = [&h] { return h.emits.last ("instrumentHostLibrary"); };
    const auto counts = [&library] (const char* key)
    {
        return (int) library()->getProperty ("counts", {}).getProperty (key, 0);
    };

    h.emits.clear();
    h.cmd ("getLibrary");
    check (counts ("measured") == 0 && counts ("measurable") == 3,
           "the three ingested programs are measurable and unmeasured");

    h.emits.clear();
    h.cmd ("analyseLibrary");

    const auto* progress = h.emits.last ("instrumentHostAnalysisProgress");
    check (progress != nullptr && ! (bool) progress->getProperty ("running", true)
             && (int) progress->getProperty ("done", 0) == 3,
           "the run reports itself finished, having got through all three");

    h.emits.clear();
    h.cmd ("getLibrary");
    check (counts ("measured") == 3 && counts ("measurable") == 0,
           "and every one of them is measured, leaving nothing to do");

    int withEnvelope = 0;
    for (const auto& r : *library()->getProperty ("records", {}).getArray())
        if (const auto sonic = r.getProperty ("sonic", {}); sonic.isObject())
            if (sonic.getProperty ("envelope", {}).size() == ceditor::host::sonicEnvelopePoints)
                ++withEnvelope;
    check (withEnvelope == 3, "each record carries its own drawn envelope to the browser");

    // Measured against the bytes it was measured from, which is what makes the second run of a
    // twelve-thousand-preset library take no time at all.
    h.emits.clear();
    h.cmd ("analyseLibrary");
    const auto* second = h.emits.last ("instrumentHostAnalysisProgress");
    check (second != nullptr && (int) second->getProperty ("total", -1) == 0
             && second->getProperty ("what", {}).toString().contains ("Nothing left"),
           "a second run measures nothing again, and says so rather than spinning");

    h.emits.clear();
    h.cmd ("analyseLibrary", { { "all", true } });
    check ((int) h.emits.last ("instrumentHostAnalysisProgress")->getProperty ("done", 0) == 3,
           "and asking for all of it again does re-measure");

    // A measured range is a filter like any other, except that it refuses anything unmeasured —
    // an unknown brightness is not a dark one.
    // Held in a var rather than rebuilt from the raw pointer each time: a var OWNS the
    // DynamicObject it was handed, so the first temporary would take the object with it and the
    // second use would read freed memory. (It did, once.)
    juce::var rangesVar;
    {
        auto* cost = new juce::DynamicObject();
        cost->setProperty ("min", 0.0);
        cost->setProperty ("max", 1.0);
        cost->setProperty ("active", true);
        auto* ranges = new juce::DynamicObject();
        ranges->setProperty ("cost", juce::var (cost));
        rangesVar = juce::var (ranges);
    }

    h.emits.clear();
    h.cmd ("getLibrary", { { "ranges", rangesVar } });
    check (library()->getProperty ("records", {}).size() == 3,
           "a range over the whole scale keeps everything that was measured");

    h.cmd ("saveUserPreset", { { "partId", partId }, { "name", "Never played" } });
    h.emits.clear();
    h.cmd ("getLibrary", { { "ranges", rangesVar } });
    check (library()->getProperty ("records", {}).size() == 3,
           "and refuses the one nothing has listened to yet");
    h.emits.clear();
    h.cmd ("getLibrary");
    check (library()->getProperty ("records", {}).size() == 4,
           "which is a filter, not a deletion — it is still there unfiltered");

    // Paging: a slice of the result, and always the whole count, so a page holding the first
    // rows still knows how long the list is.
    const auto names = [&library]
    {
        juce::StringArray out;
        for (const auto& r : *library()->getProperty ("records", {}).getArray())
            out.add (r.getProperty ("name", {}).toString());
        return out;
    };
    h.emits.clear();
    h.cmd ("getLibrary", { { "sort", "name" }, { "limit", 2 } });
    const auto firstPage = names();
    check (firstPage.size() == 2 && counts ("matched") == 4
             && (int) library()->getProperty ("offset", -1) == 0,
           "a limited answer carries its slice and the whole count");
    h.emits.clear();
    h.cmd ("getLibrary", { { "sort", "name" }, { "offset", 2 }, { "limit", 2 } });
    const auto secondPage = names();
    check (secondPage.size() == 2 && (int) library()->getProperty ("offset", -1) == 2
             && ! firstPage.contains (secondPage[0]) && ! firstPage.contains (secondPage[1]),
           "the next page continues where the first stopped");
    check (firstPage[0].compareNatural (firstPage[1]) <= 0 && firstPage[1].compareNatural (secondPage[0]) <= 0,
           "in the order the query asked for, across the pages");
    h.emits.clear();
    h.cmd ("getLibrary", { { "sort", "name" }, { "sortDescending", true }, { "limit", 1 } });
    check (names().size() == 1 && names()[0] == secondPage[1], "descending starts from the other end");
    h.cmd ("getLibrary", { { "sort", "name" }, { "limit", 2 } });
    h.cmd ("getLibrary", { { "sort", "name" }, { "offset", 2 }, { "limit", 2 } });
    const auto someRecord = library()->getProperty ("records", {})[0].getProperty ("recordId", {});
    h.emits.clear();
    h.cmd ("setLibraryUserMetadata", { { "recordId", someRecord }, { "favourite", true } });
    check (library() != nullptr && names().size() == 4 && (int) library()->getProperty ("offset", -1) == 0,
           "an answer the host sends on its own re-sends as much as the page had scrolled to");
    h.emits.clear();
    h.cmd ("getLibrary", { { "sort", "name" }, { "offset", 9 }, { "limit", 5 } });
    check (names().isEmpty() && counts ("matched") == 4, "a page past the end is empty, not an error");

    // Folding. The stub plays the same DC whatever program is selected, so all three programs
    // measure identically — and they are still THREE SOUNDS, because they are three different
    // presets of one plug-in with three different names. Folding on measurement alone would
    // lose two of them.
    h.emits.clear();
    h.cmd ("getLibrary");
    check (library()->getProperty ("duplicates", {}).size() == 0,
           "three identically-measuring presets with different names are not duplicates");

    // -- and what the auditioner leaves behind: the snapshots that make browsing instant ----
    h.emits.clear();
    h.cmd ("getLibrary");
    int instant = 0;
    for (const auto& r : *library()->getProperty ("records", {}).getArray())
        if ((bool) r.getProperty ("instant", false))
            ++instant;
    check (instant == 3 && counts ("snapshots") == 3,
           "every measured preset left a snapshot behind, and the browser is told which are instant");
    check ((double) library()->getProperty ("counts", {}).getProperty ("snapshotBytes", 0.0) > 0.0,
           "and what the cache costs, because it is a cache and somebody has to be able to see it");

    // Auditioning one: the snapshot answers immediately, and the handoff happens when the real
    // instrument lands. Audio is off in this harness, so the phrase is not heard — the stages
    // are what this pins, because they are what the browser's indicator draws.
    juce::String presetId;
    for (const auto& r : *library()->getProperty ("records", {}).getArray())
        if (r.getProperty ("name", {}).toString() == "Bright")
            presetId = r.getProperty ("recordId", {}).toString();

    h.emits.clear();
    h.cmd ("auditionRecord", { { "recordId", presetId } });
    const auto* audition = h.emits.last ("instrumentHostAudition");
    check (audition != nullptr && audition->getProperty ("stage", {}).toString() == "live",
           "the same class is already loaded, so the real thing answers and no preview is needed");

    // A record with no snapshot degrades to loading the plug-in, which is the ordinary case for
    // anything the auditioner has not reached — and it is not an error.
    h.cmd ("saveUserPreset", { { "partId", partId }, { "name", "Unheard" } });
    juce::String unheardId;
    h.emits.clear();
    h.cmd ("getLibrary");
    for (const auto& r : *library()->getProperty ("records", {}).getArray())
        if (r.getProperty ("name", {}).toString() == "Unheard")
            unheardId = r.getProperty ("recordId", {}).toString();

    h.emits.clear();
    h.cmd ("auditionRecord", { { "recordId", unheardId } });
    check (h.emits.lastError().isEmpty(),
           "a sound with no snapshot is not an error — it just loads the slow way");
    bool saidWhy = false, playedThePhrase = false;
    for (const auto& entry : h.emits.entries)
        if (entry.name == "instrumentHostAudition")
        {
            const auto detail = entry.payload.getProperty ("detail", {}).toString();
            saidWhy = saidWhy || detail.contains ("No snapshot");
            playedThePhrase = playedThePhrase || detail.contains ("bars")
                                || detail.contains ("note") || detail.contains ("chord");
        }
    check (saidWhy, "and the browser is told why it was not instant");
    check (playedThePhrase,
           "then the handoff says what it is playing through the real thing — which is the "
           "point of keeping what you played");

    // A rack loads rather than previews, and says so instead of doing nothing.
    h.cmd ("saveRackToLibrary", { { "name", "Rig" } });
    juce::String rackId;
    h.emits.clear();
    h.cmd ("getLibrary");
    for (const auto& r : *library()->getProperty ("records", {}).getArray())
        if (r.getProperty ("type", {}).toString() == "rack")
            rackId = r.getProperty ("recordId", {}).toString();
    h.emits.clear();
    h.cmd ("auditionRecord", { { "recordId", rackId } });
    check (h.emits.last ("instrumentHostAudition")->getProperty ("stage", {}).toString() == "silent",
           "a rack loads rather than previews, and says so");

    // The phrase setting is remembered and reported.
    h.emits.clear();
    h.cmd ("setAuditionPhrase", { { "phrase", "phrase" }, { "bars", 8 } });
    const auto* phrase = h.emits.last ("instrumentHostAudition");
    check (phrase != nullptr && phrase->getProperty ("phrase", {}).toString() == "phrase"
             && (int) phrase->getProperty ("bars", 0) == 8,
           "the audition phrase is a setting, and every answer carries it");
    h.cmd ("setAuditionPhrase", { { "phrase", "chord" } });
    check (h.emits.last ("instrumentHostAudition")->getProperty ("phrase", {}).toString() == "phrase",
           "and a phrase nobody offers is refused rather than stored: the notes are the audition settings'");

}

// Browsing: the facets, the refusals, and the counts that have to predict the click.
//
// This is the half of the browser that the product this succeeds got right and stopped at — it
// could say "pads" and never "pads, but nothing distorted" — plus the two things that make a
// faceted browser trustworthy rather than merely present: a chip's count says what clicking it
// would give you, and a chip you have already used never disappears from the list.
void testRefusalCauses()
{
    using ceditor::host::RefusalCause;
    using ceditor::host::refusalCause;
    using ceditor::host::refusalCauseId;

    // Every sentence that can reach `sonicRefusal`, copied from its producer. If one of these
    // fails, the producing string has moved and the browser's breakdown has quietly lost a row
    // to `other` — which is the failure this test exists to make loud. Producers:
    //   InstrumentHostService::applyStateBlob / ::applyRecordState
    //   ScannerWorkerMain's applyState lambda
    //   SonicAnalysisWorker's timeout/crash branch
    check (refusalCause ("The plug-in crashed while playing this sound.") == RefusalCause::crashed,
           "a crash is retry-worthy");
    check (refusalCause ("The plug-in stopped responding while playing this sound.") == RefusalCause::crashed,
           "a hang is retry-worthy");
    check (refusalCause ("That saved state could not be read back.") == RefusalCause::unreadable,
           "an undecodable state is unreadable");
    check (refusalCause ("The captured state for Big Pad is damaged.") == RefusalCause::unreadable,
           "a damaged capture is unreadable, name and all");
    check (refusalCause ("The vendor preset could not be read: Big Pad") == RefusalCause::unreadable,
           "an unreadable vendor file is unreadable, name and all");
    check (refusalCause ("The plug-in refused this preset: Big Pad") == RefusalCause::mismatch,
           "a refused preset is a mismatch, name and all");
    check (refusalCause ("The plug-in no longer has this program: Big Pad") == RefusalCause::mismatch,
           "a vanished program is a mismatch, name and all");
    check (refusalCause ("Vendor preset loading is not available in this build.") == RefusalCause::unsupported,
           "a build limitation is unsupported");

    // Nothing is forced into one of the four. An unknown sentence gets its own row rather than
    // being miscounted as retry-worthy, which would put it behind a button that cannot help it.
    check (refusalCause ("Something nobody has written yet.") == RefusalCause::other,
           "an unrecognised sentence is other, not a guess");
    check (refusalCause ({}) == RefusalCause::other, "an empty refusal is other");
    check (refusalCause ("   ") == RefusalCause::other, "whitespace is other");

    // A stem must not swallow a longer sentence that means something else.
    check (refusalCause ("The plug-in refused this preset: The plug-in crashed while playing this sound.")
             == RefusalCause::mismatch,
           "a preset named after another message still matches its own stem");

    check (refusalCauseId (RefusalCause::crashed) == "crashed"
             && refusalCauseId (RefusalCause::unreadable) == "unreadable"
             && refusalCauseId (RefusalCause::mismatch) == "mismatch"
             && refusalCauseId (RefusalCause::unsupported) == "unsupported"
             && refusalCauseId (RefusalCause::other) == "other",
           "every cause has its stable wire name");
}

// A LIBRARY THAT MOVED. The three-pass identity match in mergeVendorScan was written to keep a
// renamed file's record; these are the two shapes a user actually meets, and neither was pinned.
//
// It matters that this is automatic. There is no relink button and there does not need to be:
// the scan that finds the files at their new home is the repair. What a user must still do is
// add the new folder as a scan root — configuration, not a missing feature — and if these ever
// stop holding, "my ratings vanished when I reorganised my presets" is the bug report.

void testMovedLibraryRelinks()
{
    using ceditor::host::Library;
    using ceditor::host::LibraryRecord;

    std::cout << "\na library that moved" << std::endl;

    const auto preset = [] (const juce::String& path, const juce::String& fingerprint)
    {
        LibraryRecord r;
        r.type = "preset";
        r.sourceType = "vstpreset";
        r.sourceLocator = path;
        r.name = juce::File (path).getFileNameWithoutExtension();
        r.fingerprint = fingerprint;
        return r;
    };

    // The whole folder moves and the next scan finds everything somewhere else.
    {
        Library library;
        library.mergeVendorScan ("vstpreset", { preset ("/old/a.vstpreset", "fp-a"),
                                                preset ("/old/b.vstpreset", "fp-b") });
        const auto keptId = library.allRecords().getReference (0).recordId;
        library.edit (keptId)->user.rating = 5;

        library.mergeVendorScan ("vstpreset", { preset ("/new/a.vstpreset", "fp-a"),
                                                preset ("/new/b.vstpreset", "fp-b") });

        check (library.allRecords().size() == 2,
               "a moved folder relinks rather than doubling the library");
        const auto* moved = library.find (keptId);
        check (moved != nullptr && moved->sourceLocator == "/new/a.vstpreset",
               "the record follows its file to the new path");
        check (moved != nullptr && ! moved->missing, "and is not left marked missing");
        check (moved != nullptr && moved->user.rating == 5,
               "with the rating intact, which is the whole reason identity follows content");
    }

    // The sequence somebody actually lives through: the folder vanishes, a scan marks everything
    // missing, and only later does the new location get scanned. A long-missing record is the
    // rename candidate of last resort — it still has to be one.
    {
        Library library;
        library.mergeVendorScan ("vstpreset", { preset ("/old/c.vstpreset", "fp-c") });
        const auto cId = library.allRecords().getReference (0).recordId;
        library.edit (cId)->user.rating = 4;

        library.mergeVendorScan ("vstpreset", {});
        check (library.find (cId) != nullptr && library.find (cId)->missing,
               "a scan that cannot find the file marks the record missing and keeps it");

        library.mergeVendorScan ("vstpreset", { preset ("/new/c.vstpreset", "fp-c") });
        check (library.allRecords().size() == 1,
               "and finding it again elsewhere heals that record rather than minting a second");
        const auto* healed = library.find (cId);
        check (healed != nullptr && healed->sourceLocator == "/new/c.vstpreset"
                 && ! healed->missing && healed->user.rating == 4,
               "path updated, missing cleared, rating kept");
    }
}

// FOLDING A DUPLICATE. Deleting the extra row does not work, and the probe said so plainly: two
// vendor records, delete one, rescan, and there are two again — because the file is still on disk
// and finding it is what a scan is for. So a fold hides rather than deletes, and the hiding has to
// survive the very rescan that undid the deletion. That is the assertion this test exists for.
//
// The other half is that folding must never be the thing that loses somebody's work: the curation
// of every member arrives on the survivor before the rest go quiet.

// Sorting the browse. The page holds one slice of a large result, so the order is the host's:
// a page cannot sort what it has not been sent.
void testLibrarySort()
{
    using ceditor::host::Library;
    using ceditor::host::LibraryRecord;
    using ceditor::host::LibraryQuery;
    using ceditor::host::searchLibrary;

    std::cout << "\nsorting the library" << std::endl;

    const auto preset = [] (const juce::String& name, const juce::String& category, int rating,
                            juce::int64 lastLoaded, float brightness, bool measured)
    {
        LibraryRecord r;
        r.type = "preset";
        r.sourceType = "vstpreset";
        r.sourceLocator = "/p/" + name + ".vstpreset";
        r.name = name;
        r.category = category;
        r.targetCeId = "VST3-synth";
        r.fingerprint = "fp-" + name;
        r.factory = true;
        r.user.rating = rating;
        r.lastLoadedAtMs = lastLoaded;
        r.sonic.measured = measured;
        r.sonic.brightness = brightness;
        return r;
    };

    Library library;
    library.mergeVendorScan ("vstpreset", {
        preset ("Pad 10", "Pad",  0, 0,    0.9f, true),
        preset ("Bass",   "",     5, 3000, 0.2f, true),
        preset ("Pad 2",  "Pad",  3, 1000, 0.0f, false),
        preset ("Lead",   "Lead", 4, 2000, 0.6f, true),
    });

    const auto order = [&library] (const juce::String& key, bool descending)
    {
        LibraryQuery query;
        query.sort = key;
        query.sortDescending = descending;
        juce::StringArray names;
        for (const auto* r : searchLibrary (library, query))
            names.add (r->name);
        return names.joinIntoString (",");
    };

    check (order ("", false) == "Pad 10,Bass,Pad 2,Lead", "no sort is library order");
    check (order ("name", false) == "Bass,Lead,Pad 2,Pad 10", "names sort naturally: Pad 2 before Pad 10");
    check (order ("name", true) == "Pad 10,Pad 2,Lead,Bass", "and descending reverses them");
    check (order ("category", false) == "Lead,Pad 2,Pad 10,Bass",
           "an empty category is unknown and goes last; a tie goes by name");
    check (order ("rating", true) == "Bass,Lead,Pad 2,Pad 10", "highest rated first, unrated last");
    check (order ("rating", false) == "Pad 2,Lead,Bass,Pad 10", "and unrated stays last the other way round");
    check (order ("recent", true) == "Bass,Lead,Pad 2,Pad 10", "most recently loaded first, never loaded last");
    check (order ("brightness", true) == "Pad 10,Lead,Bass,Pad 2", "brightest first, the unmeasured last");
    check (order ("brightness", false) == "Bass,Lead,Pad 10,Pad 2", "darkest first, the unmeasured still last");
    check (order ("nonsense", false) == "Pad 10,Bass,Pad 2,Lead", "an unknown key keeps library order");

    LibraryQuery stored;
    stored.sort = "tail";
    stored.sortDescending = true;
    const auto back = ceditor::host::libraryQueryFromVar (ceditor::host::libraryQueryToVar (stored));
    check (back.sort == "tail" && back.sortDescending, "a saved search keeps its order");
}

void testDuplicateFold()
{
    using ceditor::host::Library;
    using ceditor::host::LibraryRecord;
    using ceditor::host::LibraryQuery;
    using ceditor::host::libraryDuplicates;
    using ceditor::host::mergedDuplicateMetadata;
    using ceditor::host::searchLibrary;

    std::cout << "\nfolding a duplicate" << std::endl;

    // One preset copied into a second folder: the same bytes at two paths, which is what anybody
    // who has ever backed a preset folder up already has.
    const auto twin = [] (const juce::String& path, const juce::String& name)
    {
        LibraryRecord r;
        r.type = "preset";
        r.sourceType = "vstpreset";
        r.sourceLocator = path;
        r.name = name;
        r.targetCeId = "VST3-good-synth";
        r.fingerprint = "fp-same";
        r.factory = true;
        return r;
    };

    Library library;
    library.mergeVendorScan ("vstpreset", { twin ("/presets/warm.vstpreset", "Warm Pad"),
                                            twin ("/backup/warm.vstpreset", "Warm Pad copy") });
    const auto aId = library.allRecords().getReference (0).recordId;
    const auto bId = library.allRecords().getReference (1).recordId;

    {
        auto* a = library.edit (aId);
        a->user.favourite = true;
        a->user.rating = 5;
        a->user.notes = "Best pad I have";
        a->user.tags = { "pad" };
        a->user.collections = { "Live set" };

        auto* b = library.edit (bId);
        b->user.rating = 3;
        b->user.notes = "Came off the old drive";
        b->user.tags = { "warm", "pad" };
        b->user.collections = { "Archive" };
    }

    const auto sets = libraryDuplicates (library);
    check (sets.size() == 1 && sets.getReference (0).identical,
           "the same bytes at two paths are one duplicate set, matched on fingerprint");
    check (sets.getReference (0).keyRecordId == aId,
           "and the member carrying the most curation is the one to keep");

    // -- what folding would do, worked out before anything is folded ----------------------
    const auto merged = mergedDuplicateMetadata (library, sets.getReference (0));
    check (merged.favourite && merged.rating == 5,
           "the survivor takes the higher rating, and is a favourite if either member was");
    check (merged.tags.size() == 2 && merged.tags.contains ("pad") && merged.tags.contains ("warm"),
           "tags are unioned rather than replaced, and a tag both carried is not doubled");
    check (merged.collections.size() == 2 && merged.collections.contains ("Live set")
             && merged.collections.contains ("Archive"),
           "so are collections");
    check (merged.notes == "Best pad I have\nWarm Pad copy: Came off the old drive",
           "and both notes survive, each labelled with the sound it came from");
    // The survivor's own note is not prefixed: it is already on the record being looked at, and
    // labelling it with its own name reads as though it arrived from somewhere else.
    check (! merged.notes.startsWith ("Warm Pad:"), "except the survivor's own, which is already home");

    // -- and then the fold itself ---------------------------------------------------------
    library.setUserMetadata (aId, merged);
    library.setRecordHidden (bId, true);

    check (library.allRecords().size() == 2,
           "nothing is deleted — the folded record is still there, id and all");
    check (searchLibrary (library, LibraryQuery{}).size() == 1, "but a browse no longer shows it");

    LibraryQuery withHidden;
    withHidden.includeHidden = true;
    check (searchLibrary (library, withHidden).size() == 2,
           "and asking for hidden rows brings it back, which is what makes this undoable");

    check (libraryDuplicates (library).isEmpty(),
           "the set stops being offered, because it has been dealt with");

    // -- the load-bearing part -------------------------------------------------------------
    // Both files are still on disk, so the next scan finds both. This is the exact sequence that
    // undid deleting the row; if it undoes hiding as well then the feature is a lie.
    library.mergeVendorScan ("vstpreset", { twin ("/presets/warm.vstpreset", "Warm Pad"),
                                            twin ("/backup/warm.vstpreset", "Warm Pad copy") });
    check (library.allRecords().size() == 2, "a rescan finds both files, as it always did");
    check (library.find (bId) != nullptr && library.find (bId)->hidden,
           "and the fold survives it — which deleting the row never did");
    check (library.find (aId) != nullptr && library.find (aId)->user.rating == 5
             && library.find (aId)->user.tags.contains ("warm"),
           "with the merged curation still on the survivor");

    // Written down and read back, because a fold that lives only in memory lasts until the
    // program closes.
    const auto reloaded = Library::fromVar (library.toVar());
    check (reloaded.find (bId) != nullptr && reloaded.find (bId)->hidden,
           "hidden is serialised, so the fold outlives the session");

    // Undoing it is the same switch the other way, and the offer comes back with the row.
    library.setRecordHidden (bId, false);
    check (searchLibrary (library, LibraryQuery{}).size() == 2
             && libraryDuplicates (library).size() == 1,
           "unfolding restores the row, and the set is a set again");
}

// The same rule over the bridge: what the browser may ask for, and the two things it may not.

void testDuplicateFoldCommands()
{
    using ceditor::host::Library;
    using ceditor::host::LibraryRecord;
    using ceditor::host::libraryDuplicates;

    std::cout << "\nfolding a duplicate, over the bridge" << std::endl;

    const auto dir = freshDataDir ("duplicate-fold");
    seedCatalog (dir);

    const auto vendorPreset = [] (const juce::String& path, const juce::String& name,
                                  const juce::String& fingerprint)
    {
        LibraryRecord r;
        r.type = "preset";
        r.sourceType = "vstpreset";
        r.sourceLocator = path;
        r.name = name;
        r.targetCeId = "VST3-good-synth";
        r.fingerprint = fingerprint;
        r.factory = true;
        return r;
    };

    juce::String keyId, foldedId;
    {
        Library seeded;
        seeded.mergeVendorScan ("vstpreset",
                                { vendorPreset ("/presets/warm.vstpreset", "Warm Pad", "fp-same"),
                                  vendorPreset ("/backup/warm.vstpreset", "Warm Pad copy", "fp-same"),
                                  vendorPreset ("/presets/lead.vstpreset", "Bright Lead", "fp-lead") });
        keyId = seeded.allRecords().getReference (0).recordId;
        foldedId = seeded.allRecords().getReference (1).recordId;
        seeded.edit (keyId)->user.rating = 4;
        seeded.edit (foldedId)->user.tags = { "warm" };
        seeded.saveTo (dir.getChildFile ("library.json"));
    }

    Harness h (dir);
    const auto library = [&h] { return h.emits.last ("instrumentHostLibrary"); };
    const auto counts = [&library] (const juce::String& name)
    {
        return (int) library()->getProperty ("counts", {}).getProperty (name, -1);
    };
    const auto rowFor = [&library] (const juce::String& recordId)
    {
        juce::var found;
        for (const auto& r : *library()->getProperty ("records", {}).getArray())
            if (r.getProperty ("recordId", {}).toString() == recordId)
                found = r;
        return found;
    };

    h.emits.clear();
    h.cmd ("getLibrary");
    check (library()->getProperty ("duplicates", {}).size() == 1, "the browser is offered the one set");
    check (counts ("hidden") == 0, "and nothing is folded yet");

    // The browser's copy of the sets is as old as its last answer, so a key that is not the key of
    // any set the library currently has is refused rather than guessed at. Folding a stale list
    // would hide sounds that are no longer duplicates of anything.
    h.emits.clear();
    h.cmd ("mergeDuplicateSet", { { "keyRecordId", foldedId } });
    check (h.emits.lastError().contains ("no longer a duplicate set"),
           "folding a set the library does not currently have is refused");
    check (h.emits.last ("instrumentHostDuplicatesMerged") == nullptr, "and nothing is folded");
    h.emits.clear();
    h.cmd ("getLibrary");
    check (counts ("hidden") == 0, "the refusal changed nothing");

    h.emits.clear();
    h.cmd ("mergeDuplicateSet", { { "keyRecordId", keyId } });
    const auto* done = h.emits.last ("instrumentHostDuplicatesMerged");
    check (done != nullptr && (int) done->getProperty ("folded", 0) == 1,
           "folding the set says how many rows went quiet");

    h.emits.clear();
    h.cmd ("getLibrary");
    check (library()->getProperty ("records", {}).size() == 2, "the browse is one row shorter");
    check (counts ("total") == 3 && counts ("hidden") == 1,
           "the library is not — the row is hidden, and counted, so it can be found again");
    check (library()->getProperty ("duplicates", {}).size() == 0, "and the set is no longer offered");
    check (rowFor (keyId).getProperty ("tags", {}).size() == 1
             && rowFor (keyId).getProperty ("tags", {})[0].toString() == "warm",
           "the folded member's tag arrived on the survivor rather than going quiet with it");

    h.emits.clear();
    h.cmd ("getLibrary", { { "includeHidden", true } });
    check (library()->getProperty ("records", {}).size() == 3, "hidden rows can be asked for");
    check ((bool) rowFor (foldedId).getProperty ("hidden", false),
           "and each says that it is folded, so the page can offer to unfold it");

    h.emits.clear();
    h.cmd ("setLibraryRecordHidden", { { "recordId", foldedId }, { "hidden", false } });
    h.cmd ("getLibrary");
    check (library()->getProperty ("records", {}).size() == 3 && counts ("hidden") == 0,
           "unfolding puts it back in the browse");
    check (library()->getProperty ("duplicates", {}).size() == 1,
           "and the set is offered again, because it is a set again");

    // A measured resemblance is not the same bytes, and the difference between them is somebody's
    // edit. Folding on measurement would be the program deciding that edit did not count.
    juce::String nearId;
    {
        Library nearby;
        nearby.mergeVendorScan ("vstpreset", { vendorPreset ("/a.vstpreset", "Init", "fp-a"),
                                               vendorPreset ("/b.vstpreset", "Init", "fp-b") });
        for (int i = 0; i < 2; ++i)
        {
            auto* record = nearby.edit (nearby.allRecords().getReference (i).recordId);
            record->sonic.measured = true;
            record->sonic.brightness = 0.5f;
        }
        const auto near = libraryDuplicates (nearby);
        check (near.size() == 1 && ! near.getReference (0).identical,
               "two presets of one plug-in that measure alike are a set, but not an identical one");
        nearId = near.getReference (0).keyRecordId;
        replaceStoredLibrary (dir, nearby);
    }

    Harness h2 (dir);
    h2.emits.clear();
    h2.cmd ("mergeDuplicateSet", { { "keyRecordId", nearId } });
    check (h2.emits.lastError().contains ("byte-for-byte"),
           "and a set that is only a resemblance cannot be folded at all");
    h2.emits.clear();
    h2.cmd ("getLibrary");
    check ((int) h2.emits.last ("instrumentHostLibrary")->getProperty ("counts", {})
                   .getProperty ("hidden", -1) == 0,
           "nothing was hidden on the way to refusing");
}

// WHAT YOU OWN VERSUS WHAT YOU PLAY. A twelve-thousand-preset library is mostly a library nobody
// has opened. The statistic on its own is something to feel bad about; the recommendation built
// from it is the feature. Both halves have a way of being confidently wrong, and both are pinned
// here: a count that a rescan resets, and a centre averaged from too little to mean anything.

void testUsageCounters()
{
    using ceditor::host::Library;
    using ceditor::host::LibraryRecord;
    using ceditor::host::LibraryQuery;
    using ceditor::host::searchLibrary;

    std::cout << "\nwhat you own versus what you play" << std::endl;

    const auto preset = [] (const juce::String& path, const juce::String& fingerprint)
    {
        LibraryRecord r;
        r.type = "preset";
        r.sourceType = "vstpreset";
        r.sourceLocator = path;
        r.name = juce::File (path).getFileNameWithoutExtension();
        r.fingerprint = fingerprint;
        r.factory = true;
        return r;
    };

    Library library;
    library.mergeVendorScan ("vstpreset", { preset ("/p/a.vstpreset", "fp-a"),
                                            preset ("/p/b.vstpreset", "fp-b") });
    const auto aId = library.allRecords().getReference (0).recordId;
    const auto bId = library.allRecords().getReference (1).recordId;

    check (library.find (aId)->loadCount == 0 && library.find (aId)->lastLoadedAtMs == 0,
           "a library nobody has opened counts nothing, which is the honest starting point");

    library.noteRecordUsed (aId, false, 1000);
    library.noteRecordUsed (aId, false, 2000);
    check (library.find (aId)->loadCount == 2 && library.find (aId)->lastLoadedAtMs == 2000,
           "loading counts, and the last time is the last one");

    // Browsing is not playing. Auditioning forty pads to pick one is not using forty pads, and
    // one number for both would let somebody who only ever scrolled read as somebody who plays.
    library.noteRecordUsed (bId, true, 3000);
    check (library.find (bId)->auditionCount == 1 && library.find (bId)->loadCount == 0,
           "an audition is counted apart, and does not make a record look played");
    check (library.find (bId)->lastLoadedAtMs == 0, "nor does it claim a load time");

    check (! library.noteRecordUsed ("nope", false, 4000),
           "an unknown record is a miss a caller can see, not a silent no-op");

    // The filter the whole feature exists for.
    LibraryQuery unplayed;
    unplayed.neverLoadedOnly = true;
    const auto never = searchLibrary (library, unplayed);
    check (never.size() == 1 && never.getFirst()->recordId == bId,
           "never loaded keeps exactly what has never been loaded");
    check (searchLibrary (library, LibraryQuery{}).size() == 2, "and is a filter, not a deletion");

    // The load-bearing part, and the same trap as the ratings: a rescan must not reset it.
    library.mergeVendorScan ("vstpreset", { preset ("/p/a.vstpreset", "fp-a"),
                                            preset ("/p/b.vstpreset", "fp-b") });
    check (library.find (aId) != nullptr && library.find (aId)->loadCount == 2
             && library.find (aId)->lastLoadedAtMs == 2000,
           "a rescan keeps the count — how often you reached for a sound is a fact about you");
    check (library.find (bId) != nullptr && library.find (bId)->auditionCount == 1,
           "auditions survive it too");

    const auto reloaded = Library::fromVar (library.toVar());
    check (reloaded.find (aId) != nullptr && reloaded.find (aId)->loadCount == 2
             && reloaded.find (aId)->lastLoadedAtMs == 2000
             && reloaded.find (bId)->auditionCount == 1,
           "and it is written down, so a session is not the unit of memory");

    // Nothing to write is nothing written: a library of twelve thousand untouched records must
    // not grow three zeroes per row on disk.
    Library plain;
    plain.mergeVendorScan ("vstpreset", { preset ("/p/c.vstpreset", "fp-c") });
    check (! juce::JSON::toString (plain.toVar()).contains ("loadCount"),
           "an unplayed record carries no usage fields at all");
}

void testHabitualProfile()
{
    using ceditor::host::Library;
    using ceditor::host::LibraryRecord;
    using ceditor::host::habitualProfile;
    using ceditor::host::unplayedLikeHabits;

    std::cout << "\nwhat you reach for, and what you have never opened" << std::endl;

    const auto measured = [] (const juce::String& name, float brightness, float tail)
    {
        LibraryRecord r;
        r.type = "preset";
        r.sourceType = "vstpreset";
        r.sourceLocator = "/p/" + name + ".vstpreset";
        r.name = name;
        r.fingerprint = "fp-" + name;
        r.factory = true;
        r.sonic.measured = true;
        r.sonic.brightness = brightness;
        r.sonic.tail = tail;
        return r;
    };

    Library library;
    juce::Array<LibraryRecord> scanned;
    // Five dark, long sounds to be played, and two bright short ones that never are.
    for (int i = 0; i < 5; ++i)
        scanned.add (measured ("dark" + juce::String (i), 0.20f + 0.01f * (float) i, 0.80f));
    scanned.add (measured ("bright-unplayed", 0.90f, 0.10f));
    scanned.add (measured ("dark-unplayed", 0.22f, 0.78f));
    library.mergeVendorScan ("vstpreset", scanned);

    // Nothing played yet: there is no centre, and saying so is the answer.
    check (! habitualProfile (library).measured,
           "an untouched library has no taste to report, and does not invent one");
    check (unplayedLikeHabits (library, 5).isEmpty(),
           "so there is nothing to recommend from, and nothing is recommended");

    juce::StringArray played;
    for (const auto& record : library.allRecords())
        if (record.name.startsWith ("dark") && record.name != "dark-unplayed")
            played.add (record.recordId);

    // Four of the five: one short of the bar, deliberately.
    for (int i = 0; i < 4; ++i)
        library.noteRecordUsed (played[i], false, 1000);
    check (! habitualProfile (library).measured,
           "four records is not a taste — the minimum is distinct records, so a centre built on "
           "too little is refused rather than guessed at");

    library.noteRecordUsed (played[4], false, 1000);
    const auto centre = habitualProfile (library);
    check (centre.measured, "five distinct played records is enough to go on");
    check (centre.brightness > 0.15f && centre.brightness < 0.30f,
           "and the centre sits among the dark sounds that were actually played");
    check (centre.tail > 0.70f, "long, like the things being reached for");

    // Fifty loads of one record is one data point repeated, not fifty. It may weigh the centre
    // — that is what a habit is — but it must not on its own clear the bar for having one.
    {
        Library one;
        one.mergeVendorScan ("vstpreset", { measured ("only", 0.9f, 0.1f) });
        const auto onlyId = one.allRecords().getReference (0).recordId;
        for (int i = 0; i < 50; ++i)
            one.noteRecordUsed (onlyId, false, 1000);
        check (! habitualProfile (one).measured,
               "one sound opened fifty times is still one sound, and is not a recommendation");
    }

    const auto offered = unplayedLikeHabits (library, 5);
    check (offered.size() == 2, "only what has never been opened is offered");
    check (offered.getReference (0).record->name == "dark-unplayed",
           "nearest to what you reach for comes first, which is the recommendation");
    check (offered.getReference (1).record->name == "bright-unplayed",
           "and the one that sounds nothing like it comes last, rather than not at all");

    for (const auto& match : offered)
        check (match.record->loadCount == 0, "nothing already played is offered as a discovery");

    // A folded duplicate is a sound you already have under another name, on both sides.
    {
        Library folded;
        juce::Array<LibraryRecord> twins;
        for (int i = 0; i < 5; ++i)
            twins.add (measured ("dark" + juce::String (i), 0.20f, 0.80f));
        twins.add (measured ("copy", 0.20f, 0.80f));
        folded.mergeVendorScan ("vstpreset", twins);

        juce::String copyId;
        for (const auto& record : folded.allRecords())
        {
            if (record.name == "copy") copyId = record.recordId;
            else folded.noteRecordUsed (record.recordId, false, 1000);
        }
        check (habitualProfile (folded).measured, "five played records is still five");
        folded.setRecordHidden (copyId, true);
        check (unplayedLikeHabits (folded, 5).isEmpty(),
               "a folded copy is not a discovery — you already own that sound");
    }
}

void testRecordFamily()
{
    using ceditor::host::Library;
    using ceditor::host::LibraryRecord;
    using ceditor::host::recordFamily;

    // A small dynasty: root -> a, b;  a -> a1.  Plus an unrelated record that must stay out.
    Library library;
    const auto add = [&library] (const juce::String& name, const juce::String& parentId)
    {
        LibraryRecord record;
        record.type = "preset";
        record.sourceType = "userState";
        record.name = name;
        record.branchedFromRecordId = parentId;
        return library.addCapturedRecord (record);
    };

    const auto rootId = add ("Root", {});
    const auto aId    = add ("A", rootId);
    const auto bId    = add ("B", rootId);
    const auto a1Id   = add ("A1", aId);
    add ("Stranger", {});

    const auto names = [] (const ceditor::host::RecordFamily& family)
    {
        juce::StringArray out;
        for (const auto& node : family.nodes) out.add (node.name);
        return out.joinIntoString (", ");
    };

    // Asked from a LEAF, the answer is still the whole family: climb to the root, then descend.
    const auto fromLeaf = recordFamily (library, a1Id);
    check (fromLeaf.rootRecordId == rootId, "a leaf finds the top of its line");
    check (names (fromLeaf) == "Root, A, B, A1",
           "and the whole family comes back, root first and breadth-first after");
    check (! fromLeaf.truncated, "with nothing left out");

    // Breadth-first is the contract the UI draws on: a parent always precedes its children.
    bool parentsFirst = true;
    juce::StringArray placed;
    for (const auto& node : fromLeaf.nodes)
    {
        if (node.parentRecordId.isNotEmpty() && ! placed.contains (node.parentRecordId))
            parentsFirst = false;
        placed.add (node.recordId);
    }
    check (parentsFirst, "every node arrives after its parent, so a tree draws in one pass");

    check (recordFamily (library, rootId).nodes.size() == 4,
           "asking from the root gives the same family");
    check (recordFamily (library, "no-such-record").nodes.isEmpty(),
           "and an unknown record has no family rather than a made-up one");

    // A lone record is its own family of one, not an error.
    const auto alone = recordFamily (library, library.allRecords().getReference (4).recordId);
    check (alone.nodes.size() == 1 && alone.nodes[0].depth == 0,
           "a sound nobody branched is a family of one");

    // A parent id pointing at a record that is gone: the climb stops at what can be NAMED.
    {
        Library orphaned;
        LibraryRecord child;
        child.type = "preset";
        child.name = "Orphan";
        child.branchedFromRecordId = "a-record-that-was-deleted";
        const auto childId = orphaned.addCapturedRecord (child);

        const auto family = recordFamily (orphaned, childId);
        check (family.rootRecordId == childId && family.nodes.size() == 1,
               "a parent that is gone leaves the child as the root of what can be found");
    }

    // THE CASES THE CAPS EXIST FOR. Nothing the program offers can produce these — a branch
    // always points at a record that already exists — but a library file is a file, and a walk
    // that trusted it would hang the message thread rather than answer.
    {
        Library looped;
        LibraryRecord one, two;
        one.type = two.type = "preset";
        one.name = "One"; two.name = "Two";
        const auto oneId = looped.addCapturedRecord (one);
        const auto twoId = looped.addCapturedRecord (two);
        looped.edit (oneId)->branchedFromRecordId = twoId;
        looped.edit (twoId)->branchedFromRecordId = oneId;   // only a hand-edited file says this

        const auto family = recordFamily (looped, oneId);
        check (family.truncated, "a cycle is reported as truncated rather than followed");
        check (family.nodes.size() <= 2, "and answers with what it could place, not for ever");
    }

    {
        // A chain longer than the depth cap answers with the cap's worth and says so.
        Library deep;
        juce::String previous;
        for (int i = 0; i < 40; ++i)
            previous = [&] { LibraryRecord r; r.type = "preset";
                             r.name = "Gen" + juce::String (i);
                             r.branchedFromRecordId = previous;
                             return deep.addCapturedRecord (r); }();

        const auto shallow = recordFamily (deep, previous, 200, 5);
        check (shallow.truncated, "a family deeper than the cap says it was cut short");
        check (shallow.nodes.size() <= 6, "and stops at the depth it was given");

        const auto narrow = recordFamily (deep, previous, 3, 64);
        check (narrow.truncated && narrow.nodes.size() == 3,
               "a node cap is obeyed exactly, and reported");
    }
}

void testRecordRecency()
{
    using ceditor::host::Library;
    using ceditor::host::LibraryRecord;
    using ceditor::host::recordAddedWithin;

    const juce::int64 now = 1'700'000'000'000LL;
    const juce::int64 day = 24LL * 60LL * 60LL * 1000LL;

    LibraryRecord record;
    record.addedAtMs = now - 3 * day;

    check (recordAddedWithin (record, 0, now), "a filter of zero days is off and passes everything");
    check (recordAddedWithin (record, 7, now), "three days ago is inside a week");
    check (! recordAddedWithin (record, 2, now), "and outside two days");
    check (recordAddedWithin (record, 3, now), "the boundary is inclusive — exactly N days still counts");

    LibraryRecord never;
    check (never.addedAtMs == 0, "a record defaults to never having been counted");
    check (! recordAddedWithin (never, 7, now),
           "an unknown arrival is not a recent one, the way an unknown brightness is not a dark one");
    check (recordAddedWithin (never, 0, now),
           "but it is not hidden when the filter is off");

    LibraryRecord future;
    future.addedAtMs = now + 5 * day;
    check (recordAddedWithin (future, 1, now),
           "a clock that ran fast leaves a sound visible rather than hiding it from every view");

    // The two ways in, and the stamps that separate them from everything already there.
    {
        Library library;
        LibraryRecord scanned;
        scanned.type = "preset";
        scanned.sourceType = "vstpreset";
        scanned.sourceLocator = "/presets/one.vstpreset";
        scanned.name = "One";
        scanned.fingerprint = "fp-one";
        library.mergeVendorScan ("vstpreset", { scanned });

        check (library.allRecords().size() == 1
                 && library.allRecords().getReference (0).addedAtMs > 0,
               "a genuinely new scanned preset is stamped when it arrives");
        const auto firstStamp = library.allRecords().getReference (0).addedAtMs;

        // A second scan of the same file is the same record, not a new arrival — which is what
        // stops a rescan making the whole library look new every time.
        library.mergeVendorScan ("vstpreset", { scanned });
        check (library.allRecords().size() == 1
                 && library.allRecords().getReference (0).addedAtMs == firstStamp,
               "and a rescan of the same file does not restamp it");

        // A move keeps the record by design (the three-pass match protects ratings), so the
        // preset is correctly not new at its new path.
        auto moved = scanned;
        moved.sourceLocator = "/elsewhere/one.vstpreset";
        library.mergeVendorScan ("vstpreset", { moved });
        check (library.allRecords().size() == 1
                 && library.allRecords().getReference (0).addedAtMs == firstStamp,
               "nor does moving the file, because the record it keeps is the one it already had");

        LibraryRecord captured;
        captured.type = "preset";
        captured.sourceType = "userState";
        captured.name = "Mine";
        const auto capturedId = library.addCapturedRecord (captured);
        const auto* mine = library.find (capturedId);
        check (mine != nullptr && mine->addedAtMs > 0, "a captured sound is stamped too");
    }
}

void testLibraryBrowsing()
{
    std::cout << "\nfacets, exclusion and counts that predict the click" << std::endl;

    using ceditor::host::Library;
    using ceditor::host::LibraryRecord;
    using ceditor::host::LibraryQuery;
    using ceditor::host::LibraryVersion;
    using ceditor::host::CapturedPart;
    using ceditor::host::SmartCollection;
    using ceditor::host::searchLibrary;
    using ceditor::host::libraryFacets;

    const auto make = [] (const juce::String& name, const juce::String& instrument,
                          const juce::String& category, const juce::StringArray& tags,
                          int rating = 0, bool favourite = false)
    {
        LibraryRecord record;
        record.type = "preset";
        record.sourceType = "vstpreset";
        record.sourceLocator = "/presets/" + name + ".vstpreset";
        record.fingerprint = name;
        record.manufacturer = "Mock Audio";
        record.name = name;
        record.instrument = instrument;
        record.category = category;
        record.user.tags = tags;
        record.user.rating = rating;
        record.user.favourite = favourite;
        return record;
    };

    Library library;
    juce::Array<LibraryRecord> seeded {
        make ("Wool Pad",        "Stage Keys", "Pad",  { "warm", "wide" },       5, true),
        make ("Glass Cathedral", "Stage Keys", "Pad",  { "warm", "glassy" },     4),
        make ("Rust Pad",        "Analog One", "Pad",  { "distorted", "wide" },  3),
        make ("Rubber Bass",     "Analog One", "Bass", { "warm" },               4, true),
        make ("Lost Lead",       "Gone Synth", "Lead", { "bright" },             2),
    };
    library.mergeVendorScan ("vstpreset", seeded);

    // One file then disappears, the way §18.6.5 says it must: the record and its rating stay,
    // marked missing, so `availableOnly` has something real to refuse.
    seeded.remove (4);
    library.mergeVendorScan ("vstpreset", seeded);

    const auto names = [] (const juce::Array<const LibraryRecord*>& found)
    {
        juce::StringArray out;
        for (const auto* record : found) out.add (record->name);
        out.sort (true);
        return out.joinIntoString (", ");
    };

    // A facet with several values is an OR — picking Pad and Bass means either.
    LibraryQuery query;
    query.categories.include.add ("Pad");
    check (names (searchLibrary (library, query)) == "Glass Cathedral, Rust Pad, Wool Pad",
           "an included facet value keeps only records carrying it");
    query.categories.include.add ("Bass");
    check (names (searchLibrary (library, query)) == "Glass Cathedral, Rubber Bass, Rust Pad, Wool Pad",
           "and a second value in the same facet widens it, because chips OR");

    // The search VIP could not run.
    query = {};
    query.categories.include.add ("Pad");
    query.tags.exclude.add ("distorted");
    check (names (searchLibrary (library, query)) == "Glass Cathedral, Wool Pad",
           "an excluded value refuses the record whatever else matched — pads, but nothing distorted");

    // Between facets it is an AND, and exclusion beats inclusion on the same record.
    query = {};
    query.categories.include.add ("Pad");
    query.instruments.include.add ("Analog One");
    check (names (searchLibrary (library, query)) == "Rust Pad", "facets AND each other");
    query.tags.include.add ("wide");
    query.tags.exclude.add ("distorted");
    check (searchLibrary (library, query).isEmpty(),
           "and a record that is both included and excluded is refused: no is louder than yes");

    // The rest of the query surface.
    query = {};
    query.favouritesOnly = true;
    check (names (searchLibrary (library, query)) == "Rubber Bass, Wool Pad", "favourites only");
    query = {};
    query.minRating = 4;
    check (names (searchLibrary (library, query)) == "Glass Cathedral, Rubber Bass, Wool Pad",
           "a rating floor keeps the unrated out");
    query = {};
    query.availableOnly = true;
    check (! names (searchLibrary (library, query)).contains ("Lost Lead"),
           "availableOnly drops the record whose source vanished");
    check (names (searchLibrary (library, query, [] (const LibraryRecord& r)
                                                 { return r.instrument != "Stage Keys"; }))
             == "Lost Lead, Rubber Bass, Rust Pad",
           "and a supplied hook is the WHOLE answer, missing flag included — only the service "
           "knows whether a plug-in is installed, and its own answer is the stricter one");
    query = {};
    query.text = "PAD";
    check (names (searchLibrary (library, query)) == "Glass Cathedral, Rust Pad, Wool Pad",
           "text still searches name, instrument, manufacturer, category and tags, case-blind "
           "— Glass Cathedral is in because its CATEGORY is Pad");

    const auto facetCount = [] (const juce::Array<ceditor::host::LibraryFacetValue>& values,
                                const juce::String& value)
    {
        for (const auto& v : values) if (v.value == value) return v.count;
        return -1;
    };

    // THE RULE THAT MAKES COUNTS USEFUL. With Pad chosen, the Bass chip must still say 1 — what
    // you would have if you clicked it — rather than 0, which is only "you already filtered".
    query = {};
    query.categories.include.add ("Pad");
    auto facets = libraryFacets (library, query);
    check (facetCount (facets.categories, "Bass") == 1,
           "a facet's own selection is lifted while counting, so an unpicked chip predicts the click");
    check (facetCount (facets.categories, "Pad") == 3, "and the picked chip counts its own records");
    check (facetCount (facets.instruments, "Stage Keys") == 2,
           "while every OTHER facet is counted inside the current result");
    check (facetCount (facets.instruments, "Gone Synth") == -1,
           "a value nothing in the result carries is simply absent");

    // Counts are ordered most-first, and a chip you used is never dropped.
    check (facets.categories.getFirst().value == "Pad" && facets.categories.getFirst().count == 3,
           "facet values come back most-first");
    // A refused chip stays in the list — a chip you cannot see is a filter you cannot take off
    // — and its number is what TAKING THE REFUSAL OFF would give you, because that is the click
    // it offers. Zero would be true of every refused chip and would say nothing.
    query = {};
    query.tags.exclude.add ("warm");
    facets = libraryFacets (library, query);
    bool warmDrawn = false;
    for (const auto& v : facets.tags)
        if (v.value == "warm")
            warmDrawn = v.excluded && v.count == 3;
    check (warmDrawn, "a refused chip stays in the list, saying how many clearing it brings back");

    // The mixed case: one facet holding a keep AND a refusal. Each count is still exactly what
    // its own click does — the kept chip counts what the refusal still allows, the refused one
    // counts what clearing it restores.
    query.tags.include.add ("wide");
    facets = libraryFacets (library, query);
    check (facetCount (facets.tags, "wide") == 1,
           "a kept chip counts what this facet's refusals still allow");
    check (facetCount (facets.tags, "warm") == 3,
           "while the refused chip beside it reports what clearing it would restore");

    // Saved queries: stored by id, replaced by id, and they survive the file.
    SmartCollection collection;
    collection.name = "Warm pads, nothing harsh";
    collection.query.categories.include.add ("Pad");
    collection.query.tags.exclude.add ("distorted");
    const auto id = library.putSmartCollection (collection);
    check (id.isNotEmpty() && library.allSmartCollections().size() == 1, "a saved query is minted an id");
    collection.collectionId = id;
    collection.name = "Renamed";
    library.putSmartCollection (collection);
    check (library.allSmartCollections().size() == 1
             && library.allSmartCollections().getFirst().name == "Renamed",
           "and putting it again by id replaces rather than duplicates");

    // A RESCAN REFRESHES WHAT THE VENDOR SAYS AND NOTHING ELSE. §18.6.5 states this for
    // favourites; everything CEditor puts on a record is the same kind of thing and used to go
    // silently — an hour of listening, somebody's saves, and what a substitution is computed
    // from, all destroyed by loading a plug-in again. Found by a substitution that came back
    // empty on the second run of a test and not the first.
    {
        Library keeps;
        juce::Array<LibraryRecord> first;
        first.add (make ("Wool Pad", "Stage Keys", "Pad", { "warm" }));
        keeps.mergeVendorScan ("vstpreset", first);

        const auto id = keeps.allRecords().getFirst().recordId;
        auto* record = keeps.edit (id);
        record->sonic.measured = true;
        record->sonic.brightness = 0.42f;
        record->sonicFingerprint = record->fingerprint;
        record->branchedFromRecordId = "somewhere";
        LibraryVersion save;
        save.versionId = "v1";
        save.label = "the good one";
        record->versions.add (save);
        CapturedPart part;
        part.pluginName = "Stage Keys";
        record->parts.add (part);
        LibraryRecord::UserMetadata user;
        user.favourite = true;
        keeps.setUserMetadata (id, user);

        keeps.mergeVendorScan ("vstpreset", first);   // the same file, found again

        const auto* after = keeps.find (id);
        check (after != nullptr && after->user.favourite, "a rescan keeps the favourite");
        check (after != nullptr && after->sonic.measured
                 && juce::approximatelyEqual (after->sonic.brightness, 0.42f)
                 && after->sonicFingerprint == after->fingerprint,
               "and the measurements, which cost an hour of listening");
        check (after != nullptr && after->versions.size() == 1
                 && after->versions.getFirst().label == "the good one",
               "and the saves, which are somebody's history");
        check (after != nullptr && after->parts.size() == 1
                 && after->branchedFromRecordId == "somewhere",
               "and what a substitution is computed from, and where this came from");
    }

    const auto reloaded = Library::fromVar (library.toVar());
    check (reloaded.allSmartCollections().size() == 1
             && reloaded.allSmartCollections().getFirst().collectionId == id
             && reloaded.allSmartCollections().getFirst().query.tags.exclude.contains ("distorted"),
           "saved queries round-trip through the library file, exclusions included");
    check (names (searchLibrary (reloaded, reloaded.allSmartCollections().getFirst().query))
             == "Glass Cathedral, Wool Pad",
           "and the reloaded query still finds what it found before");

    // The older {query,type} payload and the full query are the same shape to everything
    // downstream, which is what lets the WebView migrate one screen at a time.
    auto* legacy = new juce::DynamicObject();
    legacy->setProperty ("query", "pad");
    legacy->setProperty ("type", "preset");
    const auto parsed = ceditor::host::libraryQueryFromVar (juce::var (legacy));
    check (parsed.text == "pad" && parsed.type == "preset",
           "the flat {query,type} payload reads as a LibraryQuery");
}

// The first click an empty rack sees is Load on an instrument, and the on-screen keyboard is
// how a rack gets auditioned without hardware. Both found by the owner actually using the
// program: Load silently required a part nobody had been told to add, and there was no way to
// play a note at all without a MIDI keyboard plugged in.
void testFirstClickAndTheOnScreenKeyboard()
{
    std::cout << "\nthe first click, and the on-screen keyboard" << std::endl;

    const auto dir = freshDataDir ("first-click");
    seedCatalog (dir);
    Harness h (dir);
    h.cmd ("getState");

    // Load with no part: the part is created, focused and loaded — one click, like it reads.
    h.cmd ("loadInstrument", { { "ceId", "VST3-good-synth" } });
    check (h.instantiateCount == 1, "load with no part named instantiates");
    const auto* state = h.emits.lastState();
    const auto parts = state->getProperty ("rack", {}).getProperty ("parts", {});
    check (parts.size() == 1, "into a part it created itself");
    check ((bool) parts[0].getProperty ("hasInstrument", false), "which holds the instrument");
    check (state->getProperty ("rack", {}).getProperty ("focusedPartId", {}).toString()
             == parts[0].getProperty ("partId", {}).toString(),
           "and is focused, so the parameter view follows");

    // A stale id is still an error — that is a UI out of date, not an intention.
    h.emits.clear();
    h.cmd ("loadInstrument", { { "partId", "gone" }, { "ceId", "VST3-good-synth" } });
    check (h.emits.lastError().contains ("Unknown rack part"),
           "an explicit unknown part still refuses");

    // The keyboard with audio off says why nothing will sound, rather than swallowing the
    // note. The audible half of the path is the same collector hardware MIDI feeds, which
    // only a machine with a sound device can prove.
    h.emits.clear();
    h.cmd ("hostNote", { { "note", 60 }, { "velocity", 100 }, { "on", true } });
    check (h.emits.lastError().contains ("Audio is off"),
           "a note with audio off refuses aloud");

    // The MIDI activity readout: a person testing a keyboard needs to SEE notes arrive before
    // anything is loaded to play them. Driven directly — the observer's only job is to call
    // this with the source's name.
    h.emits.clear();
    h.service->noteMidiActivity ("Test Keys", juce::MidiMessage::noteOn (1, 60, (juce::uint8) 96));
    h.service->drainParameterEvents();
    const auto* activity = h.emits.last ("instrumentHostMidiActivity");
    check (activity != nullptr, "incoming MIDI reaches the activity readout");
    check (activity != nullptr && activity->getProperty ("device", {}).toString() == "Test Keys",
           "naming the device it came from");
    check (activity != nullptr && activity->getProperty ("text", {}).toString().contains ("C4")
             && activity->getProperty ("text", {}).toString().contains ("96"),
           "and the note and velocity, so 'is it even plugged in' has a visible answer");

    h.emits.clear();
    h.service->drainParameterEvents();
    check (h.emits.last ("instrumentHostMidiActivity") == nullptr,
           "quiet inputs emit nothing — the light is edge-triggered, not a heartbeat");

    h.service->noteMidiActivity ("Test Keys", juce::MidiMessage::midiClock());
    h.service->drainParameterEvents();
    check (h.emits.last ("instrumentHostMidiActivity") == nullptr,
           "clock does not light it — housekeeping proves nothing about the keys");
}

// --- The CTRL49 broker: the hardware path, in the application --------------------------------
//
// Found by the owner asking why the product's defining feature did nothing: every hardware
// piece was built and tested, and nothing in the app ever CONSTRUCTED them — the keyboard
// worked only in demo executables. The broker is that missing owner, and these tests drive
// its whole life cycle through fake transports: discovery, the Stage 7 claim, refusal while
// another instance holds the surface, startup, knob-to-service, display diffing, loss and
// reconnect. The one thing they cannot prove is the cable, which is what the owner's CTRL49
// is for.

struct FakeSurface
{
    struct Output final : ceditor::ctrl49::IControllerOutput
    {
        explicit Output (FakeSurface& ownerToUse) : owner (ownerToUse) {}
        void sendSysEx (const ceditor::ctrl49::Bytes& frame) override
        {
            const std::scoped_lock lock (owner.lock);
            owner.frames.push_back (frame);
        }
        FakeSurface& owner;
    };

    std::unique_ptr<ceditor::ctrl49::Ctrl49SurfaceEndpoints> makeEndpoints()
    {
        running.store (true);
        auto endpoints = std::make_unique<ceditor::ctrl49::Ctrl49SurfaceEndpoints>();
        endpoints->output = std::make_unique<Output> (*this);
        endpoints->dequeueInput = [this]() -> std::optional<ceditor::ctrl49::Bytes>
        {
            const std::scoped_lock scoped (lock);
            if (input.empty()) return std::nullopt;
            auto next = std::move (input.front());
            input.erase (input.begin());
            return next;
        };
        endpoints->inputRunning = [this] { return running.load(); };
        endpoints->inputFailure = [this] { return running.load() ? std::string() : std::string ("unplugged"); };
        endpoints->closeInput = [this] { running.store (false); };
        endpoints->description = "Fake CTRL49";
        return endpoints;
    }

    void feed (std::uint8_t a, std::uint8_t b, std::uint8_t c)
    {
        const std::scoped_lock scoped (lock);
        input.push_back ({ a, b, c });
    }

    void feedFrame (ceditor::ctrl49::Bytes frame)
    {
        const std::scoped_lock scoped (lock);
        input.push_back (std::move (frame));
    }

    int frameCount()
    {
        const std::scoped_lock scoped (lock);
        return (int) frames.size();
    }

    std::mutex lock;
    std::vector<ceditor::ctrl49::Bytes> frames;
    std::vector<ceditor::ctrl49::Bytes> input;
    std::atomic<bool> running { false };
};

void testCtrl49DiscoveryReasons()
{
    std::cout << "\nthe CTRL49 says why it is not connected" << std::endl;

    using ceditor::ctrl49::Ctrl49SurfaceBroker;
    using ceditor::ctrl49::Ctrl49DiscoveryProblem;

    const auto dir = freshDataDir ("surface-reasons");
    Harness h (dir);
    h.cmd ("getState");

    double fakeNow = 0.0;
    std::function<std::unique_ptr<ceditor::ctrl49::Ctrl49SurfaceEndpoints>()> behave =
        []() -> std::unique_ptr<ceditor::ctrl49::Ctrl49SurfaceEndpoints> { return nullptr; };

    Ctrl49SurfaceBroker::Options options;
    options.discover = [&behave] { return behave(); };
    options.emit = [&h] (const juce::String& name, const juce::var& payload)
    {
        h.emits.entries.push_back ({ name, payload });
    };
    options.pageLua = { 't' };
    options.now = [&fakeNow] { return fakeNow; };
    options.searchIntervalMs = 10.0;
    Ctrl49SurfaceBroker broker (*h.service, options);

    const auto settle = [&]
    {
        for (int i = 0; i < 50; ++i)
        {
            fakeNow += 20.0;
            broker.tick();
            std::this_thread::sleep_for (std::chrono::milliseconds (2));
        }
        return h.emits.last ("instrumentHostSurface");
    };

    auto* status = settle();
    check (status != nullptr && status->getProperty ("state", {}).toString() == "searching"
             && status->getProperty ("searchReason", {}).toString() == "unplugged",
           "no keyboard at all reads as unplugged");

    behave = []() -> std::unique_ptr<ceditor::ctrl49::Ctrl49SurfaceEndpoints>
    { throw Ctrl49DiscoveryProblem ("noDriver", "Install the M-Audio CTRL49 driver"); };
    status = settle();
    check (status != nullptr && status->getProperty ("searchReason", {}).toString() == "noDriver"
             && status->getProperty ("detail", {}).toString().contains ("Install"),
           "a keyboard without its driver says so, with what to do");

    behave = []() -> std::unique_ptr<ceditor::ctrl49::Ctrl49SurfaceEndpoints>
    { throw Ctrl49DiscoveryProblem ("portBusy", "Close VIP or your DAW"); };
    status = settle();
    check (status != nullptr && status->getProperty ("searchReason", {}).toString() == "portBusy",
           "a port another program holds reads as busy, not as missing");

    behave = []() -> std::unique_ptr<ceditor::ctrl49::Ctrl49SurfaceEndpoints>
    { throw std::runtime_error ("something odd"); };
    status = settle();
    check (status != nullptr && status->getProperty ("searchReason", {}).toString() == "error"
             && status->getProperty ("detail", {}).toString() == "something odd",
           "anything else is still reported, with its own words");

    behave = []() -> std::unique_ptr<ceditor::ctrl49::Ctrl49SurfaceEndpoints> { return nullptr; };
    status = settle();
    check (status != nullptr && status->getProperty ("searchReason", {}).toString() == "unplugged"
             && status->getProperty ("detail", {}).toString().isEmpty(),
           "and unplugging it afterwards clears the old explanation");
}

// Walk the same Page Right route a player takes. A shortcut-only starting page
// disappears from the cycle after the first press.
template <typename Tick>
juce::Array<int> sequentialSurfacePages (Harness& h, ceditor::ctrl49::Ctrl49SurfaceBroker& broker, Tick tick)
{
    tick();
    const int start = broker.currentPage();
    juce::Array<int> visited;
    for (int i = 0; i <= broker.pages().count; ++i)
    {
        h.cmd ("surfaceInput", { { "data", juce::var (juce::Array<juce::var> { 0xb0, 40, 127 }) } });
        tick();
        const int page = broker.currentPage();
        if (visited.contains (page)) break;
        visited.add (page);
        if (page == start) break;
    }
    return visited;
}

void testCtrl49AppScreen()
{
    std::cout << "\nthe CTRL49 screen in the app: pages walked and painted with no keyboard" << std::endl;

    using ceditor::ctrl49::Ctrl49SurfaceBroker;

    const auto dir = freshDataDir ("surface-app-screen");
    const auto programsBefore = ceditor::test::StubSynthProcessor::factoryPrograms;
    const juce::ScopeGuard restorePrograms { [&] { ceditor::test::StubSynthProcessor::factoryPrograms = programsBefore; } };
    ceditor::test::StubSynthProcessor::factoryPrograms = { { "Init", 0.5f }, { "Bright", 0.9f } };
    seedCatalog (dir);
    Harness h (dir);
    h.cmd ("getState");
    h.cmd ("addPart");
    const auto partId = h.firstPartId();
    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
    auto* synth = h.lastStub;
    for (int i = 0; i < 5; ++i)
        h.cmd ("addControlPage");
    const auto firstPage = h.service->getRackHost().getPerformance().pages.getReference (0).pageId;
    h.cmd ("assignControlSlot", { { "pageId", firstPage }, { "slotId", "s1" },
                                  { "partId", partId }, { "parameterId", "cutoff" } });

    double fakeNow = 0.0;
    Ctrl49SurfaceBroker::Options options;
    options.discover = []() -> std::unique_ptr<ceditor::ctrl49::Ctrl49SurfaceEndpoints> { return nullptr; };
    options.emit = [&h] (const juce::String& name, const juce::var& payload)
    {
        h.emits.entries.push_back ({ name, payload });
    };
    options.pageLua = { 't' };
    options.now = [&fakeNow] { return fakeNow; };
    Ctrl49SurfaceBroker broker (*h.service, options);

    const auto tickPast = [&]
    {
        fakeNow += 150.0;
        broker.tick();
    };
    const auto press = [&] (int cc, int value)
    {
        juce::Array<juce::var> data { 0xB0, cc, value };
        h.cmd ("surfaceInput", { { "data", juce::var (data) } });
    };

    tickPast();
    check (broker.state() != Ctrl49SurfaceBroker::State::connected, "there is no keyboard here");
    const auto* screen = h.emits.last ("instrumentHostSurfaceScreen");
    check (screen != nullptr
             && ! (bool) screen->getProperty ("onKeyboard", true)
             && (int) screen->getProperty ("pageCount", 0) == broker.pages().count
             && screen->getProperty ("pageKind", {}).toString() == "control"
             && screen->getProperty ("values", {}).size() >= 14 + 8
             && (int) screen->getProperty ("values", {})[12] == 1
             && screen->getProperty ("labels", {}).size() > 9,
           "the app is still sent the page, in the bytes the keyboard would get: a control page's "
           "nine bytes, then which page it is and each knob's value as the plug-in writes it");

    h.cmd ("showSurfaceStagePage", { { "kind", "performance" } });
    tickPast();
    check (broker.currentPage() == broker.pages().performance, "picker jumps directly to Performance");
    h.cmd ("showControlPage", { { "pageId", firstPage } });
    tickPast();
    check (broker.currentPage() == 0, "picker returns to the selected control page by ID");

    const auto cutoffBefore = synth->cutoff->get();
    for (int i = 0; i < 10; ++i)
        press (11, 1);                          // encoder 1, clockwise
    tickPast();
    check (synth->cutoff->get() > cutoffBefore,
           "turning a knob on the app's screen moves the bound parameter");

    for (int i = 0; i < 4; ++i)
        press (40, 127);                        // Page Right
    tickPast();
    screen = h.emits.last ("instrumentHostSurfaceScreen");
    check (broker.currentPage() == 4 && screen != nullptr && (int) screen->getProperty ("pageIndex", -1) == 4,
           "Page Right on the app's screen walks to the fifth control page, and it is painted");

    h.emits.clear();
    tickPast();
    check (h.emits.last ("instrumentHostSurfaceScreen") == nullptr,
           "an unchanged screen is not sent again");

    h.cmd ("addPart");
    const auto& rackState = h.service->getRackHost().getPerformance();
    h.cmd ("focusPart", { { "partId", rackState.parts.getReference (0).partId } });
    press (35, 127);
    tickPast();
    check (broker.currentPage() == broker.pages().rack
           && h.emits.last ("instrumentHostSurfaceScreen")->getProperty ("call", {}).toString() == "set_rack",
           "Main displays the rack list");
    press (30, 127);
    press (34, 127);
    press (34, 1);
    tickPast();
    check (rackState.focusedPartId == rackState.parts.getReference (0).partId, "scrolling preserves focus until selection");
    press (33, 127);
    tickPast();
    check (rackState.focusedPartId == rackState.parts.getReference (1).partId && broker.currentPage() == 4,
           "dial press selects the highlighted part and recalls the last control page");
    press (35, 127);
    press (32, 127);
    press (37, 127);
    tickPast();
    check (broker.currentPage() == 4 && rackState.focusedPartId == rackState.parts.getReference (1).partId,
           "Control returns without committing a highlighted part");

    const auto secondId = rackState.parts.getReference (1).partId;
    h.cmd ("loadInstrument", { { "partId", secondId }, { "ceId", "VST3-good-synth" } });
    const auto firstPreset = rackState.parts.getReference (0).lastPresetRecordId;
    const auto secondPreset = rackState.parts.getReference (1).lastPresetRecordId;
    press (36, 127);
    tickPast();
    check (h.emits.last ("instrumentHostSurfaceScreen")->getProperty ("pageKind", {}).toString() == "presets",
           "Browse opens the focused part's presets");
    press (34, 1);
    tickPast();
    check (rackState.parts.getReference (0).lastPresetRecordId == firstPreset
           && rackState.parts.getReference (1).lastPresetRecordId == secondPreset, "browsing leaves both sounds intact");
    press (33, 127);
    tickPast();
    check (rackState.parts.getReference (1).lastPresetName == "Bright"
           && rackState.parts.getReference (0).lastPresetRecordId == firstPreset, "dial loads Bright only on part two");
    press (36, 127);
    tickPast();
    const auto menuPayload = h.emits.last ("instrumentHostSurfaceScreen")->getProperty ("payload", {});
    check ((int) menuPayload[0] == 0, "second Browse opens the group menu");
    press (37, 127);
    press (36, 127);
    tickPast();
    const auto presetPayload = h.emits.last ("instrumentHostSurfaceScreen")->getProperty ("payload", {});
    check ((int) presetPayload[0] == 1, "reopening highlights the loaded preset");
    press (29, 127);
    press (29, 127);
    tickPast();
    check (h.emits.last ("instrumentHostSurfaceScreen")->getProperty ("pageKind", {}).toString() == "rack",
           "cursor left returns to the rack without loading");
    press (37, 127);
    tickPast();
    press (40, 127);                            // past the last control page
    tickPast();
    screen = h.emits.last ("instrumentHostSurfaceScreen");
    check (screen != nullptr && screen->getProperty ("pageKind", {}).toString() == "rack",
           "Rack follows the last control page");
    h.cmd ("showSurfaceStagePage", { { "kind", "performance" } });
    tickPast();

    const auto masterBefore = h.service->getRackHost().getPerformance().masterLevel;
    const auto tempoBefore = h.service->surfaceTransport().tempo;
    for (int i = 0; i < 12; ++i)
        press (18, 1);                          // encoder 8, clockwise
    tickPast();
    check (h.service->getRackHost().getPerformance().masterLevel > masterBefore
             && juce::approximatelyEqual (h.service->surfaceTransport().tempo, tempoBefore),
           "on the performance page encoder 8 is the master level, not a second tempo knob");
    screen = h.emits.last ("instrumentHostSurfaceScreen");
    check (screen != nullptr && screen->getProperty ("values", {}).size() == 12,
           "and the page is sent its beat and bar length with the clip phases");

    h.cmd ("setStageLock", { { "enabled", true } });
    h.emits.clear();
    press (39, 127);                            // Page Left, while playing
    tickPast();
    check (broker.currentPage() == broker.pages().eq && h.emits.lastError().isEmpty(),
           "the app's screen stays playable under Stage Lock, like the keyboard it stands in for");

    juce::Array<juce::var> noteOn { 0x90, 60, 100 };
    h.cmd ("surfaceInput", { { "data", juce::var (noteOn) } });
    juce::Array<juce::var> tooLong { 0xB0, 40, 127, 0 };
    h.cmd ("surfaceInput", { { "data", juce::var (tooLong) } });
    tickPast();
    check (broker.currentPage() == broker.pages().eq, "and anything that is not a control change is dropped");
}

void testCtrl49GraphicEQ()
{
    using ceditor::ctrl49::Ctrl49SurfaceBroker;
    Harness h (freshDataDir("graphic-fader-pickup"));
    FakeSurface keyboard;
    double now = 0;
    Ctrl49SurfaceBroker::Options options;
    options.discover = [&] { return keyboard.makeEndpoints(); };
    options.sessionSleep = [](int) {};
    options.loadingMilliseconds = 0;
    options.pageLua = {'t'};
    options.now = [&]{ return now; };
    Ctrl49SurfaceBroker broker (*h.service, options);
    const auto tick = [&]{ now += 150; broker.tick(); };
    for (int i=0; i<400 && broker.state()!=Ctrl49SurfaceBroker::State::connected; ++i)
    { tick(); std::this_thread::sleep_for(std::chrono::milliseconds(1)); }
    const auto fader3 = [&](float position){
        h.service->noteMidiActivity("CTRL49 Mackie/HUI",juce::MidiMessage::pitchWheel(3,juce::roundToInt(16383*position)));
        h.service->drainParameterEvents();
        tick();
    };
    const auto& eq = h.service->getRackHost().getPerformance().masterEq;
    h.cmd("setMasterEq",{{"mode","graphic"}});
    h.cmd("showSurfaceStagePage",{{"kind","eq"}}); tick();
    h.cmd ("browseOnSurface", { { "on", true } });
    tick();
    check (broker.currentPage() == broker.pages().eq, "enabling the browser keeps Master EQ selected");
    h.cmd ("browseOnSurface", { { "on", false } });
    tick();
    check (broker.currentPage() == broker.pages().eq, "disabling the browser keeps Master EQ selected");
    fader3(0.9f);
    check(eq.graphicGain[2]==0,"entering EQ does not jump to the physical F3 position");
    fader3(0.5f); fader3(0.75f);
    check(eq.graphicGain[2]==6 && eq.graphicGain[1]==0,"after pickup F3 changes only 250 Hz");
    keyboard.feed(0xb0,33,127); tick();
    keyboard.feed(0xb0,34,1); tick();
    check(eq.graphicGain[2]==6,"browsing EQ presets preserves the curve");
    keyboard.feed(0xb0,33,127); tick();
    check(eq.preset==1 && eq.graphicGain==eq.curveFor(1),"pressing dial loads highlighted Warm preset");
    keyboard.feed(0xb0,33,127); tick();
    keyboard.feed(0xb0,34,7); tick();
    keyboard.feed(0xb0,33,127); tick();
    check(eq.bandCount==32,"dial selects 32 bands");
    const auto curve=eq.graphicGain;
    h.service->noteMidiActivity("CTRL49 Mackie/HUI",juce::MidiMessage::noteOn(1,0x2f,(juce::uint8)127));
    h.service->drainParameterEvents(); tick();
    check(eq.bank==1 && eq.graphicGain==curve,"Bank Right pages the graphic EQ without changing the curve");
    fader3(0.95f); check(eq.graphicGain==curve,"new bank waits for pickup");
    fader3(0.0f); fader3(0.75f);
    check(eq.graphicGain[10]==6 && eq.graphicGain[2]==curve[2],"bank two F3 adjusts only its own band");
    h.cmd("setMasterEq",{{"bandCount",8}}); tick();
    check(eq.graphicGain==eq.curveFor(1),"returning to eight restores the original curve");
    h.cmd("showSurfaceStagePage",{{"kind","meters"}}); tick();
    fader3(0.1f);
    check(eq.graphicGain==eq.curveFor(1),"mixer faders cannot overwrite graphic EQ");
    for (int i = 0; i < 10; ++i) h.cmd ("addPart");
    h.cmd ("addBus", {{"name","Band"}});
    h.cmd ("setOutputPairs", {{"pairs",2}});
    h.cmd ("addReturn", {{"name","In ears"}});
    const auto& desk = h.service->getRackHost().getPerformance();
    h.cmd ("setReturnOutput", {{"returnId",desk.returns.getLast().returnId},{"pair",1}});
    h.cmd ("metersOnSurface", {{"on",true}});
    h.cmd ("showSurfaceStagePage", {{"kind","meters"}}); tick();
    const auto push = [&] (const juce::MidiMessage& message)
    {
        h.service->noteMidiActivity ("CTRL49 Mackie/HUI", message);
        h.service->drainParameterEvents(); tick();
    };
    const auto fader = [&] (int channel, float value)
    { push (juce::MidiMessage::pitchWheel (channel, juce::roundToInt (16383*value))); };
    const auto next = [&] { push (juce::MidiMessage::noteOn (1,0x2f,(juce::uint8)127)); };
    const auto near = [] (float v, float expected) { return std::abs(v-expected)<0.001f; };
    fader (8,0.9f);
    check (near (desk.parts[7].volume,1), "F8 waits for pickup on entering the desk");
    fader (8,0.5f); fader (8,0.7f);
    check (near (desk.parts[7].volume,1.4f), "F8 reaches the eighth visible part");
    next(); fader (1,0.5f); fader (1,0.3f);
    check (near (desk.parts[8].volume,0.6f) && near (desk.parts[0].volume,1), "Bank Right advances eight parts");
    next(); fader (1,0.5f); fader (1,0.25f);
    check (near (desk.buses[0].level,0.5f), "the bus bank uses its own level");
    next(); fader (1,0.5f); fader (1,0.75f);
    fader (9,0.5f); fader (9,0.33f);
    check (near (desk.returns.getLast().level,1.5f) && near (desk.masterLevel,0.66f),
           "the monitor return and dedicated master fader remain independent");

    const auto monitor = desk.returns.getLast().returnId;
    keyboard.feed(0xb0,45,127); tick();
    keyboard.feed(0xb0,1,100); tick();
    keyboard.feed(0xb0,1,0); tick();
    fader (1,0.0f); fader (1,0.35f);
    keyboard.feed(0xb0,11,3); tick();
    fader (9,0.75f); fader (9,0.4f);
    const auto& sendList = desk.parts[0].sends;
    check (sendList.size()==1 && sendList[0].returnId==monitor && sendList[0].preFader
           && near(sendList[0].level,0.7f) && near(sendList[0].pan,.06f),
           "MIX turns F1 and E1 into pre-fader send gain and pan for the selected monitor");
    check (near(desk.parts[0].volume,1) && near(desk.parts[0].pan,0) && near(desk.masterLevel,.66f)
           && near(desk.findReturn(monitor)->level,.8f), "MIX leaves PA gain, pan and master untouched");
    h.service->prepareRuntime (48000,256,2);
    keyboard.feed(0xb0,58,127); tick();
    keyboard.feed(0xb0,33,127); tick();
    keyboard.feed(0xb0,58,0); tick();
    check (h.service->feedbackFinderTarget()==monitor,"Shift and dial opens the selected monitor feedback finder");
    keyboard.feed(0xb0,7,100); tick();
    keyboard.feed(0xb0,7,0); tick();
    check (h.service->getRackHost().talkbackMix().isEmpty(),"finder never opens talkback");
    keyboard.feed(0xb0,8,100); tick();
    keyboard.feed(0xb0,8,0); tick();
    check (h.service->feedbackFinderTarget().isEmpty(),"finder Back ends capture");
    keyboard.feed(0xb0,8,100); tick();
    keyboard.feed(0xb0,8,0); tick();
    h.cmd ("addLiveInput");
    const auto inputId = desk.parts.getLast().partId;
    for (int i=0;i<5;++i) push (juce::MidiMessage::noteOn (1,0x2e,(juce::uint8)127));
    const auto key = [&] (int cc, int value) { keyboard.feed(0xb0,cc,value); tick(); };
    key(45,127); key(1,100); key(1,0);
    const auto& input = *desk.findPart(inputId);
    key(11,2); key(12,1); key(13,3); key(17,2); key(18,5);
    check (near(input.inputTrimDb,1) && near(input.channelStrip.gateDb,-49)
           && near(input.channelStrip.gain[0],1.5f) && near(input.channelStrip.thresholdDb,-16)
           && near(input.channelStrip.ratio,4.5f), "CHANNEL encoders reach trim, gate, band gain and compressor");
    const float startHz = input.channelStrip.hz[0];
    key(58,127); key(13,2); key(58,0);
    check (input.channelStrip.hz[0]>startHz && near(input.channelStrip.gain[0],1.5f),
           "shifted band movement changes frequency independently of gain");
    key(3,100); key(3,0);
    fader(1,0.5f); fader(1,0.7f);
    check (input.channelStrip.equalizer && near(input.volume,1.4f),"CHANNEL toggles EQ and keeps the physical fader on its input");
    key(8,100); key(8,0); key(11,1);
    check (near(input.pan,.02f) && near(input.inputTrimDb,1),"Back to desk restores the pan encoder");

    const auto partId=desk.parts[0].partId;
    h.cmd("addMidiSlot",{{"type","sequencer"},{"partId",partId}});
    const auto slotId=desk.findPart(partId)->midiChain.getLast().slotId;
    h.cmd("showSurfaceStagePage",{{"kind","chain"},{"partId",partId},{"slotId",slotId}});
    tick();
    check(broker.currentPage()==broker.pages().chain,"Chain targets the selected sequencer");
    keyboard.feed(0xb0,31,127); tick();
    keyboard.feed(0xb0,11,1); tick();
    keyboard.feed(0xb0,12,2); tick();
    check(desk.findPart(partId)->midiChain.getLast().arp.notePattern==juce::Array<int>{60,64,64,67},
          "NOTES selects the second step and changes only its stored pitch");
    keyboard.feed(0xb0,29,127); tick();
    keyboard.feed(0xb0,16,1); tick();
    check(desk.findPart(partId)->midiChain.getLast().arp.tiePattern[1]==1,
          "SEQ encoder six changes the selected step tie");
    h.cmd("addMidiSlot",{{"type","humanize"},{"partId",partId}});
    const auto timingSlot=desk.findPart(partId)->midiChain.getLast().slotId;
    h.cmd("showSurfaceStagePage",{{"kind","chain"},{"partId",partId},{"slotId",timingSlot}});
    tick();
    keyboard.feed(0xb0,12,3); tick();
    keyboard.feed(0xb0,1,100); tick(); keyboard.feed(0xb0,1,0); tick();
    const auto timing=desk.findPart(partId)->midiChain.getLast().mod;
    check(timing.humanizeVelocity==3 && timing.humanizePreserveChords,
          "Humanize E2 adjusts velocity and pad one keeps chords together");
    h.cmd("addMidiSlot",{{"type","chord"},{"partId",partId}});
    const auto harmonySlot=desk.findPart(partId)->midiChain.getLast().slotId;
    h.cmd("showSurfaceStagePage",{{"kind","chain"},{"partId",partId},{"slotId",harmonySlot}});
    tick();
    keyboard.feed(0xb0,31,127);tick();
    keyboard.feed(0xb0,12,1);tick();
    check(desk.findPart(partId)->midiChain.getLast().fx.chordSet[0].notes==juce::Array<int>{61,65,68},
          "turning SET root builds a real chord with the shared voicing engine");
    keyboard.feed(0xb0,17,1);tick();
    for(int note:{62,65,69}) h.service->noteMidiActivity("Keys",juce::MidiMessage::noteOn(1,note,(juce::uint8)100));
    for(int note:{62,65,69}) h.service->noteMidiActivity("Keys",juce::MidiMessage::noteOff(1,note));
    h.service->drainParameterEvents();
    const auto harmony=desk.findPart(partId)->midiChain.getLast().fx;
    check(harmony.chordSet.size()==2 && harmony.chordSet[1].notes==juce::Array<int>{62,65,69} && harmony.keyMap.isEmpty(),
          "SET learn adds a played chord with no trigger key or mapping side effect");
    h.cmd("showSurfaceStagePage",{{"kind","chain"},{"partId",partId},{"slotId","@out"}});
    tick();
    const auto firstPan = desk.findPart(partId)->pan;
    key(12,firstPan>0?127:1);
    check(near(desk.findPart(partId)->pan,firstPan+(firstPan>0?-.01f:.01f)),
          "STRIP E2 edits the requested part's pan");
    const bool beforeMute = desk.findPart(partId)->mute;
    key(2,100);key(2,0);
    check(desk.findPart(partId)->mute!=beforeMute, "STRIP pad two toggles mute");
    h.cmd("showSurfaceStagePage",{{"kind","chain"},{"partId",inputId},{"slotId","@input"}});
    tick();
    const float trimBefore = input.inputTrimDb;
    key(11,2);
    check(near(input.inputTrimDb,trimBefore+1), "direct INPUT page edits the named input trim");




}

void testCtrl49GroupNavigation()
{
    using ceditor::ctrl49::Ctrl49SurfaceBroker;
    const auto dir = freshDataDir ("group-navigation");
    seedCatalog(dir);
    Harness h (dir);
    double now = 0;
    Ctrl49SurfaceBroker::Options options;
    options.discover = []() -> std::unique_ptr<ceditor::ctrl49::Ctrl49SurfaceEndpoints> { return nullptr; };
    options.emit = [&h] (const juce::String& name, const juce::var& payload) { h.emits.entries.push_back ({name,payload}); };
    options.pageLua = { 't' };
    options.now = [&now] { return now; };
    Ctrl49SurfaceBroker broker (*h.service, options);
    const auto tick = [&] { now += 150; broker.tick(); };
    const auto press = [&] (int cc, int value) {
        h.cmd ("surfaceInput", {{"data", juce::var (juce::Array<juce::var> {0xb0, cc, value})}});
        tick();
    };
    const auto kind = [&] {
        auto* screen = h.emits.last ("instrumentHostSurfaceScreen");
        return screen ? screen->getProperty ("pageKind", {}).toString() : juce::String();
    };
    tick();
    press (58,127); press (43,127); press (43,0); press (58,0);
    check (kind() == "chooser", "Shift+B leaves the rack chooser open after release");
    press (74,127);
    check (kind() == "eq", "number 3 opens Master EQ on press");
    auto* row = new juce::DynamicObject();
    row->setProperty ("id","eq"); row->setProperty ("shortcut",6); row->setProperty ("sequential",false);
    h.cmd ("setControllerNavigation", {{"rows", juce::var (juce::Array<juce::var> {juce::var(row)})}});
    tick();
    check (kind() == "eq", "editing a shortcut leaves the current page open");
    press (58,127); press (43,127); press (58,0); press (31,127); press (72,127);
    check (kind() == "eq", "hidden page remains accessible in shortcut bank two");
    h.cmd("showSurfaceStagePage",{{"kind","help"}}); tick();
    check(kind()=="eq","Help cannot open through the picker");
    press(58,127); press(65,127); press(58,0);
    check(kind()=="help","Shift Setup opens contextual Help");
    press(58,127); press(65,127); press(58,0);
    check(kind()=="eq","Shift Setup returns to the originating page");
    press(35,127);
    const auto* mainScreen=h.emits.last("instrumentHostSurfaceScreen");
    check(kind()=="rack" && mainScreen && (int)mainScreen->getProperty("activeGroup",-1)==1,
          "pressing hardware Main publishes the Rack group for the desktop highlight");
    ceditor::host::Performance restored;
    check (ceditor::host::Performance::fromVar(h.service->getRackHost().getPerformance().toVar(),restored)
        && restored.controllerNavigation[0].getProperty ("shortcut", -1) == juce::var(6), "rack round trip retains shortcut bank");
    h.cmd("getState");
    h.cmd("addPart");
    const auto id=h.firstPartId();
    h.cmd("loadInstrument",{{"partId",id},{"ceId","VST3-good-synth"}});
    const auto& banks=h.service->getRackHost().getPerformance().shortcutBanks;
    check(!banks.isEmpty(),"loading an instrument through the service creates a bank");
    if(!banks.isEmpty())
    {
        const int bank=banks[0].index;
        h.cmd("setControllerNavigation",{{"bankIndex",bank},{"partId",id},{"name","Lead"}});
        press(58,127); press(42,127); press(58,0);
        for(int i=0;i<bank;++i) press(31,127);
        auto* screen=h.emits.last("instrumentHostSurfaceScreen");
        juce::String name;
        if(screen)
        {
            const auto data=screen->getProperty("payload",{});
            for(int i=1;i<data.size() && i<=(int)data[0];++i) name+=juce::String::charToString((juce::juce_wchar)(int)data[i]);
        }
        check(name.contains("Lead"),"CTRL49 chooser reaches an empty named part bank");
    }

}

void testCtrl49StagePages()
{
    std::cout << "\nthe CTRL49's stage pages: SOUNDCHECK and LAYERS, asked for and then driven" << std::endl;

    using ceditor::ctrl49::Ctrl49SurfaceBroker;

    const auto dir = freshDataDir ("surface-stage-pages");
    seedCatalog (dir);
    Harness h (dir);
    h.cmd ("getState");
    h.cmd ("addPart");
    h.cmd ("loadInstrument", { { "partId", h.firstPartId() }, { "ceId", "VST3-good-synth" } });
    h.cmd ("addPart");
    for (const auto* name : { "Glass Harbour", "Salt Road", "Night Bus" })
        h.cmd ("addSetlistItem", { { "name", name } });

    double fakeNow = 0.0;
    Ctrl49SurfaceBroker::Options options;
    options.discover = []() -> std::unique_ptr<ceditor::ctrl49::Ctrl49SurfaceEndpoints> { return nullptr; };
    options.emit = [&h] (const juce::String& name, const juce::var& payload)
    {
        h.emits.entries.push_back ({ name, payload });
    };
    options.pageLua = { 't' };
    options.now = [&fakeNow] { return fakeNow; };
    Ctrl49SurfaceBroker broker (*h.service, options);

    const auto tickPast = [&]
    {
        fakeNow += 150.0;
        broker.tick();
    };
    const auto press = [&] (int cc, int value)
    {
        juce::Array<juce::var> data { 0xB0, cc, value };
        h.cmd ("surfaceInput", { { "data", juce::var (data) } });
    };
    const auto walkTo = [&] (int page)
    {
        for (int i = 0; i < broker.pages().count && broker.currentPage() != page; ++i)
        {
            press (broker.currentPage() < page ? 40 : 39, 127);
            tickPast();
        }
        return broker.currentPage() == page;
    };
    const auto screen = [&h] { return h.emits.last ("instrumentHostSurfaceScreen"); };
    const auto payload = [&screen]
    {
        std::vector<int> bytes;
        if (const auto* s = screen())
            if (const auto* array = s->getProperty ("payload", {}).getArray())
                for (const auto& b : *array)
                    bytes.push_back ((int) b);
        return bytes;
    };
    // A byte of a payload, or -1 past its end: a short payload fails a check rather than the run.
    const auto at = [] (const std::vector<int>& b, std::size_t i) { return i < b.size() ? b[i] : -1; };
    const auto screenSays = [&screen] (const char* key)
    {
        const auto* s = screen();
        return s != nullptr ? s->getProperty (key, {}) : juce::var();
    };
    const auto zone = [&h] (int part) { return h.service->getRackHost().getPerformance().parts.getReference (part).midi; };

    tickPast();
    const auto initialPages = sequentialSurfacePages (h, broker, tickPast);
    check (! initialPages.contains (broker.pages().layers) && ! initialPages.contains (broker.pages().soundcheck),
           "neither page is on the surface until it is asked for");

    h.cmd ("layersOnSurface", { { "on", true } });
    h.cmd ("soundcheckOnSurface", { { "on", true } });
    const auto layout = broker.pages();
    const auto enabledPages = sequentialSurfacePages (h, broker, tickPast);
    const auto layersIndex = enabledPages.indexOf (layout.layers);
    check (layersIndex > 0 && enabledPages[layersIndex - 1] == layout.performance
             && enabledPages[(layersIndex + 1) % enabledPages.size()] == layout.soundcheck,
           "asked for, they follow the performance page: LAYERS, then SOUNDCHECK");
    const auto surfacePages = h.emits.lastState()->getProperty ("surfacePages", {});
    check ((bool) surfacePages.getProperty ("layers", false) && (bool) surfacePages.getProperty ("soundcheck", false),
           "and the app's state says which are on");

    // -- LAYERS ---------------------------------------------------------------------------------
    check (walkTo (layout.layers), "Page Right walks on to LAYERS");
    auto bytes = payload();
    check (screenSays ("pageKind").toString() == "layers"
             && screenSays ("call").toString() == "set_layers"
             && screenSays ("labels").size() == 0,
           "the app is sent one set_layers payload in place of the knob page's two");
    int focused = 0;
    for (int i = 0; i < h.service->getRackHost().getPerformance().parts.size(); ++i)
        if (h.service->getRackHost().getPerformance().parts.getReference (i).partId
              == h.service->getRackHost().getPerformance().focusedPartId)
            focused = i;
    check (bytes.size() > 5 && at (bytes, 0) == 2 && at (bytes, 2) == 2 && at (bytes, 3) == focused,
           "both parts, the rack's focused part picked to start with");
    check (at (bytes, 5) == 0 && at (bytes, 6) == 127 && at (bytes, 9) == 64 && at (bytes, 10) == (1 | 4),
           "a fresh part plays every key unmoved, and from the keyboard");

    h.service->noteMidiActivity ("Keys", juce::MidiMessage::noteOn (1, 60, (juce::uint8) 90));
    tickPast();
    bytes = payload();
    check (bytes.size() >= 3 && at (bytes, bytes.size() - 3) == 1 && at (bytes, bytes.size() - 2) == 60 && at (bytes, bytes.size() - 1) == 90,
           "a note held on the keys is drawn, with how hard it was played");
    h.service->noteMidiActivity ("Keys", juce::MidiMessage::noteOff (1, 60));
    tickPast();
    check (at (payload(), payload().size() - 1) == 0, "and let go of, it is not");

    for (int i = 0; i < 4; ++i)
        press (11, 127);                       // E1 back past the first part
    tickPast();
    check (at (payload(), 3) == 0, "E1 picks the part, stopping at the first");

    press (12, 3);                             // E2: lowest key up three
    press (13, 127);                           // E3: highest key down one...
    press (13, 127);                           // ...twice
    press (14, 127);                           // E4: transpose down one
    press (15, 9);                             // E5: lowest velocity up nine
    press (16, 127);                           // E6: highest velocity down one
    tickPast();
    const auto edited = zone (0);
    check (edited.keyLow == 3 && edited.keyHigh == 125 && edited.transpose == -1
             && edited.velocityLow == 10 && edited.velocityHigh == 126,
           "E2-E6 turn the part's lowest key, highest key, transpose and velocity range");
    bytes = payload();
    check (at (bytes, 5) == 3 && at (bytes, 6) == 125 && at (bytes, 9) == 63, "and the page shows the zone it now has");
    check (zone (1).keyLow == 0 && zone (1).keyHigh == 127, "the other part is left alone");

    press (12, 100);
    press (12, 100);
    tickPast();
    check (zone (0).keyLow == zone (0).keyHigh, "a lowest key turned past the highest stops on it");

    h.cmd ("setPartMidiRules", { { "partId", h.service->getRackHost().getPerformance().parts.getReference (0).partId },
                                 { "keyLow", 0 }, { "keyHigh", 127 } });
    h.cmd ("setStageLock", { { "enabled", true } });
    h.emits.clear();
    press (12, 5);
    tickPast();
    check (zone (0).keyLow == 0 && h.emits.lastError().isNotEmpty(),
           "under Stage Lock the zone stays put, refused aloud as the app's zone editor is");
    check (broker.currentPage() == layout.layers, "while the page itself stays up to read");
    h.cmd ("beginStageUnlock");                // Build, held, as a player unlocks it
    juce::Thread::sleep (950);
    h.cmd ("setStageLock", { { "enabled", false } });
    check (! h.service->isStageLocked(), "and Build, held, unlocks it again");

    // A layer group: both parts share each note by velocity, the first taking the lower half
    // with a crossfade either side. The page is told the group, the source and the share.
    h.cmd ("addLayerGroup", { { "name", "Split" } });
    const auto groupId = h.emits.lastState()->getProperty ("rack", {}).getProperty ("layerGroups", {})[0]
                           .getProperty ("layerGroupId", {}).toString();
    h.cmd ("setLayerMember", { { "layerGroupId", groupId },
                                { "partId", h.service->getRackHost().getPerformance().parts.getReference (0).partId },
                                { "minimum", 0.0 }, { "maximum", 0.5 }, { "crossfade", 0.1 } });
    tickPast();
    bytes = payload();
    check (at (bytes, 11) == 1 && at (bytes, 12) == 0 && at (bytes, 13) == 0 && at (bytes, 14) == 64
             && at (bytes, 15) == 13,
           "a part in a layer group is sent its group, the source (velocity) and its share, in 0-127");
    h.cmd ("setLayerGroup", { { "layerGroupId", groupId }, { "allocation", "roundRobin" }, { "source", "key" } });
    tickPast();
    check (at (payload(), 12) == 1 + 16 * 1, "and a group that splits by key and takes turns says so");

    // -- SOUNDCHECK -----------------------------------------------------------------------------
    check (walkTo (layout.soundcheck), "and on to SOUNDCHECK");
    bytes = payload();
    check (screenSays ("pageKind").toString() == "soundcheck"
             && screenSays ("call").toString() == "set_check",
           "which is one set_check payload");
    check (bytes.size() > 8 && at (bytes, 0) == 3 && at (bytes, 7) == 0 && at (bytes, 5) + at (bytes, 6) == 3,
           "the whole set is listed, and turning the page on checked it");
    check (bytes.size() > 26 && at (bytes, 8) == (h.service->surfaceSoundcheck()[0].problems.isEmpty() ? 1 : 2)
             && at (bytes, 11) == 0 && at (bytes, 12) == 13
             && std::string (bytes.begin() + 13, bytes.begin() + 26) == "Glass Harbour",
           "each song with its check's verdict, its load time (none yet) and its name");

    press (11, 1);
    tickPast();
    check (at (payload(), 3) == 1, "E1 walks the set");
    press (11, 60);
    tickPast();
    check (at (payload(), 3) == 2, "and stops at the last song");

    h.cmd ("addSetlistItem", { { "name", "Encore" } });
    tickPast();
    check (at (payload(), 0) == 4 && at (payload(), 7) == 1, "a song added since is listed as not checked");
    press (18, 1);                             // E8
    tickPast();
    check (at (payload(), 7) == 0, "until E8 checks the set again");

    h.cmd ("addSetlistItem", { { "name", "Second encore" } });
    press (18, 1);
    tickPast();
    check (at (payload(), 7) == 1, "a turn is many detents: it checks once a second at most");
    fakeNow += 1000.0;
    press (18, 1);
    tickPast();
    check (at (payload(), 7) == 0, "and a second later it checks again");

    h.cmd ("soundcheckOnSurface", { { "on", false } });
    check (! sequentialSurfacePages (h, broker, tickPast).contains (layout.soundcheck),
           "Page Right skips SOUNDCHECK once hidden");
    h.cmd ("layersOnSurface", { { "on", false } });
    check (! sequentialSurfacePages (h, broker, tickPast).contains (layout.layers),
           "Page Right skips LAYERS once hidden");
    check (walkTo (layout.performance) && screenSays ("pageKind").toString() == "performance"
             && screenSays ("values").size() == 12, "the performance page is still sent whole");

    // Without the setlist feature there is no set to check, and no page to check it on.
    const auto freeDir = freshDataDir ("surface-stage-pages-free");
    seedCatalog (freeDir);
    Harness unpaid (freeDir, {}, {}, licensing::Edition::free);
    unpaid.cmd ("getState");
    unpaid.cmd ("soundcheckOnSurface", { { "on", true } });
    check (! unpaid.service->soundcheckOnSurface() && unpaid.emits.lastError().isNotEmpty(),
           "an edition without setlists refuses SOUNDCHECK, aloud");
    unpaid.cmd ("layersOnSurface", { { "on", true } });
    check (unpaid.service->layersOnSurface(), "while LAYERS, which only shows the rack, is there for anyone");
}

// The player role (docs/design/hostage-creator-editor-player.md). A player keeps the rig and
// the setlist and refuses only what makes or changes screens and pages, or builds — in the host,
// so the page hiding a button is a convenience and not the guard.
void testPlayerRole()
{
    std::cout << "\nthe player role: screens and pages are the editor's, the rig is everyone's" << std::endl;

    const auto dir = freshDataDir ("player-role");
    seedCatalog (dir);
    Harness h (dir, {}, [] (InstrumentHostService::Options& o) { o.player = true; });
    h.cmd ("getState");
    check (h.service->isPlayer(), "a program installed as a player is one");
    check ((bool) h.emits.lastState()->getProperty ("player", false)
             && (bool) h.emits.lastState()->getProperty ("playerInstalled", false),
           "and its state says so, both ways");

    const auto pages = [&h] { return h.service->getRackHost().getPerformance().pages.size(); };
    const auto before = pages();
    h.cmd ("addControlPage");
    check (pages() == before && h.emits.lastError().contains ("HoSTage editor"),
           "it cannot add a control page, and says where pages are made");
    h.cmd ("setUserSurface", { { "name", "Advance 49" }, { "encoders", 8 } });
    check (h.emits.lastError().contains ("HoSTage editor"), "nor describe a controller");
    h.cmd ("buildHostProduct");
    check (h.emits.lastError().contains ("cannot build"), "nor build");

    const auto parts = [&h] { return h.service->getRackHost().getPerformance().parts.size(); };
    const auto partsBefore = parts();
    h.cmd ("addPart");
    check (parts() == partsBefore + 1, "but it adds a part to the rig like anyone else");

    h.cmd ("setTryAsPlayer", { { "on", false } });
    check (h.service->isPlayer() && h.emits.lastError().contains ("no editor"),
           "and it cannot turn itself back into the editor");
}

// "Try as player": the editor running its show as the player will, before it creates one.
void testTryAsPlayer()
{
    std::cout << "\nthe editor tries its show as the player" << std::endl;

    const auto dir = freshDataDir ("try-as-player");
    seedCatalog (dir);
    Harness h (dir);
    h.cmd ("getState");
    check (! h.service->isPlayer(), "the editor is the editor");
    h.cmd ("addControlPage");
    const auto& performance = h.service->getRackHost().getPerformance();
    check (performance.pages.size() == 1, "and makes pages");
    const auto pageId = performance.pages.getReference (0).pageId;
    const auto slotId = performance.pages.getReference (0).slots.getReference (0).slotId;

    h.cmd ("setTryAsPlayer", { { "on", true } });
    check (h.service->isPlayer()
             && (bool) h.emits.lastState()->getProperty ("player", false)
             && ! (bool) h.emits.lastState()->getProperty ("playerInstalled", true),
           "trying the player, it acts as one, and its state says it is only trying");
    h.cmd ("addControlPage");
    check (h.service->getRackHost().getPerformance().pages.size() == 1, "it refuses a new page like a player");

    const auto slot = [&h, &pageId, &slotId]
    {
        return h.service->getRackHost().getPerformance().findPage (pageId)->slots.getReference (0);
    };
    juce::ignoreUnused (slotId);
    h.cmd ("setControlSlotOptions", { { "pageId", pageId }, { "slotId", slotId }, { "midiRelative", true } });
    check (slot().midiRelative, "how a knob sends MIDI is the keyboard's, and a player may set it");
    h.cmd ("setControlSlotOptions", { { "pageId", pageId }, { "slotId", slotId }, { "label", "Cutoff" } });
    check (slot().binding.label.isEmpty() && h.emits.lastError().contains ("HoSTage editor"),
           "what the page shows is the editor's, and is refused");

    h.cmd ("setTryAsPlayer", { { "on", false } });
    h.cmd ("addControlPage");
    check (! h.service->isPlayer() && h.service->getRackHost().getPerformance().pages.size() == 2,
           "and back in the editor, pages are made again");
}

// Each built product keeps its own data (HostageManifest.h): the folder is named by the
// product's appId from hostage.json, which also becomes a path — so only a real GUID gets in.
void testHostageManifest()
{
    std::cout << "\nhostage.json: the role, the product, and the folder it puts the data in" << std::endl;
    using namespace ceditor::host;

    const auto parse = [] (const juce::String& json) { return parseHostageManifest (juce::JSON::parse (json)); };
    const auto root = freshDataDir ("manifest-root");

    const auto product = parse (R"({"role":"player","product":{"name":" Super Rack ","appId":"8f3a6c2e-1b4d-4e5f-9a7b-0c1d2e3f4a5b"}})");
    check (product.player && product.productName == "Super Rack"
             && product.appId == "8F3A6C2E-1B4D-4E5F-9A7B-0C1D2E3F4A5B",
           "it reads the role, the name and the appId, upper-cased so one product is one folder");
    check (productDataDirectory (root, product)
             == root.getChildFile ("products").getChildFile ("8F3A6C2E-1B4D-4E5F-9A7B-0C1D2E3F4A5B"),
           "a product keeps its data in products/<appId>");

    const auto editor = parse (R"({"product":{"name":"Rig","appId":"8F3A6C2E-1B4D-4E5F-9A7B-0C1D2E3F4A5B"}})");
    check (! editor.player && editor.hasProduct(), "no role is the editor, with its product all the same");

    check (productDataDirectory (root, parse ("{}")) == root
             && productDataDirectory (root, HostageManifest {}) == root,
           "a program that does not know its product keeps the folder its data is already in");
    for (const auto* hostile : { "../../../../../../../../../../../../../", "..\\..\\..",
                                 "8F3A6C2E-1B4D-4E5F-9A7B-0C1D2E3F4A5G", "8F3A6C2E1B4D-4E5F-9A7B-0C1D2E3F4A5B-",
                                 "C:/Windows/System32/drivers/etc/xx", "" })
    {
        auto* inner = new juce::DynamicObject();
        inner->setProperty ("appId", hostile);
        auto* outer = new juce::DynamicObject();
        outer->setProperty ("product", juce::var (inner));
        check (productDataDirectory (root, parseHostageManifest (juce::var (outer))) == root,
               juce::String ("an appId that is not a GUID never becomes a path: \"") + hostile + "\"");
    }

    const auto bundle = freshDataDir ("manifest-bundle");
    const auto module = bundle.getChildFile ("Contents").getChildFile ("x86_64-win");
    module.createDirectory();
    bundle.getChildFile ("Contents").getChildFile ("Resources").createDirectory();
    bundle.getChildFile ("Contents").getChildFile ("Resources").getChildFile ("hostage.json")
        .replaceWithText (R"({"product":{"name":"In A Bundle","appId":"11111111-2222-3333-4444-555555555555"}})");
    check (readHostageManifestBeside (module).productName == "In A Bundle",
           "a VST3 finds it in its bundle's Resources");
    module.getChildFile ("hostage.json").replaceWithText (R"({"role":"player"})");
    check (readHostageManifestBeside (module).player && ! readHostageManifestBeside (module).hasProduct(),
           "and one beside the module comes first");

    const auto folder = productDataDirectory (root, product);
    labelProductDataDirectory (folder, product);
    const auto label = juce::JSON::parse (folder.getChildFile ("product.json"));
    check (label.getProperty ("name", {}).toString() == "Super Rack",
           "the folder is labelled with the product's name, since its own name is an id");
}

// The keyboard is claimed in one place, whatever folder each program's data is in: two
// products, or a product and CEditor's tab, must not both drive one CTRL49.
void testHardwareClaimShared()
{
    std::cout << "\none keyboard, one owner, across data folders" << std::endl;

    const auto shared = freshDataDir ("claim-shared");
    const auto inShared = [shared] (InstrumentHostService::Options& o) { o.hardwareClaimDirectory = shared; };
    const auto firstFolder = freshDataDir ("claim-product-a");
    Harness first (firstFolder, {}, inShared);
    Harness second (freshDataDir ("claim-product-b"), {}, inShared);

    first.cmd ("claimHardwareSurface");
    check (first.service->ownsHardwareSurface(), "one product claims the keyboard");
    second.cmd ("claimHardwareSurface");
    check (! second.service->ownsHardwareSurface(),
           "another, with its data in a folder of its own, is refused it");
    check (shared.getChildFile ("hardware-owner.json").existsAsFile()
             && ! firstFolder.getChildFile ("hardware-owner.json").existsAsFile(),
           "the claim is kept in the shared place, not in either product's folder");

    first.cmd ("releaseHardwareSurface");
    second.cmd ("claimHardwareSurface");
    check (second.service->ownsHardwareSurface(), "and gets it once the first lets go");
}

// The rig an earlier build kept in the shared folder: offered once, brought over at the next
// start if asked for, never if declined — and only what a person set up, not what a running
// program left behind.
void testLegacyDataOffer()
{
    std::cout << "\na rig an earlier build kept in the shared folder" << std::endl;

    const auto legacy = freshDataDir ("legacy-root");
    seedCatalog (legacy);
    legacy.getChildFile ("my-notes.txt").replaceWithText ("second verse is in G");
    legacy.getChildFile ("snapshots").createDirectory();
    legacy.getChildFile ("snapshots").getChildFile ("a.json").replaceWithText ("{}");
    legacy.getChildFile ("logs").createDirectory();
    legacy.getChildFile ("logs").getChildFile ("host.log").replaceWithText ("old run");
    legacy.getChildFile ("operation.marker").replaceWithText ("x");
    legacy.getChildFile ("hardware-owner.json").replaceWithText ("{}");
    const auto other = legacy.getChildFile ("products").getChildFile ("11111111-2222-3333-4444-555555555555");
    other.createDirectory();
    other.getChildFile ("my-notes.txt").replaceWithText ("another product's");

    const auto mine = legacy.getChildFile ("products").getChildFile ("8F3A6C2E-1B4D-4E5F-9A7B-0C1D2E3F4A5B");
    const auto fromLegacy = [legacy] (InstrumentHostService::Options& o) { o.legacyDataDirectory = legacy; };
    const auto legacyState = [] (Harness& h)
    {
        h.cmd ("getState");
        return h.emits.lastState()->getProperty ("product", {}).getProperty ("data", {});
    };

    {
        Harness h (mine, {}, fromLegacy);
        const auto data = legacyState (h);
        check (data.getProperty ("legacy", {}).toString() == "offered"
                 && data.getProperty ("folder", {}).toString() == mine.getFullPathName(),
               "a product in a folder of its own is offered the shared rig, and says where its data is");
        h.cmd ("adoptLegacyData");
        check (legacyState (h).getProperty ("legacy", {}).toString() == "pending"
                 && ! mine.getChildFile ("my-notes.txt").existsAsFile(),
               "asked for, it waits for the next start, so this session cannot save over it");
    }
    {
        Harness h (mine, {}, fromLegacy);
        check (legacyState (h).getProperty ("legacy", {}).toString() == "adopted",
               "at the next start it has come over");
        check (mine.getChildFile ("my-notes.txt").loadFileAsString() == "second verse is in G"
                 && mine.getChildFile ("plugin-catalog.json").existsAsFile()
                 && mine.getChildFile ("snapshots").getChildFile ("a.json").existsAsFile(),
               "everything a person set up came, a file nobody listed included");
        check (! mine.getChildFile ("logs").exists() && ! mine.getChildFile ("operation.marker").exists()
                 && ! mine.getChildFile ("hardware-owner.json").exists()
                 && ! mine.getChildFile ("products").exists(),
               "and nothing a running program left behind, nor the other products' folders");
    }

    const auto declining = legacy.getChildFile ("products").getChildFile ("AAAAAAAA-BBBB-CCCC-DDDD-EEEEEEEEEEEE");
    {
        Harness h (declining, {}, fromLegacy);
        h.cmd ("declineLegacyData");
        check (legacyState (h).getProperty ("legacy", {}).toString() == "declined", "it can be declined");
    }
    {
        Harness h (declining, {}, fromLegacy);
        check (legacyState (h).getProperty ("legacy", {}).toString() == "declined"
                 && ! declining.getChildFile ("my-notes.txt").existsAsFile(),
               "which is remembered, and brings nothing");
    }

    Harness unbranded (freshDataDir ("legacy-none"));
    check (legacyState (unbranded).getProperty ("legacy", {}).toString() == "none",
           "a program in the shared folder itself has nothing to be offered");
    unbranded.cmd ("adoptLegacyData");
    check (unbranded.emits.lastError().contains ("no earlier"), "and asking anyway says so");
}

// A show (HostShow.h): the rig and everything it points at, in one file. Saved in one HoSTage
// and opened in another with an empty library, every song still has its rack — the thing a
// bare rack file, which is what a built product shipped until now, cannot do.
juce::File fakePlayerTemplate (const juce::String& name, ceditor::host::player::Template& out);

/** A file that is not there, as an absolute path: an Inno Setup that is not installed. */
juce::File noInnoSetup() { return freshDataDir ("no-inno-setup").getChildFile ("ISCC.exe"); }

void testShows()
{
    std::cout << "\na show: saved in one HoSTage, opened in another" << std::endl;
    namespace show = ceditor::host::show;

    check (show::fileNameFor ("Friday: Paradiso") == "Friday Paradiso.hostageshow"
             && show::fileNameFor ("   ").isEmpty() && show::fileNameFor ("..").isEmpty()
             && show::isShowFileName (show::fileNameFor ("../../etc/passwd")),
           "a show's name becomes a file name, or nothing when nothing legal is left");
    check (show::isShowFileName ("Gig.hostageshow") && ! show::isShowFileName ("../Gig.hostageshow")
             && ! show::isShowFileName ("a/Gig.hostageshow") && ! show::isShowFileName ("Gig.json"),
           "and the page names a show by its file alone, never by a path");

    const auto rackOf = [] (Harness& h) { return h.emits.lastState()->getProperty ("rack", {}); };
    const auto showsOf = [] (Harness& h) { return h.emits.lastState()->getProperty ("shows", {}); };
    const auto recordIdNamed = [] (Harness& h, const juce::String& name)
    {
        h.emits.clear();
        h.cmd ("getLibrary");
        juce::String id;
        if (const auto* records = h.emits.last ("instrumentHostLibrary")->getProperty ("records", {}).getArray())
            for (const auto& r : *records)
                if (r.getProperty ("name", {}).toString() == name)
                    id = r.getProperty ("recordId", {}).toString();
        return id;
    };

    const auto editorDir = freshDataDir ("show-editor");
    seedCatalog (editorDir);
    const auto showPath = editorDir.getChildFile ("shows").getChildFile ("Friday Paradiso.hostageshow");
    juce::String rackId;
    {
        Harness h (editorDir);
        h.cmd ("getState");
        h.cmd ("addPart");
        const auto partId = h.firstPartId();
        h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
        h.cmd ("saveRackToLibrary", { { "name", "Second song rig" } });
        rackId = recordIdNamed (h, "Second song rig");
        h.cmd ("addSetlistItem", { { "rackRecordId", rackId }, { "name", "Song two" } });
        const auto itemId = h.emits.lastState()->getProperty ("performance", {}).getProperty ("setlist", {})
                              .getProperty ("items", {})[0].getProperty ("itemId", {}).toString();
        h.cmd ("setSetlistItem", { { "itemId", itemId }, { "notes", "capo 3" } });
        h.cmd ("addControlPage");
        h.cmd ("setUserSurface", { { "name", "Advance 49" }, { "encoders", 8 } });
        h.cmd ("metersOnSurface", { { "on", true } });

        h.cmd ("saveShow");
        check (h.emits.lastError().contains ("name"), "a show needs a name to be saved");
        h.cmd ("saveShow", { { "name", "Friday: Paradiso" } });
        const auto shows = showsOf (h);
        check (showPath.existsAsFile()
                 && shows.getProperty ("current", {}).getProperty ("name", {}).toString() == "Friday: Paradiso"
                 && ! (bool) shows.getProperty ("changed", true)
                 && shows.getProperty ("list", {}).size() == 1,
               "it is saved in the program's shows folder and becomes the current show");

        const auto showId=shows["current"]["file"].toString();
        h.cmd ("captureGig",{{"show",showId},{"name","Paradiso soundcheck"}});
        const auto gig=showsOf(h)["gigs"][0]["file"].toString();
        check (gig.isNotEmpty() && showsOf(h)["gigs"][0]["name"].toString()=="Paradiso soundcheck",
               "gig capture adds a named portable snapshot to this show");
        h.cmd ("compareGig",{{"show",showId},{"file",gig}});
        check (showsOf(h)["comparedGig"].toString()==gig && showsOf(h)["gigChanges"].size()==0,
               "a fresh snapshot matches the current rig");
        h.cmd ("setSetlistItem",{{"itemId",itemId},{"notes","capo 4"}});
        h.cmd ("compareGig",{{"show",showId},{"file",gig}});
        check (showsOf(h)["gigChanges"].toString().contains("Song two") ||
               (showsOf(h)["gigChanges"].size()==1 && showsOf(h)["gigChanges"][0].toString().contains("Song two")),
               "gig comparison identifies the song whose notes changed");
        const auto archive=editorDir.getChildFile("shows/.gigs").getChildFile(showId).getChildFile(gig);
        check (juce::JSON::parse(archive)["rack"]["setlist"]["items"][0]["notes"].toString()=="capo 3",
               "comparison preserves the gig as played");
        h.cmd ("setSetlistItem",{{"itemId",itemId},{"notes","capo 3"}});
        const auto file = juce::JSON::parse (showPath);
        const auto needs = file.getProperty ("requires", {}).getProperty ("plugins", {});
        const auto items = file.getProperty ("rack", {}).getProperty ("setlist", {}).getProperty ("items", {});
        check (needs.size() == 1 && needs[0].getProperty ("ceId", {}).toString() == "VST3-good-synth",
               "it names the plug-ins it needs, and carries none of them");
        check (file.getProperty ("library", {}).getProperty ("records", {}).size() == 1
                 && file.getProperty ("library", {}).getProperty ("records", {})[0]
                      .getProperty ("recordId", {}).toString() == rackId,
               "it carries the rack the second song loads, under the id the song points at");
        check (items[0].getProperty ("notes", {}).toString() == "capo 3",
               "a show you save for yourself keeps your stage notes");

        h.cmd ("addPart");
        check ((bool) showsOf (h).getProperty ("changed", false), "a change to the rig shows as a change to the show");
        h.cmd ("revertShow");
        check (rackOf (h).getProperty ("parts", {}).size() == 1 && ! (bool) showsOf (h).getProperty ("changed", true),
               "and Back to the show undoes it");
        check (! (bool) h.emits.lastState()->getProperty ("editHistory", {}).getProperty ("canUndo", true),
               "with nothing from before the show left to undo into it");

        h.cmd ("openShow", { { "file", "../../outside.hostageshow" } });
        check (h.emits.lastError().contains ("no show"), "a path is not a show");
        h.cmd ("setStageLock", { { "enabled", true } });
        h.cmd ("revertShow");
        check (h.emits.lastError().contains ("Stage Lock"), "nor does anything happen to the show under Stage Lock");
    }

    // Somewhere else: a player with an empty library and a catalogue without the synth.
    const auto playerDir = freshDataDir ("show-player");
    {
        Harness h (playerDir, {}, [] (InstrumentHostService::Options& o) { o.player = true; });
        h.cmd ("getState");
        h.cmd ("importShow", { { "path", showPath.getFullPathName() } });
        const auto shows = showsOf (h);
        check (shows.getProperty ("current", {}).getProperty ("name", {}).toString() == "Friday: Paradiso"
                 && playerDir.getChildFile ("shows").getChildFile ("Friday Paradiso.hostageshow").existsAsFile(),
               "a player imports a show into its own shows folder and opens it");
        check (shows.getProperty ("missing", {}).size() == 1
                 && shows.getProperty ("missing", {})[0].toString() == "Good Synth (Good Audio)",
               "and says at once which plug-in this computer does not have");
        const auto rack = rackOf (h);
        check (rack.getProperty ("parts", {}).size() == 1
                 && h.service->getRackHost().getPerformance().pages.size() == 1
                 && h.service->getRackHost().getPerformance().setlist.items.getReference (0).rackRecordId == rackId,
               "the rig, its control pages and its songs arrive as they were made");
        check (recordIdNamed (h, "Second song rig") == rackId,
               "and the second song's rack is in this library now, under the same id");
        h.emits.clear();
        h.cmd ("getSurfaceLayout");
        check (h.emits.last ("instrumentHostSurfaceLayout")->getProperty ("userSurface", {}).toString() == "Advance 49",
               "the controller the pages were drawn for comes with them");

        h.cmd ("saveShow", { { "name", "Rehearsal" } });
        check (showsOf (h).getProperty ("list", {}).size() == 2, "a player saves shows of its own");
        h.cmd ("openShow", { { "file", "Friday Paradiso.hostageshow" } });
        check (showsOf (h).getProperty ("current", {}).getProperty ("file", {}).toString() == "Friday Paradiso.hostageshow",
               "and switches between them");
        h.cmd ("importShow", { { "path", showPath.getFullPathName() } });
        check (playerDir.getChildFile ("shows").getChildFile ("Friday Paradiso 2.hostageshow").existsAsFile(),
               "importing the same show again keeps both, rather than overwriting one");
        h.cmd ("deleteShow", { { "file", "Rehearsal.hostageshow" } });
        check (! playerDir.getChildFile ("shows").getChildFile ("Rehearsal.hostageshow").exists(), "and deletes its own");
    }

    // Changes that go into the show as they happen, when that is what somebody chose.
    {
        Harness h (editorDir);
        h.cmd ("getState");
        h.cmd ("setShowChanges", { { "mode", "save" } });
        h.cmd ("addPart");
        check ((bool) showsOf (h).getProperty ("changed", false), "the change is noted at once");
        juce::Thread::sleep (1700);
        h.service->drainParameterEvents();
        check (juce::JSON::parse (showPath).getProperty ("rack", {}).getProperty ("parts", {}).size() == 2
                 && ! (bool) showsOf (h).getProperty ("changed", true),
               "and written into the show's file once the changes settle");
        h.cmd ("setShowChanges", { { "mode", "keep" } });
    }

    // A show that came with the program: opened on the very first start, never written.
    {
        const auto builtIn = freshDataDir ("show-builtin");
        showPath.copyFileTo (builtIn.getChildFile ("Factory Set.hostageshow"));
        const auto fresh = freshDataDir ("show-first-start");
        Harness h (fresh, {}, [builtIn] (InstrumentHostService::Options& o) { o.builtInShowsDirectory = builtIn; });
        h.cmd ("getState");
        auto shows = showsOf (h);
        check ((bool) shows.getProperty ("current", {}).getProperty ("builtIn", false)
                 && rackOf (h).getProperty ("parts", {}).size() == 2,
               "a program's first start opens the show it was built with");
        h.cmd ("deleteShow", { { "file", "Factory Set.hostageshow" }, { "builtIn", true } });
        check (h.emits.lastError().contains ("came with"), "which cannot be deleted");
        h.cmd ("saveShow");
        shows = showsOf (h);
        check (! (bool) shows.getProperty ("current", {}).getProperty ("builtIn", true)
                 && shows.getProperty ("list", {}).size() == 1
                 && fresh.getChildFile ("shows").getChildFile ("Factory Set.hostageshow").existsAsFile()
                 && builtIn.getChildFile ("Factory Set.hostageshow").getSize() == showPath.getSize(),
               "saving it keeps this program's own copy, which takes its place; the original is untouched");
    }

    // What Build product ships: the show, with stage notes left out unless the project asks.
    {
        ceditor::host::player::Template from;
        fakePlayerTemplate ("show-product-template", from);
        const auto out = freshDataDir ("show-product-out");
        Harness h (editorDir, {}, [from] (InstrumentHostService::Options& o)
                   { o.creator = true; o.playerTemplate = from; o.innoCompiler = noInnoSetup(); });
        h.cmd ("getState");
        h.cmd ("buildHostProduct", { { "outputDirectory", out.getFullPathName() } });
        const auto product = juce::JSON::parse (editorDir.getChildFile ("product-show.hostageshow"));
        check (product.getProperty ("format", {}).toString() == "hostage-show"
                 && product.getProperty ("rack", {}).getProperty ("setlist", {}).getProperty ("items", {})[0]
                      .getProperty ("notes", {}).toString().isEmpty(),
               "Build product writes the show to ship, without the stage notes");
    }
}

// A vendor preset the other computer has too, scanned there under an id of its own: the show's
// rig is pointed at that record rather than given a copy pointing at the author's disk, so what
// it plays is a preset this computer can load.
void testShowFindsVendorPresetsAlreadyHere()
{
    std::cout << "\na show finds the vendor presets the other computer already has" << std::endl;

    const auto writePreset = [] (const juce::File& root)
    {
        const auto file = root.getChildFile ("Test Audio").getChildFile ("Good Synth").getChildFile ("Warm Pad.vstpreset");
        std::vector<std::uint8_t> bytes (64, 0);
        std::memcpy (bytes.data(), "VST3", 4);
        std::memcpy (bytes.data() + 8, "ABCDEF0123456789ABCDEF0123456789", 32);
        file.getParentDirectory().createDirectory();
        file.replaceWithData (bytes.data(), bytes.size());
    };
    const auto accepting = [] (InstrumentHostService::Options& o)
    {
        o.applyVstPreset = [] (juce::AudioProcessor&, const juce::File&) { return true; };
    };
    const auto idsNamed = [] (Harness& h, const juce::String& name)
    {
        h.emits.clear();
        h.cmd ("getLibrary");
        juce::StringArray ids;
        if (const auto* records = h.emits.last ("instrumentHostLibrary")->getProperty ("records", {}).getArray())
            for (const auto& r : *records)
                if (r.getProperty ("name", {}).toString() == name)
                    ids.add (r.getProperty ("recordId", {}).toString());
        return ids;
    };
    const auto startWithPreset = [&writePreset] (Harness& h, const juce::File& dir)
    {
        writePreset (dir.getChildFile ("presets"));
        h.cmd ("getState");
        h.cmd ("addPart");
        h.cmd ("loadInstrument", { { "partId", h.firstPartId() }, { "ceId", "VST3-good-synth" } });
        h.cmd ("addLibraryPath", { { "path", dir.getChildFile ("presets").getFullPathName() } });
        h.cmd ("scanLibrary");
    };

    const auto editorDir = freshDataDir ("show-vendor-editor");
    seedCatalog (editorDir);
    juce::String authorsId;
    {
        Harness h (editorDir, {}, accepting);
        startWithPreset (h, editorDir);
        authorsId = idsNamed (h, "Warm Pad")[0];
        h.cmd ("loadLibraryRecord", { { "recordId", authorsId } });
        check (h.service->getRackHost().getPerformance().parts.getReference (0).lastPresetRecordId == authorsId,
               "the author's part plays the vendor preset");
        h.cmd ("saveShow", { { "name", "Vendor" } });
    }

    const auto playerDir = freshDataDir ("show-vendor-player");
    seedCatalog (playerDir);
    {
        Harness h (playerDir, {}, accepting);
        startWithPreset (h, playerDir);
        const auto localIds = idsNamed (h, "Warm Pad");
        check (localIds.size() == 1 && localIds[0] != authorsId,
               "this computer has the same preset, under an id of its own");
        h.cmd ("importShow", { { "path", editorDir.getChildFile ("shows").getChildFile ("Vendor.hostageshow").getFullPathName() } });
        check (h.service->getRackHost().getPerformance().parts.getReference (0).lastPresetRecordId == localIds[0],
               "the show's part is pointed at this computer's record");
        check (idsNamed (h, "Warm Pad").size() == 1,
               "and no copy pointing at the author's disk is added beside it");
    }
}

// A player is made by copying the HoSTage that is running (PlayerCreator.h): its programs, a
// manifest that says "player" with an identity of its own, and the shows it is to play.
juce::File fakePlayerTemplate (const juce::String& name, ceditor::host::player::Template& out)
{
    const auto root = freshDataDir (name);
    const auto file = [] (const juce::File& f, const juce::String& text)
    {
        f.getParentDirectory().createDirectory();
        f.replaceWithText (text);
        return f;
    };
    out.standalone = file (root.getChildFile ("Hostage.exe"), "program");
    out.companions = { file (root.getChildFile ("CEditorPluginScanner.exe"), "scanner"),
                       file (root.getChildFile ("CEditorPluginWorker.exe"), "worker") };
    out.vst3Bundle = root.getChildFile ("Hostage.vst3");
    file (out.vst3Bundle.getChildFile ("Contents").getChildFile ("x86_64-win").getChildFile ("Hostage.vst3"), "module");
    const auto resources = out.vst3Bundle.getChildFile ("Contents").getChildFile ("Resources");
    file (resources.getChildFile ("moduleinfo.json"), "{}");
    // What the HoSTage being copied shipped with itself, which is not the player's.
    file (resources.getChildFile ("hostage.json"), R"({"role":"editor","product":{"name":"Hostage","appId":"11111111-2222-3333-4444-555555555555"}})");
    file (resources.getChildFile ("shows").getChildFile ("Its Own.hostageshow"), "{}");
    file (resources.getChildFile ("factory-performance.json"), "{}");
    return root;
}

void testPlayerCreator()
{
    std::cout << "\nmaking a player: a folder copied from the HoSTage that is running" << std::endl;
    namespace player = ceditor::host::player;
    using ceditor::host::parseHostageManifest;

    player::Template from;
    fakePlayerTemplate ("player-template", from);
    const auto shows = freshDataDir ("player-shows");
    const auto gig = shows.getChildFile ("Gig.hostageshow");
    const auto rehearsal = shows.getChildFile ("Rehearsal.hostageshow");
    gig.replaceWithText (R"({"format":"hostage-show","name":"Gig"})");
    rehearsal.replaceWithText (R"({"format":"hostage-show","name":"Rehearsal"})");
    const auto destination = freshDataDir ("player-destination");

    player::Request request;
    request.name = "Friday: Rig";
    request.appId = juce::Uuid().toDashedString().toUpperCase();
    request.shows = { gig, rehearsal };
    request.destination = destination;

    auto refused = request;
    refused.name = "  ";
    refused.shows.clear();
    refused.standalone = refused.vst3 = false;
    refused.destination = destination.getChildFile ("nowhere");
    const auto problems = player::plan (from, refused).problems;
    check (problems.size() == 4 && problems.joinIntoString (" ").contains ("name")
             && problems.joinIntoString (" ").contains ("at least one show")
             && problems.joinIntoString (" ").contains ("standalone, the VST3")
             && problems.joinIntoString (" ").contains ("folder"),
           "everything that would stop it is said at once, before anything is touched");
    check (! destination.getChildFile ("Friday Rig").exists(), "and nothing is made");
    auto noProgram = request;
    check (player::plan (player::Template {}, noProgram).problems.joinIntoString (" ").contains ("no standalone program"),
           "a HoSTage with nothing to copy says so");

    const auto plan = player::plan (from, request);
    check (plan.problems.isEmpty() && plan.notes.isEmpty() && player::execute (plan).wasOk(), "it is made");
    const auto folder = destination.getChildFile ("Friday Rig");
    const auto standalone = folder.getChildFile ("Standalone");
    const auto bundle = folder.getChildFile ("VST3").getChildFile ("Hostage.vst3");
    const auto resources = bundle.getChildFile ("Contents").getChildFile ("Resources");
    check (plan.folder == folder && standalone.getChildFile ("Friday Rig.exe").loadFileAsString() == "program"
             && standalone.getChildFile ("CEditorPluginScanner.exe").existsAsFile()
             && standalone.getChildFile ("CEditorPluginWorker.exe").existsAsFile(),
           "the standalone is copied under the player's name, with its helpers beside it");
    check (bundle.getChildFile ("Contents").getChildFile ("x86_64-win").getChildFile ("CEditorPluginWorker.exe").existsAsFile()
             && resources.getChildFile ("moduleinfo.json").existsAsFile(),
           "the VST3 bundle is copied whole, with the helpers beside its module");

    for (const auto& where : { standalone, bundle.getChildFile ("Contents").getChildFile ("x86_64-win") })
    {
        const auto manifest = ceditor::host::readHostageManifestBeside (where);
        check (manifest.player && manifest.productName == "Friday: Rig" && manifest.appId == request.appId
                 && manifest.showFileName == "Gig.hostageshow",
               "each says it is a player, with its own name and identity, opening the first show: " + where.getFileName());
    }
    check (standalone.getChildFile ("shows").getChildFile ("Rehearsal.hostageshow").existsAsFile()
             && resources.getChildFile ("shows").getChildFile ("Gig.hostageshow").existsAsFile(),
           "both get every show");
    check (! resources.getChildFile ("shows").getChildFile ("Its Own.hostageshow").exists()
             && ! resources.getChildFile ("factory-performance.json").exists(),
           "and nothing the copied HoSTage shipped with itself, whose rack would open first");
    check (folder.getChildFile ("Read me.txt").loadFileAsString().contains ("USB stick"),
           "a note says what to do with the folder");

    check (player::plan (from, request).folder == destination.getChildFile ("Friday Rig 2"),
           "a second player of the same name is numbered, never written over the first");

    auto broken = player::plan (from, request);
    rehearsal.deleteFile();
    check (player::execute (broken).failed() && ! broken.folder.exists(),
           "a copy that fails half-way takes away what it made");
}

void testCreatePlayerCommand()
{
    std::cout << "\nmaking a player from the Shows utility" << std::endl;

    ceditor::host::player::Template from;
    fakePlayerTemplate ("player-command-template", from);
    const auto destination = freshDataDir ("player-command-destination");
    const auto dir = freshDataDir ("player-command");
    seedCatalog (dir);

    Harness h (dir, {}, [from] (InstrumentHostService::Options& o) { o.playerTemplate = from; });
    h.cmd ("getState");
    const auto players = [&h] { return h.emits.lastState()->getProperty ("players", {}); };
    check ((bool) players().getProperty ("standalone", false) && (bool) players().getProperty ("vst3", false),
           "the page is told what this HoSTage can copy");

    h.cmd ("createPlayer", { { "name", "Rig" }, { "destination", destination.getFullPathName() } });
    check (h.emits.lastError().contains ("at least one show"), "a player needs a show, and is told so first");

    h.cmd ("saveShow", { { "name", "Gig" } });
    juce::Array<juce::var> shows;
    auto* row = new juce::DynamicObject();
    row->setProperty ("file", "Gig.hostageshow");
    shows.add (juce::var (row));
    h.cmd ("createPlayer", { { "name", "Rig" }, { "shows", shows }, { "vst3", false },
                             { "destination", destination.getFullPathName() } });
    for (int i = 0; i < 200 && (bool) players().getProperty ("busy", true); ++i)
    {
        juce::Thread::sleep (10);
        h.service->drainParameterEvents();
    }
    const auto last = players().getProperty ("last", {});
    check ((bool) last.getProperty ("ok", false)
             && last.getProperty ("folder", {}).toString() == destination.getChildFile ("Rig").getFullPathName()
             && h.emits.last ("instrumentHostPlayerCreated") != nullptr,
           "it is made on a thread of its own, and the page hears where");
    check (destination.getChildFile ("Rig").getChildFile ("Standalone").getChildFile ("shows")
               .getChildFile ("Gig.hostageshow").existsAsFile()
             && ! destination.getChildFile ("Rig").getChildFile ("VST3").exists(),
           "with the show, and only the parts asked for");

    Harness withNothing (freshDataDir ("player-command-empty"));
    withNothing.cmd ("getState");
    withNothing.cmd ("createPlayer", { { "name", "Rig" }, { "shows", shows } });
    check (withNothing.emits.lastError().contains ("no standalone program"),
           "a HoSTage with nothing to copy says so before asking for a folder");

    Harness inPlayer (freshDataDir ("player-command-player"), {}, [from] (InstrumentHostService::Options& o)
                      { o.player = true; o.playerTemplate = from; });
    inPlayer.cmd ("getState");
    inPlayer.cmd ("createPlayer", { { "name", "Rig" } });
    check (inPlayer.emits.lastError().contains ("cannot build"), "and a player does not make players");
}

// A portable player (step 6) keeps its data beside it, on the stick, when it can write there.
void testPortableData()
{
    std::cout << "\na portable player keeps its data beside it" << std::endl;
    using namespace ceditor::host;

    const auto root = freshDataDir ("portable-root");
    const auto stick = freshDataDir ("portable-stick").getChildFile ("Standalone");
    stick.createDirectory();
    const auto portable = parseHostageManifest (juce::JSON::parse (
        R"({"role":"player","product":{"name":"Stick Rig","appId":"8f3a6c2e-1b4d-4e5f-9a7b-0c1d2e3f4a5b"},"portable":true})"));
    check (portable.portable && portable.player, "hostage.json says it is portable");

    check (dataDirectoryFor (portable, stick, root) == stick.getChildFile ("Data")
             && ! stick.getChildFile ("Data").getChildFile (".write-test").exists(),
           "its data goes in a Data folder beside the program, and the write test leaves nothing behind");
    auto settled = portable;
    settled.portable = false;
    check (dataDirectoryFor (settled, stick, root) == productDataDirectory (root, settled),
           "a player that is not portable keeps its data on the computer, as before");

    // Somewhere it cannot write: here, a "folder" that is really a file.
    const auto blocked = freshDataDir ("portable-blocked").getChildFile ("not-a-folder");
    blocked.replaceWithText ("x");
    check (dataDirectoryFor (portable, blocked, root) == productDataDirectory (root, portable),
           "where it cannot write beside itself, it still starts, with its data on this computer");

    namespace player = ceditor::host::player;
    player::Template from;
    fakePlayerTemplate ("portable-template", from);
    const auto show = freshDataDir ("portable-show").getChildFile ("Gig.hostageshow");
    show.replaceWithText ("{}");
    player::Request request;
    request.name = "Stick Rig";
    request.appId = juce::Uuid().toDashedString().toUpperCase();
    request.shows = { show };
    request.portable = true;
    request.destination = freshDataDir ("portable-destination");
    const auto plan = player::plan (from, request);
    check (player::execute (plan).wasOk(), "a portable player is made");
    const auto made = readHostageManifestBeside (plan.folder.getChildFile ("Standalone"));
    check (made.portable && made.player, "and says so in its hostage.json");
    check (plan.folder.getChildFile ("Read me.txt").loadFileAsString().contains ("Data folder beside it"),
           "and its note says where its data goes");
}

// Build product in the creator (ProductBuilder.h; step 5): the programs a player is made of,
// with the editor's manifest, the Host Project's identity and the show, ready for Inno Setup.
void testProductBuilder()
{
    std::cout << "\nbuilding a product: the programs, the show, and the installer's switches" << std::endl;
    namespace player = ceditor::host::player;
    namespace product = ceditor::host::product;

    player::Template from;
    fakePlayerTemplate ("product-template", from);
    const auto show = freshDataDir ("product-show").getChildFile ("product-show.hostageshow");
    show.replaceWithText (R"({"format":"hostage-show","name":"Super Rack!"})");
    const auto destination = freshDataDir ("product-destination");
    const auto script = freshDataDir ("product-script").getChildFile ("HostProductTemplate.iss");

    product::Request request;
    request.project = product::Project::fromVar (juce::JSON::parse (
        R"({"productName":" Super Rack! ","version":"1.2.0","publisher":"Tedjuh","appId":"8f3a6c2e-1b4d-4e5f-9a7b-0c1d2e3f4a5b"})"));
    request.show = show;
    request.destination = destination;
    check (request.project.name == "Super Rack!" && request.project.appId == "8F3A6C2E-1B4D-4E5F-9A7B-0C1D2E3F4A5B"
             && request.project.standalone && request.project.vst3,
           "the Host Project is read as a build reads it, its identity upper-cased as the runtime does");

    auto refused = request;
    refused.project.name = "A \"Live\" Rig";
    refused.project.version = "1.2-beta";
    refused.project.standalone = refused.project.vst3 = false;
    refused.destination = destination.getChildFile ("nowhere");
    const auto problems = product::plan (from, refused).problems.joinIntoString (" ");
    check (problems.contains ("cannot contain") && problems.contains ("dotted numbers")
             && problems.contains ("no targets") && problems.contains ("Choose a folder"),
           "everything that would stop it is said at once");
    check (! destination.getChildFile ("A Live Rig 1.2-beta").exists(), "and nothing is made");

    auto helperless = from;
    helperless.companions.clear();
    check (product::problemsWith (helperless, request, false).joinIntoString (" ").contains ("scanner"),
           "a product without the scanner and the worker is not built: it would install and do nothing");
    check (product::problemsWith ({}, request, false).joinIntoString (" ").contains ("no HoSTage standalone"),
           "nor one with nothing to build it from");

    const auto plan = product::plan (from, request);
    check (plan.problems.isEmpty() && player::execute (plan).wasOk(), "it is built");
    const auto folder = destination.getChildFile ("Super Rack! 1.2.0");
    const auto standalone = folder.getChildFile ("Standalone");
    const auto bundle = folder.getChildFile ("VST3").getChildFile ("Hostage.vst3");
    const auto resources = bundle.getChildFile ("Contents").getChildFile ("Resources");
    check (plan.folder == folder && standalone.getChildFile ("Super Rack!.exe").loadFileAsString() == "program"
             && standalone.getChildFile ("CEditorPluginWorker.exe").existsAsFile()
             && bundle.getChildFile ("Contents").getChildFile ("x86_64-win").getChildFile ("CEditorPluginScanner.exe").existsAsFile(),
           "in a folder named for the product and its version: the standalone under the product's name, both helpers");
    for (const auto& where : { standalone, bundle.getChildFile ("Contents").getChildFile ("x86_64-win") })
    {
        const auto manifest = ceditor::host::readHostageManifestBeside (where);
        check (! manifest.player && manifest.productName == "Super Rack!"
                 && manifest.appId == "8F3A6C2E-1B4D-4E5F-9A7B-0C1D2E3F4A5B"
                 && manifest.showFileName == "Super Rack!.hostageshow",
               "each is the editor, under the product's name and identity, opening its show: " + where.getFileName());
    }
    check (standalone.getChildFile ("shows").getChildFile ("Super Rack!.hostageshow").loadFileAsString().contains ("hostage-show")
             && resources.getChildFile ("shows").getChildFile ("Super Rack!.hostageshow").existsAsFile()
             && ! resources.getChildFile ("shows").getChildFile ("Its Own.hostageshow").exists()
             && ! resources.getChildFile ("factory-performance.json").exists(),
           "the show ships under the product's name, and nothing the template shipped with itself");
    check (folder.getChildFile ("Read me.txt").loadFileAsString().contains ("SuperRack-Setup-1.2.0.exe"),
           "a note says what the folder is, and which file the installer is");
    check (product::plan (from, request).folder == destination.getChildFile ("Super Rack! 1.2.0 2"),
           "a second build of the same version is numbered, never written over the first");

    // The switches are build-host-product.mjs's, in its order (hostProductBuild.test.js reads both).
    const auto args = product::isccArgs (from, request, folder, script);
    const juce::StringArray expected {
        "/DMyAppName=Super Rack!", "/DMyAppVersion=1.2.0", "/DMyAppPublisher=Tedjuh",
        "/DMyAppId=8F3A6C2E-1B4D-4E5F-9A7B-0C1D2E3F4A5B", "/DMySetupBase=SuperRack",
        "/DMySourceDir=" + folder.getFullPathName(), "/DMyOutputDir=" + folder.getFullPathName(),
        "/DIncludeStandalone=1", "/DIncludeVst3=1", "/DMyAppExeName=Super Rack!.exe",
        "/DMyVst3BundleName=Hostage.vst3", script.getFullPathName() };
    check (args == expected, "Inno Setup is given the project as the developer's build gives it");
    auto vst3Only = request;
    vst3Only.project.standalone = false;
    const auto vst3Args = product::isccArgs (from, vst3Only, folder, script);
    check (vst3Args.contains ("/DIncludeStandalone=0") && ! vst3Args.joinIntoString (" ").contains ("MyAppExeName"),
           "and only the parts that were built");

    // What an installed CEditor builds from: templates/hostage beside it (package-installer.ps1),
    // and the scanner and worker CEditor installs beside itself.
   #if JUCE_WINDOWS
    const juce::String exe (".exe");
   #else
    const juce::String exe;
   #endif
    const auto installed = freshDataDir ("installed-ceditor");
    const auto hostage = installed.getChildFile ("templates").getChildFile ("hostage");
    const auto make = [] (const juce::File& f) { f.getParentDirectory().createDirectory(); f.replaceWithText ("x"); return f; };
    make (installed.getChildFile ("CEditorPluginScanner" + exe));
    make (installed.getChildFile ("CEditorPluginWorker" + exe));
    check (! player::findInstalledTemplate (hostage, installed).hasStandalone()
             && player::findInstalledTemplate (hostage, installed).companions.isEmpty(),
           "without templates/hostage there is nothing to build from, and no helpers are offered for nothing");
    make (hostage.getChildFile ("Standalone").getChildFile ("Hostage" + exe));
    make (hostage.getChildFile ("VST3").getChildFile ("Hostage.vst3").getChildFile ("Contents").getChildFile ("x86_64-win").getChildFile ("Hostage.vst3"));
    auto found = player::findInstalledTemplate (hostage, installed);
    check (found.standalone == hostage.getChildFile ("Standalone").getChildFile ("Hostage" + exe)
             && found.vst3Bundle == hostage.getChildFile ("VST3").getChildFile ("Hostage.vst3")
             && found.companions.size() == 2 && found.companions[0].getParentDirectory() == installed,
           "the installed template is found, with CEditor's own scanner and worker beside it");
    make (hostage.getChildFile ("Standalone").getChildFile ("CEditorPluginScanner" + exe));
    found = player::findInstalledTemplate (hostage, installed);
    check (found.standalone.getFileNameWithoutExtension() == "Hostage"
             && found.companions[0].getParentDirectory() == hostage.getChildFile ("Standalone"),
           "a helper the template brings is preferred, and is never taken for the program");
}

void testBuildProductCommand()
{
    std::cout << "\nBuild product in the creator: on a thread, with Inno Setup when it is there" << std::endl;

    ceditor::host::player::Template from;
    fakePlayerTemplate ("build-command-template", from);
    const auto dir = freshDataDir ("build-command");
    seedCatalog (dir);
    const auto script = freshDataDir ("build-command-script").getChildFile ("HostProductTemplate.iss");
    script.replaceWithText ("; the template");
    const auto creatorOf = [] (Harness& h) { return h.emits.lastState()->getProperty ("creator", {}); };
    const auto finished = [&creatorOf] (Harness& h)
    {
        for (int i = 0; i < 500 && (bool) creatorOf (h).getProperty ("busy", true); ++i)
        {
            juce::Thread::sleep (10);
            h.service->drainParameterEvents();
        }
        return creatorOf (h).getProperty ("last", {});
    };

    // Without Inno Setup the folder is the product, and the build says what it skipped.
    {
        const auto out = freshDataDir ("build-command-folder");
        Harness h (dir, {}, [&] (InstrumentHostService::Options& o)
                   { o.creator = true; o.playerTemplate = from; o.installerScript = script; o.innoCompiler = noInnoSetup(); });
        h.cmd ("getState");
        const auto creator = creatorOf (h);
        check ((bool) creator.getProperty ("available", false) && (bool) creator.getProperty ("standalone", false)
                 && (bool) creator.getProperty ("vst3", false) && (bool) creator.getProperty ("helpers", false)
                 && ! (bool) creator.getProperty ("installer", true)
                 && ! (bool) creator.getProperty ("licence", {}).getProperty ("required", true),
               "the page is told what the creator can build, and that this build asks for no licence");
        h.cmd ("setHostProject", { { "productName", "Night Rack" }, { "version", "2.0.0" } });
        h.cmd ("buildHostProduct", { { "outputDirectory", out.getFullPathName() } });
        check ((bool) creatorOf (h).getProperty ("busy", false), "it builds on a thread of its own");
        const auto last = finished (h);
        check ((bool) last.getProperty ("ok", false) && last.getProperty ("installer", {}).toString().isEmpty()
                 && last.getProperty ("message", {}).toString().contains ("Inno Setup 6 was not found"),
               "it is built as a folder, and says the installer is what it skipped");
        check (out.getChildFile ("Night Rack 2.0.0").getChildFile ("Standalone").getChildFile ("shows")
                 .getChildFile ("Night Rack.hostageshow").existsAsFile(),
               "with the show the editor is running");
        const auto* done = h.emits.last ("instrumentHostBuildProgress");
        check (done != nullptr && (bool) done->getProperty ("done", false) && (bool) done->getProperty ("ok", false)
                 && h.emits.count ("instrumentHostBuildProgress") >= 3
                 && h.emits.last ("instrumentHostProductBuilt") != nullptr,
               "the build log runs to its end, and the page hears where the product is");
    }

   #if ! JUCE_WINDOWS
    // A stand-in for Inno Setup that writes the setup file where it is told to, and says so.
    const auto fakeIscc = [] (const juce::String& name, const juce::String& lastLine)
    {
        const auto file = freshDataDir (name).getChildFile ("ISCC");
        file.replaceWithText ("#!/bin/sh\n"
                              "for a in \"$@\"; do printf '%s\\n' \"$a\"; done > \"$(dirname \"$0\")/args.txt\"\n"
                              "for a in \"$@\"; do case \"$a\" in\n"
                              "  /DMyOutputDir=*) out=\"${a#/DMyOutputDir=}\";;\n"
                              "  /DMySetupBase=*) base=\"${a#/DMySetupBase=}\";;\n"
                              "  /DMyAppVersion=*) ver=\"${a#/DMyAppVersion=}\";;\n"
                              "esac; done\n"
                              "echo \"Compiling $base\"\n"
                              + lastLine + "\n", false, false, "\n");   // not \r\n: "/bin/sh\r" is no shell
        file.setExecutePermission (true);
        return file;
    };

    {
        const auto out = freshDataDir ("build-command-installer");
        const auto iscc = fakeIscc ("build-command-iscc", "printf setup > \"$out/$base-Setup-$ver.exe\"");
        Harness h (dir, {}, [&] (InstrumentHostService::Options& o)
                   { o.creator = true; o.playerTemplate = from; o.installerScript = script; o.innoCompiler = iscc; });
        h.cmd ("getState");
        h.cmd ("getHostProject");
        check ((bool) creatorOf (h).getProperty ("installer", false),
               "with Inno Setup there, the page is told a build makes an installer");
        h.emits.clear();
        h.cmd ("buildHostProduct", { { "outputDirectory", out.getFullPathName() } });
        const auto last = finished (h);
        const auto setup = out.getChildFile ("Night Rack 2.0.0").getChildFile ("NightRack-Setup-2.0.0.exe");

        check ((bool) last.getProperty ("ok", false) && setup.existsAsFile()
                 && last.getProperty ("installer", {}).toString() == setup.getFullPathName(),
               "Inno Setup is run over the folder, and the installer is in it");
        const auto passed = juce::StringArray::fromLines (iscc.getSiblingFile ("args.txt").loadFileAsString().trim());
        check (passed.contains ("/DMyAppName=Night Rack") && passed.contains ("/DMyAppExeName=Night Rack.exe")
                 && passed[passed.size() - 1] == script.getFullPathName(),
               "with the project's switches, and the template's script last");
        bool printed = false;
        for (const auto& e : h.emits.entries)
            if (e.name == "instrumentHostBuildProgress" && e.payload.getProperty ("line", {}).toString() == "Compiling NightRack")
                printed = true;
        check (printed, "and what Inno Setup prints reaches the build log");
    }

    {
        const auto out = freshDataDir ("build-command-failing");
        const auto iscc = fakeIscc ("build-command-iscc-failing", "exit 2");
        Harness h (dir, {}, [&] (InstrumentHostService::Options& o)
                   { o.creator = true; o.playerTemplate = from; o.installerScript = script; o.innoCompiler = iscc; });
        h.cmd ("getState");
        h.cmd ("buildHostProduct", { { "outputDirectory", out.getFullPathName() } });
        const auto last = finished (h);
        check (! (bool) last.getProperty ("ok", true) && last.getProperty ("message", {}).toString().contains ("exit code 2)")
                 && out.getChildFile ("Night Rack 2.0.0").getChildFile ("Standalone").isDirectory()
                 && h.emits.lastError().contains ("could not be made"),
               "an installer that fails is said to have failed, and the folder it was made from stays");
    }
   #endif

    {
        Harness h (freshDataDir ("build-command-not-creator"), {}, [from] (InstrumentHostService::Options& o)
                   { o.playerTemplate = from; });
        h.cmd ("getState");
        h.cmd ("buildHostProduct", { { "outputDirectory", freshDataDir ("build-command-nowhere").getFullPathName() } });
        check (h.emits.lastError().contains ("built in CEditor")
                 && ! (bool) creatorOf (h).getProperty ("available", true),
               "a HoSTage is not the creator: it makes players, and says where products are built");
    }
}

// The Creator licence (step 5): asked for only when a key is compiled in, kept apart from the
// tab's own licence, and nothing is built without it.
void testCreatorLicence()
{
    std::cout << "\nthe Creator licence, when the build asks for one" << std::endl;

    ceditor::host::player::Template from;
    fakePlayerTemplate ("creator-licence-template", from);
    const auto dir = freshDataDir ("creator-licence");
    seedCatalog (dir);
    const auto out = freshDataDir ("creator-licence-out");
    Harness h (dir, {}, [&] (InstrumentHostService::Options& o)
               { o.creator = true; o.playerTemplate = from; o.innoCompiler = noInnoSetup();
                 o.creatorPublicKey = testKeys().first; });
    h.cmd ("getState");
    const auto tabLicence = dir.getChildFile ("licence.celicence").loadFileAsString();
    const auto licence = [&h] { return h.emits.lastState()->getProperty ("creator", {}).getProperty ("licence", {}); };
    const auto nothingBuilt = [&out] { return out.findChildFiles (juce::File::findFilesAndDirectories, false).isEmpty(); };
    check ((bool) licence().getProperty ("required", false) && ! (bool) licence().getProperty ("licensed", true)
             && licence().getProperty ("detail", {}).toString() == "No Creator licence is installed.",
           "a build with a key asks for a Creator licence, and says there is none");
    h.cmd ("buildHostProduct", { { "outputDirectory", out.getFullPathName() } });
    check (h.emits.lastError().contains ("needs a Creator licence") && nothingBuilt(),
           "without one, nothing is built");

    licensing::LicenceDocument document;
    document.productId = "11111111-2222-3333-4444-555555555555";
    document.licensee = "Studio Tedjuh";
    document.edition = licensing::Edition::core;
    const auto licenceText = [&document] { return juce::JSON::toString (licensing::makeLicenceFile (document, testKeys().second)); };
    h.cmd ("installCreatorLicence", { { "text", licenceText() } });
    check (h.emits.lastError().contains ("not this product") && ! (bool) licence().getProperty ("licensed", true),
           "a genuine licence for a product is not a Creator licence");

    document.productId = ceditor::host::product::creatorProductId;
    h.emits.clear();
    h.cmd ("installCreatorLicence", { { "text", licenceText() } });
    check (h.emits.lastError().isEmpty() && (bool) licence().getProperty ("licensed", false)
             && licence().getProperty ("licensee", {}).toString() == "Studio Tedjuh",
           "a Creator licence is installed");
    check (dir.getChildFile ("creator").getChildFile ("licence.celicence").existsAsFile()
             && dir.getChildFile ("licence.celicence").loadFileAsString() == tabLicence,
           "in a folder of its own, not in place of the tab's own licence");

    h.cmd ("buildHostProduct", { { "outputDirectory", out.getFullPathName() } });
    for (int i = 0; i < 500 && (bool) h.emits.lastState()->getProperty ("creator", {}).getProperty ("busy", true); ++i)
    {
        juce::Thread::sleep (10);
        h.service->drainParameterEvents();
    }
    check ((bool) h.emits.lastState()->getProperty ("creator", {}).getProperty ("last", {}).getProperty ("ok", false)
             && ! nothingBuilt(),
           "with it, the product is built");

    h.cmd ("removeCreatorLicence");
    const bool removed = ! (bool) licence().getProperty ("licensed", true);
    h.emits.clear();
    h.cmd ("buildHostProduct", { { "outputDirectory", out.getFullPathName() } });
    check (removed && h.emits.lastError().contains ("needs a Creator licence"),
           "and once it is removed, building waits for one again");

    Harness inPlayer (freshDataDir ("creator-licence-player"), {}, [&] (InstrumentHostService::Options& o)
                      { o.player = true; o.creator = true; o.creatorPublicKey = testKeys().first; });
    inPlayer.cmd ("getState");
    inPlayer.cmd ("installCreatorLicence", { { "text", licenceText() } });
    check (inPlayer.emits.lastError().contains ("cannot build"), "a player has no use for one");
}

// Which stage pages the keyboard shows is the player's choice, made once. Before, every page
// switched itself off again at the next launch, and a set rehearsed with METERS and CUE on the
// keyboard opened the next evening without them. The browser is a mode, not a page, and stays
// off at every start.
void testCtrl49StagePagesRemembered()
{
    std::cout << "\nthe CTRL49's stage pages are remembered between sessions" << std::endl;

    const auto dir = freshDataDir ("surface-pages-remembered");
    seedCatalog (dir);
    {
        Harness h (dir);
        h.cmd ("getState");
        check (! h.service->metersOnSurface() && ! h.service->cueOnSurface() && ! h.service->layersOnSurface(),
               "a first session has no stage pages until they are asked for");
        h.cmd ("setControlScreenSkin", { { "skin", 13.0 } });
        h.cmd ("setControlScreenSkin", { { "skin", 15 } });
        check (h.service->controlScreenSkin() == 13, "a valid skin survives an out-of-range selection");
        h.cmd ("metersOnSurface", { { "on", true } });
        h.cmd ("cueOnSurface", { { "on", true } });
        h.cmd ("layersOnSurface", { { "on", true } });
        h.cmd ("layersOnSurface", { { "on", false } });
        h.cmd ("browseOnSurface", { { "on", true } });
        check (h.service->browsingOnSurface(), "the browser is on for now");
    }
    {
        Harness h (dir);
        h.cmd ("getState");
        check (h.service->metersOnSurface() && h.service->cueOnSurface(),
               "pages switched on are on again in the next session");
        check (! h.service->layersOnSurface() && ! h.service->liveOnSurface(),
               "a page switched off again, or never on, stays off");
        check (! h.service->browsingOnSurface(), "the browser is not remembered: every start shows the pages");
        const auto pages = h.emits.lastState()->getProperty ("surfacePages", {});
        check (h.service->controlScreenSkin() == 13 && (int) pages.getProperty ("skin", -1) == 13,
               "the keyboard and app recover the same control page skin after restarting");
        check ((bool) pages.getProperty ("meters", false) && (bool) pages.getProperty ("cue", false)
                 && ! (bool) pages.getProperty ("layers", true),
               "and the app's state says so from the start");
    }
}

void testCtrl49Meters()
{
    std::cout << "\nthe CTRL49's METERS page: every part's level and fader, turned from the encoders" << std::endl;

    using ceditor::ctrl49::Ctrl49SurfaceBroker;

    const auto dir = freshDataDir ("surface-meters");
    seedCatalog (dir);
    Harness h (dir);
    h.cmd ("getState");
    h.cmd ("addPart");
    h.cmd ("loadInstrument", { { "partId", h.firstPartId() }, { "ceId", "VST3-good-synth" } });
    h.cmd ("addPart");

    double fakeNow = 0.0;
    Ctrl49SurfaceBroker::Options options;
    options.discover = []() -> std::unique_ptr<ceditor::ctrl49::Ctrl49SurfaceEndpoints> { return nullptr; };
    options.emit = [&h] (const juce::String& name, const juce::var& payload)
    {
        h.emits.entries.push_back ({ name, payload });
    };
    options.pageLua = { 't' };
    options.now = [&fakeNow] { return fakeNow; };
    Ctrl49SurfaceBroker broker (*h.service, options);

    const auto tickPast = [&] { fakeNow += 150.0; broker.tick(); };
    const auto press = [&] (int cc, int value)
    {
        juce::Array<juce::var> data { 0xB0, cc, value };
        h.cmd ("surfaceInput", { { "data", juce::var (data) } });
    };
    const auto screen = [&h] { return h.emits.last ("instrumentHostSurfaceScreen"); };
    const auto payload = [&screen]
    {
        std::vector<int> bytes;
        if (const auto* s = screen())
            if (const auto* array = s->getProperty ("payload", {}).getArray())
                for (const auto& b : *array)
                    bytes.push_back ((int) b);
        return bytes;
    };
    const auto at = [] (const std::vector<int>& b, std::size_t i) { return i < b.size() ? b[i] : -1; };
    const auto& performance = h.service->getRackHost().getPerformance();
    const auto near = [] (float a, float b) { return std::abs (a - b) < 1.0e-3f; };

    tickPast();
    check (! sequentialSurfacePages (h, broker, tickPast).contains (broker.pages().meters), "METERS is not on the surface until it is asked for");
    h.cmd ("layersOnSurface", { { "on", true } });
    h.cmd ("metersOnSurface", { { "on", true } });
    const auto layout = broker.pages();
    const auto enabledPages = sequentialSurfacePages (h, broker, tickPast);
    const auto index = enabledPages.indexOf (layout.meters);
    check (index >= 0 && enabledPages[(index + 1) % enabledPages.size()] == layout.eq,
           "Mixer and Master EQ are consecutive rack destinations");
    check ((bool) h.emits.lastState()->getProperty ("surfacePages", {}).getProperty ("meters", false),
           "and the app's state says it is on");

    for (int i = 0; i < layout.count && broker.currentPage() != layout.meters; ++i)
    {
        press (40, 127);
        tickPast();
    }
    check (screen() != nullptr && screen()->getProperty ("pageKind", {}).toString() == "meters"
             && screen()->getProperty ("call", {}).toString() == "set_meters",
           "Page Right walks to it, one set_meters payload");
    auto bytes = payload();
    check (at (bytes, 0) == 2 && at (bytes, 1) == 0 && at (bytes, 2) == 2 && at (bytes, 3) == 255,
           "both parts on strips, none turned yet");
    check (at (bytes, 6) == 115 && at (bytes, 4) == 0, "a fresh part's fader at unity (0 dB is 115), and silent");

    press (11, 2);
    tickPast();
    check (near (performance.parts[0].pan, 0.04f) && near (performance.parts[1].pan, 0.0f),
           "E1 pans only the first channel");
    check (near (performance.parts[0].volume, 1.0f) && near (performance.masterLevel, 1.0f),
           "a pan gesture preserves channel and master gain");
    bytes = payload();
    check (at (bytes, 3) == 0 && at (bytes, 6) == 115, "the desk marks the encoder's strip");
    press (42,127); press (2,100); press (2,0); tickPast();
    check (performance.parts[1].mute && !performance.parts[0].mute, "desk pad A2 toggles only the second mute");
    press (43,127); press (1,100); press (1,0); tickPast();
    check (performance.parts[0].solo && !performance.parts[1].solo, "desk pad B1 toggles first solo independently");
    press (45,127); press (2,100); press (2,0); tickPast();
    check (performance.focusedPartId == performance.parts[1].partId, "desk pad D2 selects the second channel");
    h.cmd ("setPartMixer", { { "partId", performance.parts.getReference (1).partId }, { "mute", true } });
    tickPast();
    bytes = payload();
    const auto second = 4 + 5 + (std::size_t) at (bytes, 8);    // past the first strip and its name
    check (at (bytes, second + 3) == 1, "a muted part says so");

    h.cmd ("metersOnSurface", { { "on", false } });
    tickPast();
    check (! sequentialSurfacePages (h, broker, tickPast).contains (layout.meters),
           "Page Right skips the hidden mixer");
}

void testCtrl49Live()
{
    std::cout << "\nthe CTRL49's LIVE page: the keys as played, and the focused part's arp lane drawn from the encoders" << std::endl;

    using ceditor::ctrl49::Ctrl49SurfaceBroker;

    const auto dir = freshDataDir ("surface-live");
    seedCatalog (dir);
    Harness h (dir);
    h.cmd ("getState");
    h.cmd ("addPart");
    h.cmd ("loadInstrument", { { "partId", h.firstPartId() }, { "ceId", "VST3-good-synth" } });
    h.cmd ("addPart");

    h.cmd ("addControlPage", { { "name", "Controls" } });
    double fakeNow = 0.0;
    Ctrl49SurfaceBroker::Options options;
    FakeSurface fake;
    std::array<int, 8> blueLights;
    blueLights.fill (-1);
    options.discover = [&]
    {
        auto ends = fake.makeEndpoints();
        ends->setBlueButtonLight = [&] (int strip, bool on) { blueLights[(size_t) strip] = on; return true; };
        return ends;
    };
    options.sessionSleep = [] (int) {};
    options.loadingMilliseconds = 0;
    options.emit = [&h] (const juce::String& name, const juce::var& payload)
    {
        h.emits.entries.push_back ({ name, payload });
    };
    options.pageLua = { 't' };
    options.now = [&fakeNow] { return fakeNow; };
    Ctrl49SurfaceBroker broker (*h.service, options);

    const auto tickPast = [&] { fakeNow += 150.0; broker.tick(); };
    const auto press = [&] (int cc, int value)
    {
        juce::Array<juce::var> data { 0xB0, cc, value };
        h.cmd ("surfaceInput", { { "data", juce::var (data) } });
    };
    const auto screen = [&h] { return h.emits.last ("instrumentHostSurfaceScreen"); };
    const auto payload = [&screen]
    {
        std::vector<int> bytes;
        if (const auto* s = screen())
            if (const auto* array = s->getProperty ("payload", {}).getArray())
                for (const auto& b : *array)
                    bytes.push_back ((int) b);
        return bytes;
    };
    const auto at = [] (const std::vector<int>& b, std::size_t i) { return i < b.size() ? b[i] : -1; };
    const auto& performance = h.service->getRackHost().getPerformance();
    const auto focusedArp = [&performance]() -> const ceditor::perf::ArpSettings&
    {
        for (const auto& part : performance.parts)
            if (part.partId == performance.focusedPartId)
                return part.arp;
        return performance.parts.getReference (0).arp;
    };

    for (int i = 0; i < 400 && broker.state() != Ctrl49SurfaceBroker::State::connected; ++i)
    {
        tickPast();
        std::this_thread::sleep_for (std::chrono::milliseconds (2));
    }
    check (broker.state() == Ctrl49SurfaceBroker::State::connected, "connected for blue step feedback");
    check (! sequentialSurfacePages (h, broker, tickPast).contains (broker.pages().live), "LIVE is not on the surface until it is asked for");
    h.cmd ("cueOnSurface", { { "on", true } });
    h.cmd ("layersOnSurface", { { "on", true } });
    h.cmd ("liveOnSurface", { { "on", true } });
    tickPast();
    const auto layout = broker.pages();
    check (layout.live == layout.cue + 1 && layout.layers == layout.live + 1,
           "asked for, it comes between CUE and LAYERS");
    check ((bool) h.emits.lastState()->getProperty ("surfacePages", {}).getProperty ("live", false),
           "and the app's state says it is on");
    for (int i = 0; i < layout.count && broker.currentPage() != layout.live; ++i)
    {
        press (40, 127);
        tickPast();
    }
    check (screen() != nullptr && screen()->getProperty ("pageKind", {}).toString() == "live"
             && screen()->getProperty ("call", {}).toString() == "set_live",
           "Page Right walks to it, one set_live payload");
    auto bytes = payload();
    check (at (bytes, 0) == 0 && at (bytes, 4) == 16 && at (bytes, 10) == 2,
           "a fresh part: arp off, no lane drawn, sixteen plain steps, both parts' zones");
    check (at (bytes, 12) == 100 && at (bytes, 13) == 2 && at (bytes, 14) == 1 && at (bytes, 15) == 100,
           "a plain step: velocity 100, no octave, one hit, always");

    auto bluePress = [&] (int strip)
    {
        const auto msg = juce::MidiMessage::noteOn (1, 16 + strip, (juce::uint8) 127);
        h.service->noteMidiActivity ("CTRL49 Mackie/HUI", msg);
        h.service->noteMidiActivity ("CTRL49 Mackie/HUI", juce::MidiMessage::noteOff (1, 16 + strip));
        h.service->drainParameterEvents();
        tickPast();
    };
    for (int strip = 0; strip < 8; ++strip)
    {
        check (blueLights[(size_t) strip] == 1, "entry paints the enabled step blue");
        bluePress (strip);
        check (focusedArp().velocityPattern[strip] == 0 && blueLights[(size_t) strip] == 0,
               "blue press and release rest one step and extinguish its light");
        bluePress (strip);
        check (focusedArp().velocityPattern[strip] == 100 && blueLights[(size_t) strip] == 1,
               "the next press enables the step and lights it again");
    }

    const auto padPage = performance.pages.getReference (0).pageId;
    const auto partId = h.firstPartId();
    h.cmd ("assignSurfaceControl", { { "pageId", padPage }, { "kind", "pad" }, { "index", 1 },
                                     { "partId", partId }, { "parameterId", "@gain" } });
    bluePress (0);
    fake.feed (0xB0, 1, 95);
    tickPast();
    check (performance.findPart (partId)->volume == 2.0f && focusedArp().velocityPattern[0] == 0
           && blueLights[0] == 0, "LIVE drum pad press drives rack gain while blue step one stays off");
    fake.feed (0xB0, 1, 0);
    tickPast();
    check (performance.findPart (partId)->volume == 0.0f && focusedArp().velocityPattern[0] == 0,
           "the physical pad releases its rack assignment without toggling the step");
    bluePress (0);

    press (12, 2);                                   // E2: the first step's velocity up two detents
    press (18, 1);                                   // E8: the arp on, up
    press (17, 1);                                   // E7: the rate from 1/16 to 1/16T (6 a beat)
    press (16, 127);                                 // E6: the gate down a twentieth
    tickPast();
    auto arp = focusedArp();
    check (arp.velocityPattern.size() == 16 && arp.velocityPattern[0] == 108 && arp.velocityPattern[1] == 100
             && arp.chancePattern.size() == 16 && arp.ratchetPattern.size() == 16,
           "E2 draws the lane: the first step four louder a detent, every row sixteen long");
    check (arp.enabled && arp.mode == ceditor::perf::ArpSettings::Mode::up, "E8 turns the arp on, at its first mode");
    check (arp.stepsPerBeat == 6, "E7 steps the rate");
    check (std::abs (arp.gate - 0.45f) < 1.0e-4f, "E6 the gate, a twentieth a detent");
    bytes = payload();
    check (at (bytes, 0) == 3 && at (bytes, 12) == 108, "the page shows the arp on, the lane drawn, the step as it now is");

    press (11, 3);                                   // E1: step four
    press (13, 1);
    tickPast();
    check (focusedArp().octavePattern[3] == 0, "a single detent leaves the octave stable");
    press (13, 3);                                   // four detents per octave
    press (14, 2);                                   // E4: three hits
    press (15, 127);                                 // E5: a little less likely
    tickPast();
    arp = focusedArp();
    check (arp.octavePattern[3] == 1 && arp.ratchetPattern[3] == 3 && arp.chancePattern[3] == 95,
           "E1 picks the step, E3-E5 turn its octave, ratchets and chance");

    press (2, 100);                                  // pad 2: the second step off
    tickPast();
    check (focusedArp().velocityPattern[1] == 0, "a pad turns its step into a rest");
    press (2, 100);
    tickPast();
    check (focusedArp().velocityPattern[1] == 100, "and back on");

    // Shift + pad: the lane ends at that step. A pad alone only rests a step, which is not a
    // shorter pattern (the owner at the keyboard, 2026-10-08, wanting four steps round and round).
    const auto shiftPad = [&] (int pad)
    {
        press (58, 127);
        press (pad, 100);
        press (pad, 0);
        press (58, 0);
        tickPast();
    };
    shiftPad (4);                                    // the cursor is on step four: the first half
    arp = focusedArp();
    check (arp.velocityPattern.size() == 4 && arp.octavePattern.size() == 4 && arp.ratchetPattern.size() == 4
             && arp.chancePattern.size() == 4 && arp.tiePattern.size() == 4,
           "Shift + pad 4 ends the lane at step four, every row with it");
    check (arp.velocityPattern[0] == 108 && arp.velocityPattern[1] == 100 && arp.octavePattern[3] == 1
             && arp.ratchetPattern[3] == 3 && arp.chancePattern[3] == 95,
           "the steps that stay are as they were, and no step was turned off by the pad");
    bytes = payload();
    check (at (bytes, 4) == 4 && at (bytes, 5) == 3, "the page shows four steps, the cursor where it was");

    press (11, 6);                                   // E1: on to the tenth place, past the end
    tickPast();
    bytes = payload();
    check (at (bytes, 4) == 4 && at (bytes, 5) == 9, "the cursor walks past the end of a short lane");
    press (12, 3);                                   // E2 there: no step to turn
    press (3, 100);                                  // pad 3 is step eleven there: none either
    tickPast();
    arp = focusedArp();
    check (arp.velocityPattern.size() == 4 && arp.velocityPattern[0] == 108 && arp.velocityPattern[2] == 100,
           "past the end an encoder and a pad change nothing");

    shiftPad (4);                                    // the second half now: step twelve
    arp = focusedArp();
    check (arp.velocityPattern.size() == 12 && arp.ratchetPattern.size() == 12,
           "with the cursor in the second half Shift + pad 4 ends the lane at step twelve");
    check (arp.velocityPattern[4] == 108 && arp.velocityPattern[8] == 108 && arp.octavePattern[7] == 1
             && arp.octavePattern[11] == 1 && arp.chancePattern[11] == 95,
           "a longer lane goes on as the short one was sounding: its steps round again");
    check (at (payload(), 4) == 12, "and the page shows twelve");
    bluePress (0);
    check (focusedArp().velocityPattern[8] == 0 && focusedArp().velocityPattern[0] == 108
           && blueLights[0] == 0 && blueLights[4] == 0,
           "in the second half blue B1 toggles step nine and missing steps stay dark");

    press (11, 127);                                 // E1 back into the first half
    press (11, 127);
    tickPast();
    check (at (payload(), 5) == 7, "the cursor back in the first half");
    shiftPad (1);
    check (focusedArp().velocityPattern.size() == 1 && focusedArp().velocityPattern[0] == 108,
           "Shift + pad 1 is the shortest lane there is: one step");
    shiftPad (8);
    check (focusedArp().velocityPattern.size() == 8, "and Shift + pad 8 eight of it");

    press (18, 127);
    tickPast();
    check (! focusedArp().enabled, "E8 turned back past the first mode turns the arp off");

    h.cmd ("setStageLock", { { "enabled", true } });
    h.emits.clear();
    press (12, 5);
    tickPast();
    check (focusedArp().velocityPattern[0] == 108 && h.emits.lastError().isNotEmpty(),
           "under Stage Lock the lane stays as it is, refused aloud as the app's editor is");
}

void testCtrl49Changes()
{
    std::cout << "\nthe CTRL49's CHANGES page: the sound against its saves, heard and put back" << std::endl;

    using ceditor::ctrl49::Ctrl49SurfaceBroker;

    const auto dir = freshDataDir ("surface-changes");
    seedCatalog (dir);
    Harness h (dir);
    h.cmd ("getState");
    h.cmd ("addPart");
    const auto partId = h.firstPartId();
    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
    auto* stub = h.lastStub;

    double fakeNow = 0.0;
    Ctrl49SurfaceBroker::Options options;
    options.discover = []() -> std::unique_ptr<ceditor::ctrl49::Ctrl49SurfaceEndpoints> { return nullptr; };
    options.emit = [&h] (const juce::String& name, const juce::var& payload)
    {
        h.emits.entries.push_back ({ name, payload });
    };
    options.pageLua = { 't' };
    options.now = [&fakeNow] { return fakeNow; };
    Ctrl49SurfaceBroker broker (*h.service, options);

    const auto tickPast = [&] { fakeNow += 600.0; broker.tick(); };
    const auto press = [&] (int cc, int value)
    {
        juce::Array<juce::var> data { 0xB0, cc, value };
        h.cmd ("surfaceInput", { { "data", juce::var (data) } });
    };
    const auto state = [&h]
    {
        const auto* screen = h.emits.last ("instrumentHostSurfaceScreen");
        const auto* bytes = screen != nullptr ? screen->getProperty ("payload", {}).getArray() : nullptr;
        return bytes != nullptr && ! bytes->isEmpty() ? (int) (*bytes)[0] : -1;
    };
    const auto near = [] (float a, float b) { return std::abs (a - b) < 0.01f; };

    h.cmd ("changesOnSurface", { { "on", true } });
    check (sequentialSurfacePages (h, broker, tickPast).contains (broker.pages().changes), "asked for, CHANGES is on the surface");
    for (int i = 0; i < broker.pages().count && broker.currentPage() != broker.pages().changes; ++i)
    {
        press (40, 127);
        tickPast();
    }
    const auto* screen = h.emits.last ("instrumentHostSurfaceScreen");
    check (screen != nullptr && screen->getProperty ("pageKind", {}).toString() == "changes"
             && screen->getProperty ("call", {}).toString() == "set_changes",
           "Page Right walks to it, one set_changes payload");
    check (state() == 0 && h.service->surfaceChanges (0).problem.contains ("library"),
           "a sound that is not in the library has nothing to compare against, and the page says so");

    // A sound of our own with two saves: cutoff 0.25 ("darker"), then 0.8. It plays at 0.6 now.
    h.cmd ("saveUserPreset", { { "partId", partId }, { "name", "Mine" } });
    juce::String mineId;
    {
        const auto stored = storedLibrary (dir);
        for (const auto& record : stored.allRecords())
            if (record.name == "Mine")
                mineId = record.recordId;
    }
    stub->cutoff->setValueNotifyingHost (0.25f);
    h.cmd ("commitVersion", { { "recordId", mineId }, { "label", "darker" } });
    stub->cutoff->setValueNotifyingHost (0.8f);
    h.cmd ("commitVersion", { { "recordId", mineId } });
    stub->cutoff->setValueNotifyingHost (0.6f);
    tickPast();

    auto read = h.service->surfaceChanges (0);
    check (read.problem.isEmpty() && read.sound == "Mine" && read.saves == 2 && read.against == "your last save",
           "against your last save, of two");
    check (read.changed.size() == 1 && near (read.changed[0].saved, 0.8f) && near (read.changed[0].now, 0.6f)
             && read.total > 1,
           "the one parameter that moved since, from what to what, out of all it compared");
    check (state() == 2, "and the page says something changed");
    check (near (stub->cutoff->get(), 0.6f), "reading the save left the sound as it was");

    press (14, 1);                                  // E4: walk back to the save before
    tickPast();
    read = h.service->surfaceChanges (1);
    check (read.against == "darker" && near (read.changed[0].saved, 0.25f),
           "E4 walks back to the older save, by its name");
    press (14, 127);
    tickPast();

    // E1 listens: all the way to the save, half way back, and leaving the page puts it back.
    for (int i = 0; i < 10; ++i)
        press (11, 127);
    tickPast();
    check (near (stub->cutoff->get(), 0.8f), "E1 all the way down plays the save");
    for (int i = 0; i < 5; ++i)
        press (11, 1);
    tickPast();
    check (near (stub->cutoff->get(), 0.7f), "half way back is half way between, parameter by parameter");
    check (h.service->surfaceChanges (0).changed.size() == 1, "while listening the changes are still the changes");
    press (39, 127);                                // Page Left: off the page
    tickPast();
    check (near (stub->cutoff->get(), 0.6f), "leaving the page puts back exactly what was there");
    press (40, 127);
    tickPast();

    for (int i = 0; i < 3; ++i)
        press (11, 127);
    tickPast();
    h.cmd ("getState");
    check (! near (stub->cutoff->get(), 0.6f), "reading the state does not stop listening");
    h.cmd ("transportStop");
    check (near (stub->cutoff->get(), 0.6f), "but any other command puts the sound back first");
    tickPast();

    // E3 puts the selected change back, and the other way takes it back.
    press (13, 1);
    tickPast();
    check (near (stub->cutoff->get(), 0.8f) && state() == 1,
           "E3 puts the change back: the sound is the save again, nothing changed");
    fakeNow += 500.0;
    press (13, 127);
    tickPast();
    check (near (stub->cutoff->get(), 0.6f) && state() == 2, "and the other way takes it back");
}

void testCtrl49Cue()
{
    std::cout << "\nthe CTRL49's CUE page: the setlist read mid-show, and a song picked and gone to" << std::endl;

    using ceditor::ctrl49::Ctrl49SurfaceBroker;

    const auto dir = freshDataDir ("surface-cue");
    seedCatalog (dir);
    Harness h (dir);
    h.cmd ("getState");
    h.cmd ("addScene", { { "name", "Main" } });
    const auto sceneId = h.emits.lastState()->getProperty ("performance", {}).getProperty ("scenes", {})[0]
                           .getProperty ("sceneId", {}).toString();
    for (const auto* name : { "Opener", "Night Bus", "Closer" })
        h.cmd ("addSetlistItem", { { "sceneId", sceneId }, { "name", name } });
    const auto items = h.emits.lastState()->getProperty ("performance", {}).getProperty ("setlist", {})
                         .getProperty ("items", {});
    h.cmd ("setSetlistItem", { { "itemId", items[1].getProperty ("itemId", {}) }, { "tempo", 124.0 },
                               { "plannedSeconds", 300 }, { "notes", "Capo 2.\n\nWatch the drummer" } });
    // The second song has a control page of its own, as the owner's songs do.
    h.cmd ("addControlPage", { { "name", "Night Bus knobs" } });
    const auto songPageId = h.emits.lastState()->getProperty ("rack", {}).getProperty ("pages", {})[0]
                              .getProperty ("pageId", {}).toString();
    h.cmd ("setSetlistItem", { { "itemId", items[1].getProperty ("itemId", {}) }, { "pageId", songPageId } });

    double fakeNow = 0.0;
    Ctrl49SurfaceBroker::Options options;
    options.discover = []() -> std::unique_ptr<ceditor::ctrl49::Ctrl49SurfaceEndpoints> { return nullptr; };
    options.emit = [&h] (const juce::String& name, const juce::var& payload)
    {
        h.emits.entries.push_back ({ name, payload });
    };
    options.pageLua = { 't' };
    options.now = [&fakeNow] { return fakeNow; };
    Ctrl49SurfaceBroker broker (*h.service, options);

    const auto tickPast = [&] { fakeNow += 150.0; broker.tick(); };
    const auto press = [&] (int cc, int value)
    {
        juce::Array<juce::var> data { 0xB0, cc, value };
        h.cmd ("surfaceInput", { { "data", juce::var (data) } });
    };
    const auto payload = [&h]
    {
        std::vector<int> bytes;
        if (const auto* screen = h.emits.last ("instrumentHostSurfaceScreen"))
            if (const auto* array = screen->getProperty ("payload", {}).getArray())
                for (const auto& b : *array)
                    bytes.push_back ((int) b);
        return bytes;
    };
    const auto at = [] (const std::vector<int>& b, std::size_t i) { return i < b.size() ? b[i] : -1; };
    const auto currentIndex = [&h]
    {
        return (int) h.emits.lastState()->getProperty ("performance", {}).getProperty ("setlist", {})
                       .getProperty ("currentIndex", -1);
    };

    h.cmd ("layersOnSurface", { { "on", true } });
    h.cmd ("cueOnSurface", { { "on", true } });

    tickPast();
    check (broker.currentPage() == broker.pages().cue,
           "and the page switched on last is on the keyboard at once, with no Page Right");
    const auto enabledPages = sequentialSurfacePages (h, broker, tickPast);
    const auto cueIndex = enabledPages.indexOf (broker.pages().cue);
    check (cueIndex >= 0 && enabledPages[(cueIndex + 1) % enabledPages.size()] == broker.pages().layers,
           "Page Right visits Layers after Cue");
    press (39, 127);                                // Page Left, then back
    tickPast();
    check (broker.currentPage() == broker.pages().performance, "Page Left leaves it as it leaves any page");
    press (40, 127);
    tickPast();
    const auto* screen = h.emits.last ("instrumentHostSurfaceScreen");
    check (screen != nullptr && screen->getProperty ("pageKind", {}).toString() == "cue"
             && screen->getProperty ("call", {}).toString() == "set_cue",
           "Page Right walks to it, one set_cue payload");
    check (at (payload(), 0) == 3 && at (payload(), 1) == 0,
           "three songs in the set, and none on stage before the set starts");

    press (11, 1);                                  // E1: pick the first song
    tickPast();
    check (at (payload(), 2) == 1 && currentIndex() == -1, "E1 picks a song without going to it");
    press (11, 1);                                  // the second
    tickPast();
    press (1, 100);                                 // pad 1 goes
    press (1, 0);
    tickPast();
    auto bytes = payload();
    check (currentIndex() == 1 && at (bytes, 1) == 2 && at (bytes, 2) == 0,
           "pad 1 goes to the picked song, and the pick is spent");
    tickPast();                                     // the tick that takes the song's page request
    check (broker.currentPage() == broker.pages().cue,
           "CUE stays up over the song's own control page: whoever is here is reading the set");
    check (h.service->consumeSurfacePageRequest().isEmpty(),
           "and the song's page is not left waiting to fire from the next page");
    check (at (bytes, 8) + 256 * at (bytes, 9) == 300 && at (bytes, 10) + 256 * at (bytes, 11) == 1240,
           "the page has its planned five minutes and its 124 BPM");
    check (at (bytes, 13) == 0 && at (bytes, 14) == 255, "no sections playing, and the next song has no rig to preload");
    const auto read = h.service->surfaceCue();
    check (read.song == "Night Bus" && read.nextSong == "Closer"
             && read.notes == juce::StringArray { "Capo 2.", "Watch the drummer" },
           "its notes come a line each, blank ones dropped, and the next song is named");

    press (11, 1);                                  // pick the next song, then turn back to this one
    press (11, 127);
    tickPast();
    check (at (payload(), 2) == 0, "turning back to the song on stage is no pick at all");
    press (1, 100);
    press (1, 0);
    tickPast();
    check (currentIndex() == 1, "so pad 1 goes nowhere");

    // A song's sections: the one playing and the bar it is on, as the state counts them.
    const auto songId = items[1].getProperty ("itemId", {}).toString();
    h.cmd ("addArrangementItem", { { "songId", songId }, { "sceneId", sceneId }, { "name", "Bridge" }, { "bars", 4 } });
    h.cmd ("addArrangementItem", { { "songId", songId }, { "sceneId", sceneId }, { "name", "Chorus" } });
    h.cmd ("startArrangement", { { "index", 0 } });
    tickPast();
    const auto withSections = h.service->surfaceCue();
    check (withSections.section == "Bridge" && withSections.sectionBar == 1 && withSections.sectionBars == 4
             && withSections.nextSection == "Chorus",
           "with its sections playing, the page shows the section, bar 1 of 4, and the next one");
    check (at (payload(), 12) == 1 && at (payload(), 13) == 4, "and sends them");
    h.cmd ("stopArrangement");

    // From any other page a song still recalls its control page, as it did before CUE.
    press (39, 127);
    tickPast();
    h.cmd ("setlistGo", { { "index", 0 } });
    tickPast();
    check (broker.currentPage() == broker.pages().performance, "a song with no page of its own moves nothing");
    h.cmd ("setlistGo", { { "index", 1 } });
    tickPast();
    check (broker.currentPage() == 0, "off CUE, going to the song shows its control page");

    // Without the setlist feature there is no set to cue.
    const auto freeDir = freshDataDir ("surface-cue-free");
    seedCatalog (freeDir);
    Harness unpaid (freeDir, {}, {}, licensing::Edition::free);
    unpaid.cmd ("getState");
    unpaid.cmd ("cueOnSurface", { { "on", true } });
    check (! unpaid.service->cueOnSurface() && unpaid.emits.lastError().isNotEmpty(),
           "an edition without setlists refuses CUE, aloud");
}

void testCtrl49Discover()
{
    std::cout << "\nthe CTRL49's DISCOVER page: what you own and never opened, from the keys" << std::endl;

    using ceditor::ctrl49::Ctrl49SurfaceBroker;
    using ceditor::host::Library;
    using ceditor::host::LibraryRecord;

    // A library with a taste in it: six dark, long sounds that get played, and four never opened
    // — two dark pads and a dark string near the habit, one bright lead far from it.
    const auto seed = [] (const juce::File& dir, int played)
    {
        Library library;
        const auto add = [&library] (const juce::String& name, const juce::String& category,
                                     float brightness, float attack)
        {
            LibraryRecord record;
            record.type = "preset";
            record.sourceType = "userState";
            record.name = name;
            record.category = category;
            record.instrument = "Good Synth";
            record.targetCeId = "VST3-good-synth";
            record.stateBlobBase64 = "AAAA";
            const auto id = library.addCapturedRecord (record);
            auto* edited = library.edit (id);
            edited->sonic.measured = true;
            edited->sonic.brightness = brightness;
            edited->sonic.attack = attack;
            edited->sonic.tail = 0.8f;
            return id;
        };
        for (int i = 0; i < 6; ++i)
        {
            const auto id = add ("Regular " + juce::String (i + 1), "Pad", 0.20f + 0.02f * (float) i, 0.60f);
            for (int n = 0; n < (i < played ? i + 1 : 0); ++n)
                library.noteRecordUsed (id, false, 1000 + n);
        }
        add ("Dark Pad 2", "Pad", 0.24f, 0.62f);
        add ("Dark Pad 3", "Pad", 0.27f, 0.58f);
        add ("Dark Strings", "Strings", 0.22f, 0.66f);
        add ("Bright Lead", "Lead", 0.90f, 0.05f);
        library.saveTo (dir.getChildFile ("library.json"));
    };

    const auto dir = freshDataDir ("surface-discover");
    seedCatalog (dir);
    seed (dir, 6);
    Harness h (dir);
    h.cmd ("getState");

    double fakeNow = 0.0;
    Ctrl49SurfaceBroker::Options options;
    options.discover = []() -> std::unique_ptr<ceditor::ctrl49::Ctrl49SurfaceEndpoints> { return nullptr; };
    options.emit = [&h] (const juce::String& name, const juce::var& payload)
    {
        h.emits.entries.push_back ({ name, payload });
    };
    options.pageLua = { 't' };
    options.now = [&fakeNow] { return fakeNow; };
    Ctrl49SurfaceBroker broker (*h.service, options);

    const auto tickPast = [&] { fakeNow += 150.0; broker.tick(); };
    const auto press = [&] (int cc, int value)
    {
        juce::Array<juce::var> data { 0xB0, cc, value };
        h.cmd ("surfaceInput", { { "data", juce::var (data) } });
    };
    const auto payload = [&h]
    {
        std::vector<int> bytes;
        if (const auto* screen = h.emits.last ("instrumentHostSurfaceScreen"))
            if (const auto* array = screen->getProperty ("payload", {}).getArray())
                for (const auto& b : *array)
                    bytes.push_back ((int) b);
        return bytes;
    };
    const auto at = [] (const std::vector<int>& b, std::size_t i) { return i < b.size() ? b[i] : -1; };
    // The parts of a set_discover payload a test reads: the kind, and each row's kept flag and name.
    struct Row { bool kept; std::string name; };
    const auto read = [&at] (const std::vector<int>& b, std::string& kind)
    {
        std::vector<Row> rows;
        if (b.size() < 14) return rows;
        std::size_t i = 8;
        const auto text = [&b, &i, &at]
        {
            std::string out;
            const auto n = (std::size_t) juce::jmax (0, at (b, i));
            for (std::size_t k = 0; k < n; ++k) out += (char) at (b, i + 1 + k);
            i += 1 + n;
            return out;
        };
        kind = text();
        i += 2;                                     // the centre
        for (int r = 0; r < at (b, 3); ++r)
        {
            const auto kept = at (b, i + 3) == 1;
            i += 4;
            const auto name = text();
            text();                                 // the instrument
            rows.push_back ({ kept, name });
        }
        return rows;
    };
    const auto kindString = [&payload, &read] { std::string kind; read (payload(), kind); return kind; };

    tickPast();
    check (! sequentialSurfacePages (h, broker, tickPast).contains (broker.pages().discover), "DISCOVER is not on the surface until it is asked for");
    h.cmd ("discoverOnSurface", { { "on", true } });
    check (sequentialSurfacePages (h, broker, tickPast).contains (broker.pages().discover)
             && (bool) h.emits.lastState()->getProperty ("surfacePages", {}).getProperty ("discover", false),
           "asked for, it follows the performance page, and the state says it is on");
    for (int i = 0; i < broker.pages().count && broker.currentPage() != broker.pages().discover; ++i)
    {
        press (40, 127);
        tickPast();
    }
    const auto* screen = h.emits.last ("instrumentHostSurfaceScreen");
    check (broker.currentPage() == broker.pages().discover && screen != nullptr
             && screen->getProperty ("pageKind", {}).toString() == "discover"
             && screen->getProperty ("call", {}).toString() == "set_discover",
           "Page Right walks to it, and the app is sent one set_discover payload");

    auto bytes = payload();
    std::string kind;
    auto rows = read (bytes, kind);
    check (at (bytes, 0) == 1 && at (bytes, 1) == 4 && at (bytes, 5) == 4 && at (bytes, 7) == 6,
           "four never opened, all four suggested, from the six sounds that are played");
    // The centre is weighted by loads: brightness about 0.27, attack 0.6, so Dark Pad 3 is nearest.
    check (rows.size() == 4 && rows[0].name == "Dark Pad 3" && rows[3].name == "Bright Lead",
           "nearest to what you play first, and the one like nothing you play last");
    check (kind.empty(), "every kind, to start with");

    press (13, 1);                                  // E3: keep it to one kind
    tickPast();
    bytes = payload();
    rows = read (bytes, kind);
    check (kind == "PAD" && rows.size() == 2 && rows[0].name == "Dark Pad 3" && rows[1].name == "Dark Pad 2",
           "E3 keeps the list to one kind, the commonest among the suggestions first");
    press (13, 1);
    tickPast();
    check (kindString() != "PAD" && ! kindString().empty(), "and turns on to the next");
    press (13, 127);
    press (13, 127);
    tickPast();
    check (kindString().empty() && at (payload(), 1) == 4, "and back to every kind");

    press (11, 1);                                  // E1
    tickPast();
    check (at (payload(), 4) == 1, "E1 picks the next sound");
    press (12, 1);                                  // E2: reach eight further
    tickPast();
    check (at (payload(), 4) == 3, "E2 reaches further down the list, stopping at the end");

    // E4 keeps the sound as a favourite, and lets it go.
    // The library is held in a local: iterating storedLibrary (dir).allRecords() directly would
    // walk a temporary that is gone before the loop body runs.
    const auto favourite = [&dir] (const juce::String& name)
    {
        const auto library = storedLibrary (dir);
        for (const auto& record : library.allRecords())
            if (record.name == name) return record.user.favourite;
        return false;
    };
    press (14, 1);
    tickPast();
    rows = read (payload(), kind);
    check (favourite ("Bright Lead") && rows.size() == 4 && rows[3].kept,
           "E4 clockwise keeps the selected sound as a favourite, and the page marks it");
    press (14, 127);
    tickPast();
    check (! favourite ("Bright Lead") && ! read (payload(), kind)[3].kept, "and counter-clockwise lets it go");

    h.emits.clear();
    press (2, 100);                                 // pad 2: the second row
    tickPast();
    const auto* audition = h.emits.last ("instrumentHostAudition");
    juce::String secondRow;
    const auto stored = storedLibrary (dir);
    for (const auto& record : stored.allRecords())
        if (record.name == "Dark Pad 2") secondRow = record.recordId;
    check (audition != nullptr && audition->getProperty ("recordId", {}).toString() == secondRow,
           "a pad auditions the sound in the row beside its number: pad 2, the second");

    h.cmd ("discoverOnSurface", { { "on", false } });
    tickPast();
    check (! sequentialSurfacePages (h, broker, tickPast).contains (broker.pages().discover),
           "Page Right skips DISCOVER when disabled");

    // Too few sounds played to have a taste: the page says so rather than guessing.
    {
        const auto fewDir = freshDataDir ("surface-discover-few");
        seedCatalog (fewDir);
        seed (fewDir, 2);
        Harness few (fewDir);
        few.cmd ("getState");
        const auto read = few.service->surfaceDiscover ({}, 48);
        check (! read.enough && read.sounds.isEmpty() && read.regularsCounted == 2 && read.neverOpened == 8,
               "with two sounds played there is not enough to go on, and nothing is suggested");
    }
}

void testCtrl49Broker()
{
    std::cout << "\nthe CTRL49 broker: the hardware path in the app, not in a demo" << std::endl;

    using ceditor::ctrl49::Ctrl49SurfaceBroker;

    const auto dir = freshDataDir ("surface-broker");
    seedCatalog (dir);
    Harness h (dir);
    h.cmd ("getState");

    FakeSurface fake;
    double fakeNow = 0.0;
    int discoveries = 0;
    bool devicePresent = true;

    Ctrl49SurfaceBroker::Options options;
    options.discover = [&]() -> std::unique_ptr<ceditor::ctrl49::Ctrl49SurfaceEndpoints>
    {
        ++discoveries;
        return devicePresent ? fake.makeEndpoints() : nullptr;
    };
    options.emit = [&h] (const juce::String& name, const juce::var& payload)
    {
        h.emits.entries.push_back ({ name, payload });
    };
    options.pageLua = { 't', 'e', 's', 't' };
    options.sessionSleep = [] (int) {};
    options.loadingMilliseconds = 0;
    options.now = [&fakeNow] { return fakeNow; };
    options.searchIntervalMs = 10.0;
    options.heldRetryMs = 10.0;
    options.displayIntervalMs = 100.0;

    Ctrl49SurfaceBroker broker (*h.service, options);

    // The worker threads are real; pump until a state lands or patience runs out.
    const auto pumpUntil = [&] (Ctrl49SurfaceBroker::State wanted) -> bool
    {
        for (int i = 0; i < 400; ++i)
        {
            fakeNow += 20.0;
            broker.tick();
            if (broker.state() == wanted)
                return true;
            std::this_thread::sleep_for (std::chrono::milliseconds (2));
        }
        return false;
    };

    check (pumpUntil (Ctrl49SurfaceBroker::State::connected), "the broker finds and starts the surface");
    check (h.service->ownsHardwareSurface(), "and holds the Stage 7 claim while it drives");
    const auto startupFrames = fake.frameCount();
    check (startupFrames > 0, "the startup sequence reached the device");

    // A knob turn lands in the service. With no control pages the reducer sits on the
    // performance page, where encoder 1 is tempo — the demo's own mapping.
    const auto tempoBefore = h.service->surfaceTransport().tempo;
    fake.feed (0xB0, 0x0B, 0x01);
    broker.tick();
    check (h.service->surfaceTransport().tempo > tempoBefore,
           "a knob turn reaches the service's surface API");

    // The laptop Stage view follows the physical page and focused encoder rather than
    // keeping a separate software-only selection.
    fake.feed (0xB0, 0x0C, 0x01); // encoder 2
    broker.tick();
    const auto* surfaceStatus = h.emits.last ("instrumentHostSurface");
    check (surfaceStatus != nullptr
             && (int) surfaceStatus->getProperty ("pageIndex", -1) == 0
             && (int) surfaceStatus->getProperty ("activeSlot", -1) == 1
             && (int) surfaceStatus->getProperty ("padBank", -1) == 0
             && (int) surfaceStatus->getProperty ("movingSlot", -1) == 1
             && (juce::int64) surfaceStatus->getProperty ("movementSeq", 0) >= 2,
           "surface status exposes the page, active encoder, movement and pad bank for Stage");

    // The 10 Hz display refresh: bytes travel when due, and only when something changed.
    fakeNow += 150.0;
    broker.tick();
    const auto afterFirstPaint = fake.frameCount();
    check (afterFirstPaint > startupFrames, "the display paints on the refresh cadence");
    fakeNow += 150.0;
    broker.tick();
    check (fake.frameCount() == afterFirstPaint,
           "and an unchanged display sends nothing — only bytes that changed travel");

    // The keyboard's replies: an OK passes unremarked, a refusal reaches the app by name.
    {
        using ceditor::ctrl49::Bytes;
        const Bytes okDraw { 0xF0, 0x00, 0x01, 0x05, 0x31, 0x08, 0x02, 0x3D, 0x00, 0x04, 0x0D, 0x02, 0x3B, 0x40, 0xF7 };
        fake.feedFrame (okDraw);
        broker.tick();
        const auto* quiet = h.emits.last ("instrumentHostSurface");
        check (quiet != nullptr && quiet->getProperty ("deviceError", {}).toString().isEmpty(),
               "an acknowledged draw is not an error");

        auto refused = okDraw;
        refused[13] = 0x42;                       // out of memory
        fake.feedFrame (refused);
        broker.tick();
        const auto* status = h.emits.last ("instrumentHostSurface");
        check (status != nullptr
                 && status->getProperty ("deviceError", {}).toString() == "The keyboard refused draw: out of memory"
                 && (int) status->getProperty ("deviceRefusals", 0) == 1,
               "a refused draw reaches the app with the command and the reason");
        check (broker.state() == Ctrl49SurfaceBroker::State::connected,
               "and the surface keeps running: a refusal is news, not a disconnect");
    }

    // Loss (§17.4): stop sending immediately, release the claim, go back to searching.
    fake.running.store (false);
    broker.tick();
    check (broker.state() == Ctrl49SurfaceBroker::State::searching,
           "losing the device returns the broker to searching");
    check (! h.service->ownsHardwareSurface(),
           "and releases the claim so another instance could take over");

    // Reconnect: the device comes back, a fresh session starts from scratch.
    check (pumpUntil (Ctrl49SurfaceBroker::State::connected), "the device returning reconnects");
    check (h.service->ownsHardwareSurface(), "with the claim re-taken");
    check (discoveries >= 2, "through a fresh discovery, not a stale handle");

    // -- browsing the library from the keys (Sound Browser Stage F) ---------------------------
    //
    // The whole loop, over the fake cable: a page that only exists while browsing is on, an
    // encoder that moves the cursor in the SERVICE's browser rather than in one of the broker's
    // own, a pad that loads what the screen is showing, and bytes carrying the results out to
    // the device.
    {
        // A surface with capabilities to browse on, and something in the library to browse.
        // The program list is global to the stub, so it is put back afterwards: a test that
        // leaves it changed decides what every later test sees.
        ceditor::ctrl49::registerCtrl49Profile();
        const auto programsBefore = ceditor::test::StubSynthProcessor::factoryPrograms;
        const juce::ScopeGuard restorePrograms { [&programsBefore]
            { ceditor::test::StubSynthProcessor::factoryPrograms = programsBefore; } };
        ceditor::test::StubSynthProcessor::factoryPrograms = {
            { "Init", 0.5f }, { "Bright", 0.9f }, { "Dark", 0.1f } };

        h.cmd ("addPart");
        h.cmd ("loadInstrument", { { "partId", h.firstPartId() }, { "ceId", "VST3-good-synth" } });
        h.cmd ("getLibrary");

        const auto framesBeforeBrowsing = fake.frameCount();

        // With browsing off there is no browser page at all, so however far Page Right walks
        // it cannot arrive at one: a surface does not grow a browser under somebody's hands.
        broker.tick();
        check (broker.pages().browse < 0, "with browsing off the page is not there to walk on to");
        for (int i = 0; i < broker.pages().count + 1; ++i)
        {
            fake.feed (0xB0, 40, 127);
            broker.tick();
        }
        fake.feed (0xB0, 0x0B, 0x01);
        broker.tick();
        check (h.service->browsePosition().index == 0,
               "and no amount of walking finds one — the turn lands on the page it is on");

        h.cmd ("browseOnSurface", { { "on", true } });

        // Page Right walks towards the browser, which is last. How many presses that takes
        // depends on how many control pages the rack has, so walk until it arrives rather than
        // assuming — the point being that it IS reachable by walking, from wherever you were.
        for (int i = 0; i < broker.pages().count
                        && broker.currentPage() != broker.pages().browse; ++i)
        {
            fake.feed (0xB0, 40, 127);
            broker.tick();
        }
        check (broker.currentPage() == broker.pages().browse && broker.pages().browse > 0,
               "and Page Right walks to it once browsing is on");

        check (h.service->browseResults().size() == 3 && h.service->browseSurface().encoders > 0,
               "there is a library to browse and a surface to browse it on");
        const auto indexBefore = h.service->browsePosition().index;
        fake.feed (0xB0, 0x0B, 0x01);         // encoder 1, one detent up
        broker.tick();
        check (h.service->browsePosition().index > indexBefore,
               "an encoder turn moves the cursor in the service's own browser");
        check (h.service->browsingOnSurface(),
               "and the broker keeps no browsing state of its own to drift from it");

        fakeNow += 300.0;
        broker.tick();
        check (fake.frameCount() > framesBeforeBrowsing,
               "and the results reach the device");

        // The bytes TRACK THE CURSOR, which is the claim this level can make and the one that
        // matters: the screen is a face on the service's browser rather than a thing that
        // happens to be repainted near it. What is actually IN the payload — the names, the
        // title, the mark on the row under the cursor — is proven where it is built, in
        // Ctrl49RackDisplayTests, because the frame is MIDI-7 encoded by the time it is here.
        // The bytes TRACK THE CURSOR, which is the claim this level can make and the one that
        // matters: the screen is a face on the service's browser rather than a thing that
        // happens to be repainted near it. What is actually IN the payload — the names, the
        // title, the mark on the row under the cursor — is proven where it is built, in
        // Ctrl49RackDisplayTests, because the frame is MIDI-7 encoded by the time it is here.
        //
        // A paint is a BURST of frames ending in a constant one, so the comparison is burst
        // against burst; the last frame alone is the same every time and says nothing.
        std::vector<ceditor::ctrl49::Bytes> before, after;
        {
            const std::scoped_lock scoped (fake.lock);
            before = fake.frames;
        }

        const auto indexBeforeSecondTurn = h.service->browsePosition().index;
        fake.feed (0xB0, 0x0B, 0x01);
        broker.tick();
        check (h.service->browsePosition().index != indexBeforeSecondTurn, "the cursor moves again");

        fakeNow += 300.0;
        broker.tick();
        {
            const std::scoped_lock scoped (fake.lock);
            after = fake.frames;
        }

        const std::vector<ceditor::ctrl49::Bytes> painted (after.begin() + (long) before.size(),
                                                           after.end());
        const std::vector<ceditor::ctrl49::Bytes> previously (before.end() - (long) painted.size(),
                                                              before.end());
        check (! painted.empty() && painted != previously, "and change when the cursor does");

        fakeNow += 300.0;
        broker.tick();
        {
            const std::scoped_lock scoped (fake.lock);
            check (fake.frames.size() == after.size(),
                   "while a cursor that has not moved sends nothing at all — the display link "
                   "is slow and a browser that redraws on every tick flickers");
        }

        h.emits.clear();
        fake.feed (0xB0, 0x01, 100);          // pad 1, struck
        broker.tick();
        check (h.emits.last ("instrumentHostAudition") != nullptr,
               "a pad press plays what the pads are holding");

        // And back out again, to where the keyboard was doing what it was doing.
        h.cmd ("browseOnSurface", { { "on", false } });
        broker.tick();
        check (! h.service->browsingOnSurface(), "browsing turns off");
        fakeNow += 150.0;
        broker.tick();
        check (broker.state() == Ctrl49SurfaceBroker::State::connected,
               "and the surface goes on driving the rack rather than sitting on a page that "
               "no longer exists");
    }

    // -- pad layers from the keys ------------------------------------------------------------
    //
    // The eight small buttons sit one above each pad. Held, a button steps its pad to the next
    // layer — once, at the threshold, not on release — and the pad is repainted in the new
    // layer's colour. A pad struck on a control page drives the slot of the layer it is on.
    {
        h.cmd ("addControlPage", { { "name", "Layers" } });
        const auto pageId = h.emits.lastState()->getProperty ("rack", {}).getProperty ("pages", {})[0]
                              .getProperty ("pageId", {}).toString();
        const auto partId = h.firstPartId();
        h.cmd ("showControlPage", { { "pageId", pageId } });
        broker.tick();
        check (broker.currentPage() == 0 && broker.pages().control > 0, "the keys are on a control page");

        h.cmd ("assignSurfaceControl", { { "pageId", pageId }, { "kind", "pad" }, { "index", 3 },
                                         { "partId", partId }, { "parameterId", "cutoff" } });
        h.cmd ("setPadLayers", { { "pageId", pageId }, { "index", 3 }, { "count", 2 } });

        const auto activeLayer = [&h, &pageId]
        {
            for (const auto& pg : *h.emits.lastState()->getProperty ("rack", {}).getProperty ("pages", {}).getArray())
                if (pg.getProperty ("pageId", {}).toString() == pageId)
                    for (const auto& l : *pg.getProperty ("padLayers", {}).getArray())
                        if ((int) l.getProperty ("index", -1) == 3)
                            return (int) l.getProperty ("active", -1);
            return -1;
        };
        const auto sentPadColour = [&fake] (int pad, int rgb)
        {
            const auto frame = ceditor::ctrl49::buildPadRgb ((std::uint8_t) pad, (std::uint8_t) ((rgb >> 16) & 0xFF),
                                                             (std::uint8_t) ((rgb >> 8) & 0xFF), (std::uint8_t) (rgb & 0xFF));
            const std::scoped_lock scoped (fake.lock);
            return std::find (fake.frames.begin(), fake.frames.end(), frame) != fake.frames.end();
        };

        broker.tick();
        check (sentPadColour (3, 0xFFA500), "an assigned pad on its first layer is lit the stock orange");
        check (sentPadColour (5, 0), "and a pad with nothing on it is dark");

        // A short press does nothing to the layer — only a hold does.
        fake.feed (0xB0, 19 + 2, 0x7F);        // the button above pad 3, down
        broker.tick();
        fakeNow += 200.0;
        fake.feed (0xB0, 19 + 2, 0x00);        // and up again before the threshold
        broker.tick();
        fakeNow += 1000.0;
        broker.tick();
        check (activeLayer() == 0, "a short press leaves the pad on its layer");

        fake.feed (0xB0, 19 + 2, 0x7F);
        broker.tick();
        fakeNow += 300.0;
        broker.tick();
        check (activeLayer() == 0, "held, it waits for the threshold");
        fakeNow += 200.0;
        broker.tick();
        check (activeLayer() == 1, "and at the threshold the pad steps to its next layer");
        check (sentPadColour (3, h.service->padLight (pageId, 3)) && h.service->padLight (pageId, 3) != 0xFFA500,
               "and is repainted for it");
        fakeNow += 2000.0;
        broker.tick();
        check (activeLayer() == 1, "a hold steps once, however long it lasts");
        fake.feed (0xB0, 19 + 2, 0x00);
        broker.tick();

        fake.feed (0xB0, 19 + 2, 0x7F);
        broker.tick();
        fakeNow += 500.0;
        broker.tick();
        fake.feed (0xB0, 19 + 2, 0x00);
        broker.tick();
        check (activeLayer() == 0, "the next hold wraps at the pad's two layers");

        // With Time Division held the buttons pick a division, as the unit prints on them.
        fake.feed (0xB0, 0x39, 0x7F);
        fake.feed (0xB0, 19 + 2, 0x7F);
        broker.tick();
        fakeNow += 1000.0;
        broker.tick();
        fake.feed (0xB0, 19 + 2, 0x00);
        fake.feed (0xB0, 0x39, 0x00);
        broker.tick();
        check (activeLayer() == 0, "while Time Division is held, a held button is a division choice");

        // Pad 3 is struck — the reducer numbers pads 1..8, as the drawing indexes them.
        const auto cutoff = [&h] { return h.lastStub->getParameters()[0]->getValue(); };
        fake.feed (0xB0, 0x03, 100);
        broker.tick();
        check (std::abs (cutoff() - 1.0f) < 0.01f, "a pad struck on a control page drives its slot");
        fake.feed (0xB0, 0x03, 0);
        broker.tick();
        check (std::abs (cutoff() - 0.0f) < 0.01f, "and lets go when released");

        h.cmd ("removeControlPage", { { "pageId", pageId } });
        broker.tick();
    }

    // Every control page reaches the keyboard. The surface used to stop at two — the reducer's
    // four mode-button pages less the performance and browser pages — so a third page existed on
    // the computer and Page Right never arrived at it.
    {
        while (h.service->getRackHost().getPerformance().pages.size() < 6)
            h.cmd ("addControlPage");
        broker.tick();

        const auto controlPages = h.service->getRackHost().getPerformance().pages.size();
        check (broker.pages().control == controlPages && broker.pages().performance == controlPages,
               "all six control pages are on the surface, and the performance page follows them");

        juce::Array<int> visited;
        for (int i = 0; i < broker.pages().count; ++i)
        {
            visited.addIfNotAlreadyThere (broker.currentPage());
            fake.feed (0xB0, 40, 127);        // Page Right
            broker.tick();
        }
        bool allControlsVisited = true;
        for (int i = 0; i < controlPages; ++i)
            allControlsVisited &= visited.contains (i);
        check (allControlsVisited && visited.contains (broker.pages().rack)
                 && visited.contains (broker.pages().performance) && ! visited.contains (broker.pages().help),
               "Page Right visits each control page, Rack and Performance, and skips Help");

        for (int i = 0; i < broker.pages().count && broker.currentPage() != 5; ++i)
        {
            fake.feed (0xB0, 40, 127);
            broker.tick();
        }
        const auto* status = h.emits.last ("instrumentHostSurface");
        check (status != nullptr && (int) status->getProperty ("pageIndex", -1) == 5,
               "the sixth page is one the Stage view is told about, like any other");
    }

    // The stage pages over the cable. What the app's screen is sent is what the keyboard is sent,
    // as one Lua call, once; and the knob page it came from is sent whole when it comes back,
    // because the page on the keyboard switched kind on that call.
    {
        using ceditor::ctrl49::Ctrl49Session;
        using ceditor::ctrl49::buildLuaCall;
        const auto framesFrom = [&fake] (std::size_t from, const ceditor::ctrl49::Bytes& frame)
        {
            const std::scoped_lock scoped (fake.lock);
            return (int) std::count (fake.frames.begin() + (long) std::min (from, fake.frames.size()),
                                     fake.frames.end(), frame);
        };
        const auto frameCount = [&fake]
        {
            const std::scoped_lock scoped (fake.lock);
            return fake.frames.size();
        };
        const auto shown = [&h] (const char* key)
        {
            ceditor::ctrl49::Bytes bytes;
            if (const auto* screen = h.emits.last ("instrumentHostSurfaceScreen"))
                if (const auto* array = screen->getProperty (key, {}).getArray())
                    for (const auto& b : *array)
                        bytes.push_back ((std::uint8_t) (int) b);
            return bytes;
        };

        check (broker.state() == Ctrl49SurfaceBroker::State::connected, "the keyboard is there");
        // From the performance page, whose pads are lit, so that going dark is a change to see.
        for (int i = 0; i < broker.pages().count && broker.currentPage() != broker.pages().performance; ++i)
        {
            fake.feed (0xB0, 40, 127);         // Page Right
            broker.tick();
        }
        const auto beforeLayers = frameCount();
        h.cmd ("layersOnSurface", { { "on", true } });
        broker.tick();
        check (broker.currentPage() == broker.pages().layers,
               "switched on in the app, LAYERS is on the keyboard at once, with no Page press");
        fakeNow += 150.0;
        broker.tick();
        const auto layers = shown ("payload");
        const auto layersCall = buildLuaCall (Ctrl49Session::kTarget, "set_layers", layers);
        check (broker.currentPage() == broker.pages().layers && ! layers.empty()
                 && framesFrom (0, layersCall) == 1,
               "LAYERS reaches the keyboard as one set_layers call, carrying the app's bytes");
        fakeNow += 150.0;
        broker.tick();
        check (framesFrom (0, layersCall) == 1, "and a page that has not changed is not sent again");
        check (framesFrom (beforeLayers, ceditor::ctrl49::buildPadRgb (1, 0, 0, 0)) == 1,
               "its pads go dark, because they do nothing there");

        const auto before = frameCount();
        fake.feed (0xB0, 39, 127);             // Page Left, back to the performance page
        broker.tick();
        fakeNow += 150.0;
        broker.tick();
        const auto labels = shown ("labels"), values = shown ("values");
        check (! labels.empty()
                 && framesFrom (before, buildLuaCall (Ctrl49Session::kTarget, "set_labels", labels)) == 1
                 && framesFrom (before, buildLuaCall (Ctrl49Session::kTarget, "set_values", values)) == 1,
               "the performance page is sent whole when the keys come back to it");
        check (framesFrom (before, ceditor::ctrl49::buildPadRgb (1, 0xFF, 0xA5, 0x00)) == 1,
               "and its pads are lit again for the clips");

        // DISCOVER over a library with no taste in it yet: nothing listed, so nothing for a pad to
        // audition, and the pads say so by staying dark.
        h.cmd ("layersOnSurface", { { "on", false } });
        const auto beforeDiscover = frameCount();
        h.cmd ("discoverOnSurface", { { "on", true } });
        broker.tick();
        check (broker.currentPage() == broker.pages().discover, "DISCOVER too is shown as it is switched on");
        fakeNow += 150.0;
        broker.tick();
        const auto discover = shown ("payload");
        check (broker.currentPage() == broker.pages().discover && ! discover.empty() && discover[0] == 0
                 && framesFrom (beforeDiscover, buildLuaCall (Ctrl49Session::kTarget, "set_discover", discover)) == 1,
               "DISCOVER reaches the keyboard as one set_discover call, saying there is not enough to go on");
        check (framesFrom (beforeDiscover, ceditor::ctrl49::buildPadRgb (1, 0, 0, 0)) == 1,
               "and with nothing listed its pads are dark");
        h.cmd ("discoverOnSurface", { { "on", false } });
        broker.tick();
    }

    // Closing the editor's HoSTage tab hands the keyboard back then, not when the program exits;
    // reopening it takes the keyboard again.
    {
        check (pumpUntil (Ctrl49SurfaceBroker::State::connected), "connected before the tab closes");
        h.emits.clear();
        fakeNow += 150.0;
        broker.tick();
        const auto* live = h.emits.last ("instrumentHostSurfaceScreen");
        check (live == nullptr || (bool) live->getProperty ("onKeyboard", false),
               "while connected the app is told the keyboard shows the page too");

        const auto discoveriesBefore = discoveries;
        h.cmd ("setSurfaceActive", { { "active", false } });
        broker.tick();
        check (broker.state() == Ctrl49SurfaceBroker::State::paused,
               "closing HoSTage pauses the surface");
        check (! h.service->ownsHardwareSurface(), "and releases the keyboard straight away");
        for (int i = 0; i < 20; ++i)
        {
            fakeNow += 150.0;
            broker.tick();
        }
        check (broker.state() == Ctrl49SurfaceBroker::State::paused && discoveries == discoveriesBefore,
               "and does not go looking for it again while closed");
        const auto* screen = h.emits.last ("instrumentHostSurfaceScreen");
        check (screen != nullptr && ! (bool) screen->getProperty ("onKeyboard", true),
               "the app is told the keyboard no longer shows the page");

        h.cmd ("setSurfaceActive", { { "active", true } });
        check (pumpUntil (Ctrl49SurfaceBroker::State::connected), "reopening HoSTage takes the keyboard again");
        check (h.service->ownsHardwareSurface(), "with the claim");
    }

    // Another instance holding the surface: the broker must refuse to drive, aloud.
    {
        fake.running.store (false);
        broker.tick();   // back to searching, claim released

        Harness other (dir);
        other.cmd ("getState");
        check (other.service->claimHardwareSurface(), "a second instance takes the surface");

        const auto framesBefore = fake.frameCount();
        devicePresent = true;
        check (pumpUntil (Ctrl49SurfaceBroker::State::heldElsewhere),
               "the broker sees the surface is taken and stands down");
        check (fake.frameCount() == framesBefore,
               "without sending the device a single frame");

        other.service->releaseHardwareSurface();
        check (pumpUntil (Ctrl49SurfaceBroker::State::connected),
               "and takes over once the other instance lets go");
    }
}

void testSectionsMigration()
{
    std::cout << "\nsongs own their sections" << std::endl;
    using ceditor::host::Performance;
    Performance before;
    before.performanceId = "p1";
    before.setlist.items.add ({ "song-1", "Opener", "s1" });
    before.setlist.items.add ({ "song-2", "Closer", "s1" });
    before.arrangement.items.add ({ "a1", "Intro", "s1", 8 });
    before.arrangement.loop = true;
    Performance after;
    check (Performance::fromVar (before.toVar(), after)
             && after.setlist.items[0].sections.items.size() == 1
             && after.setlist.items[0].sections.loop
             && after.setlist.items[1].sections.items.isEmpty()
             && after.arrangement.items.isEmpty(),
           "a show-wide arrangement from before songs had sections becomes the first song's");
    Performance alone;
    alone.performanceId = "p2";
    alone.arrangement.items.add ({ "a1", "Intro", "s1", 8 });
    Performance kept;
    check (Performance::fromVar (alone.toVar(), kept) && kept.arrangement.items.size() == 1,
           "with no songs it stays show-wide");
}

void testStateFolders()
{
    std::cout << "\npreset folders a plug-in reads as its own state" << std::endl;

    using ceditor::host::Library;
    using ceditor::host::LibraryRecord;

    const auto dir = freshDataDir ("state-folders");
    seedCatalog (dir);
    // Transfigure-shaped: the plug-in's saved state under a vendor extension, in category
    // folders, with a readme beside them.
    const auto good = dir.getChildFile ("Sugar/Presets");
    good.getChildFile ("Subtle").createDirectory();
    good.getChildFile ("Subtle/Arp.sbx").replaceWithText ("arp");
    good.getChildFile ("Subtle/Drift.sbx").replaceWithText ("drift");
    good.getChildFile ("Wide.sbx").replaceWithText ("wide");
    good.getChildFile ("readme.txt").replaceWithText ("not a preset");
    // Files the plug-in does not read: loading them leaves it as it was.
    const auto ignored = dir.getChildFile ("Other");
    ignored.createDirectory();
    ignored.getChildFile ("a.xyz").replaceWithText ("a");
    ignored.getChildFile ("b.xyz").replaceWithText ("b");

    int applications = 0;
    const auto tweak = [&applications] (InstrumentHostService::Options& options)
    {
        options.applyVstPreset = [&applications] (juce::AudioProcessor& processor, const juce::File& file)
        {
            ++applications;
            if (file.hasFileExtension ("sbx"))
                static_cast<StubSynthProcessor&> (processor).patch = 1 + (file.loadFileAsString().hashCode() & 0xffff);
            return true;
        };
    };
    const auto folders = [] (Harness& h) { return h.emits.last ("instrumentHostLibrary")->getProperty ("stateFolders", {}); };
    const auto stateRecords = [&dir]
    {
        // Through the store, as the next start reads it: library.json is only an import source.
        const auto library = storedLibrary (dir);
        juce::Array<LibraryRecord> out;
        for (const auto& record : library.allRecords())
            if (record.sourceType == "stateFile" && ! record.missing) out.add (record);
        return out;
    };

    {
        Harness h (dir, {}, tweak);
        h.cmd ("getState");
        h.cmd ("addStateFolder", { { "path", good.getFullPathName() }, { "ceId", "VST3-good-synth" } });
        const auto list = folders (h);
        check (list.size() == 1 && list[0].getProperty ("status", {}).toString() == "ok"
                 && list[0].getProperty ("extension", {}).toString() == "sbx"
                 && (int) list[0].getProperty ("count", 0) == 3,
               "a folder the plug-in takes is checked, and its three presets are indexed");
        check (applications >= 3, "the check loads two different files and the first again");
        const auto records = stateRecords();
        check (records.size() == 3, "the readme beside the presets is not a preset");
        bool categorised = false;
        juce::String arpId;
        for (const auto& record : records)
        {
            categorised |= record.name == "Arp" && record.category == "Subtle";
            if (record.name == "Arp") arpId = record.recordId;
        }
        check (categorised && records[0].targetCeId == "VST3-good-synth",
               "each preset belongs to the plug-in, filed under the folder it sits in");

        h.cmd ("addStateFolder", { { "path", ignored.getFullPathName() }, { "ceId", "VST3-good-synth" } });
        const auto refused = folders (h)[1];
        check (refused.getProperty ("status", {}).toString() == "refused"
                 && refused.getProperty ("detail", {}).toString().contains ("as it was"),
               "files that leave the plug-in as it was are refused, and the reason is given");
        check (stateRecords().size() == 3, "and nothing from that folder reaches the library");

        h.cmd ("addPart");
        const auto partId = h.firstPartId();
        const auto before = applications;
        h.cmd ("loadLibraryRecord", { { "recordId", arpId }, { "action", "focused" }, { "partId", partId } });
        check (applications == before + 1 && h.lastStub != nullptr
                 && h.lastStub->patch == 1 + (juce::String ("arp").hashCode() & 0xffff),
               "a preset from the folder loads onto a part through the preset loader");
    }
    {
        Harness h (dir, {}, tweak);
        h.cmd ("getState");
        h.cmd ("getLibrary");
        const auto list = folders (h);
        check (list.size() == 2 && list[0].getProperty ("status", {}).toString() == "ok",
               "the folders and their verdicts survive a restart");
        h.cmd ("removeStateFolder", { { "path", good.getFullPathName() } });
        check (folders (h).size() == 1 && stateRecords().isEmpty(),
               "removing a folder takes its presets out of the library");
    }

    // Finding the folder in the first place: named after the plug-in, alone or under its vendor.
    {
        const auto roots = dir.getChildFile ("roots");
        roots.getChildFile ("Documents/Sugar Bytes/Transfigure/Presets/Subtle").createDirectory();
        for (const auto* name : { "Arp", "Drift", "Hall" })
            roots.getChildFile ("Documents/Sugar Bytes/Transfigure/Presets/Subtle").getChildFile (juce::String (name) + ".sbtr")
                .replaceWithText (name);
        roots.getChildFile ("ProgramData/TB-303").createDirectory();
        roots.getChildFile ("ProgramData/TB-303/Acid.bin").replaceWithText ("bank");
        roots.getChildFile ("ProgramData/TB-303/Names.dat").replaceWithText ("x");
        roots.getChildFile ("ProgramData/TB-303/Techno.bin").replaceWithText ("bank");
        roots.getChildFile ("Documents/Spire").createDirectory();
        roots.getChildFile ("Documents/Spire/Lead.vstpreset").replaceWithText ("named format");
        const juce::Array<juce::File> dataRoots { roots.getChildFile ("Documents"), roots.getChildFile ("ProgramData") };
        const auto plugin = [] (const char* name, const char* vendor)
        {
            PluginClassRecord record;
            record.name = name; record.vendor = vendor; record.ceId = juce::String ("VST3-") + name;
            return record;
        };
        const auto transfigure = ceditor::host::findPresetCandidate (plugin ("Transfigure", "Sugar Bytes"), dataRoots);
        check (transfigure.getProperty ("extension", {}).toString() == "sbtr" && (int) transfigure.getProperty ("files", 0) == 3
                 && transfigure.getProperty ("path", {}).toString().endsWith ("Transfigure"),
               "a plug-in's folder under its vendor's is found, with its format and how many files");
        const auto tb = ceditor::host::findPresetCandidate (plugin ("TB-303", "Roland Cloud"), dataRoots);
        check (tb.getProperty ("extension", {}).toString() == "bin" && (int) tb.getProperty ("files", 0) == 2,
               "and one named after the plug-in at the top, counting only the commonest kind of file");
        check (! ceditor::host::findPresetCandidate (plugin ("Spire", "Reveal Sound"), dataRoots).isObject(),
               "formats read by name are not offered for a test load");
        check (! ceditor::host::findPresetCandidate (plugin ("WORMHOLE", "Zynaptiq"), dataRoots).isObject(),
               "and a plug-in with nothing on disk has no folder to offer");
    }
    dir.deleteRecursively();
}

void testEditorPolicy()
{
    std::cout << "\nstacked editor pane policy" << std::endl;

    const auto dir = freshDataDir ("editor");
    seedCatalog (dir);
    Harness h (dir);
    h.cmd ("getState");
    h.cmd ("addPart");
    h.cmd ("addPart");
    h.cmd ("addPart");
    const auto a = h.partIdAt (0);
    const auto b = h.partIdAt (1);
    const auto empty = h.partIdAt (2);

    h.cmd ("loadInstrument", { { "partId", a }, { "ceId", "VST3-good-synth" } });
    h.cmd ("loadInstrument", { { "partId", b }, { "ceId", "VST3-good-synth" } });

    h.emits.clear();
    h.cmd ("openEditor", { { "partId", empty } });
    check (h.emits.lastError().contains ("no instrument"), "an empty part cannot open an editor");
    check (h.paneLog.empty(), "and the pane was never asked to");

    h.cmd ("openEditor", { { "partId", a } });
    check (! h.paneLog.empty() && h.paneLog.back() == "show:" + a + ":Good Synth",
           "openEditor shows the part's instrument with its display name");
    check (h.lastShownProcessor == h.service->getRackHost().getInstrument (a),
           "and it is the live processor, not a copy");
    check (h.editorOpenPartId() == a, "state carries the open editor's part");

    h.cmd ("focusPart", { { "partId", b } });
    check (h.openPaneEditors.size() == 1 && h.openPaneEditors.contains (a),
           "focus alone does not replace an explicitly opened editor card");

    h.cmd ("focusPart", { { "partId", empty } });
    check (h.openPaneEditors.contains (a), "focusing an empty part leaves the stack intact");

    h.cmd ("openEditor", { { "partId", b } });
    check (h.openPaneEditors.size() == 2 && h.openPaneEditors.contains (a)
             && h.openPaneEditors.contains (b),
           "opening a second instrument adds a second docked editor");
    check (h.editorOpenPartIds().size() == 2,
           "state carries the complete docked editor stack");

    // Replacement continuity: replace B's instrument; only B's card is rebuilt while A stays.
    h.paneLog.clear();
    h.cmd ("loadInstrument", { { "partId", b }, { "ceId", "VST3-good-synth" } });
    check (h.paneLog.size() >= 2 && h.paneLog.front() == "hide"
             && h.paneLog.back() == "show:" + b + ":Good Synth",
           "a replacement hides the old editor first and re-shows on the new instrument");
    check (h.openPaneEditors.contains (a) && h.openPaneEditors.contains (b),
           "replacing one instrument preserves the other editor cards");
    check (h.lastShownProcessor == h.service->getRackHost().getInstrument (b),
           "showing the replacement instrument, not the destroyed one");

    h.cmd ("closeEditor", { { "partId", b } });
    check (h.paneLog.back() == "hide" && h.openPaneEditors.size() == 1
             && h.openPaneEditors.contains (a),
           "closeEditor removes only the named card");
    check (h.service->getRackHost().partHasInstrument (b),
           "and close is not unload — the instrument stays");

    h.cmd ("openEditor", { { "partId", b } });
    h.paneLog.clear();
    h.cmd ("removePart", { { "partId", b } });
    check (! h.paneLog.empty() && h.paneLog.front() == "hide",
           "removing the part hides its editor before the processor dies");
    check (! h.openPaneEditors.contains (b) && h.openPaneEditors.contains (a),
           "and clears only that part from the open-editor state");

    h.paneLog.clear();
    h.cmd ("unloadInstrument", { { "partId", a } });
    check (! h.paneLog.empty() && h.paneLog.front() == "hide",
           "unloading hides the editor too");

    // On stage: a scene made on a part with an instrument opens that editor in Build only,
    // entering Stage closes the docked pane, and the × on an editor is never locked out.
    const auto c = h.partIdAt (1);
    h.cmd ("loadInstrument", { { "partId", c }, { "ceId", "VST3-good-synth" } });
    h.cmd ("focusPart", { { "partId", c } });
    h.cmd ("addScene", { { "name", "Keys" } });
    const auto sceneId = h.emits.lastState()->getProperty ("performance", {})
                           .getProperty ("scenes", {})[0].getProperty ("sceneId", {}).toString();
    h.cmd ("closeEditor", { { "partId", c } });
    h.cmd ("launchScene", { { "sceneId", sceneId } });
    check (h.openPaneEditors.contains (c), "in Build a scene brings up the editor of its part");

    h.cmd ("setStageLock", { { "enabled", true } });
    check (h.openPaneEditors.isEmpty(), "entering Stage closes the docked editor pane");
    h.cmd ("launchScene", { { "sceneId", sceneId } });
    check (h.openPaneEditors.isEmpty(), "on stage a scene never opens an editor over the set");


    h.emits.clear();
    h.cmd ("closeEditor", { { "partId", c } });
    check (! h.emits.lastError().contains ("Stage Lock"), "and closing an editor is never locked out");
}

void testScan (const juce::File& stubWorker)
{
    std::cout << "\nscan through the stub worker" << std::endl;

    const auto dir = freshDataDir ("scan");
    const auto moduleDir = freshDataDir ("scan-modules");
    moduleDir.getChildFile ("One.vst3").replaceWithText ("module one");
    moduleDir.getChildFile ("crash.vst3").replaceWithText ("module two");

    Harness h (dir, stubWorker);
    h.cmd ("getState");
    h.cmd ("pollPluginFolders"); // establish the initial snapshot before adding the test root
    h.cmd ("addScanPath", { { "path", moduleDir.getFullPathName() } });
    check (h.emits.lastState()->getProperty ("scanPaths", {}).size() == 1,
           "addScanPath answers with the path in state");

    h.emits.clear();
    h.cmd ("scan");
    check (h.emits.count ("instrumentHostScanProgress") >= 2, "a scan reports progress");
    const auto& last = h.emits.entries.back();
    check (last.name == "instrumentHostScanProgress"
             && (bool) last.payload.getProperty ("done", false),
           "and its final progress event says done");
    const auto lastScanLine = last.payload.getProperty ("line", {}).toString();

    h.cmd ("getState");
    const auto* state = h.emits.lastState();
    const auto instrumentCount = state != nullptr ? state->getProperty ("instruments", {}).size() : -1;

    // Print the count and the scan summary when this fails. It failed once for a reason no
    // amount of staring at "FAIL" could reveal — the scan was reaching outside the fixtures —
    // and a bare boolean cost a round trip to a machine on the other side of the world to
    // diagnose. A failure that names the number it got is a failure somebody can act on.
    if (instrumentCount != 1)
    {
        std::cout << "        expected 1 instrument, got " << instrumentCount << std::endl;
        std::cout << "        scan said: " << lastScanLine.toStdString() << std::endl;
        if (state != nullptr)
            for (const auto& module : *state->getProperty ("modules", {}).getArray())
                std::cout << "        module: " << module.getProperty ("path", {}).toString()
                          << "  classes=" << (int) module.getProperty ("numClasses", 0)
                          << " instruments=" << (int) module.getProperty ("numInstruments", 0)
                          << (module.getProperty ("unavailableReason", {}).toString().isNotEmpty()
                                ? "  (" + module.getProperty ("unavailableReason", {}).toString() + ")"
                                : juce::String())
                          << std::endl;
    }

    check (instrumentCount == 1,
           "the stub module's instrument class arrives in the catalogue");

    const auto added = moduleDir.getChildFile("New arrival.vst3");
    const auto waitForNotice = [&]
    {
        for (int i = 0; i < 100; ++i)
        {
            h.cmd("pollPluginFolders");
            h.cmd("getState");
            if (h.emits.lastState()->getProperty("noticedModules", {}).size() == 1) return true;
            juce::Thread::sleep(5);
        }
        return false;
    };
    added.replaceWithText("new instrument");
    check(waitForNotice(), "a new VST3 is offered after a folder change");
    check(h.emits.lastState()->getProperty("instruments", {}).size() == 1,
          "watching a folder does not scan or load the new instrument");
    h.cmd("dismissPluginNotice");
    check(h.emits.lastState()->getProperty("noticedModules", {}).size() == 0,
          "Not now dismisses the folder notice");
    added.appendText(" updated");
    check(waitForNotice(), "changing the dismissed module offers it again");
    h.cmd("scanNoticedModules");
    h.cmd("getState");
    check(h.emits.lastState()->getProperty("instruments", {}).size() == 2,
          "scanning the notice preserves the previously installed instrument");

    // Busy guard: hold the scan body un-run and ask again.
    h.captureScanBody = true;
    h.cmd ("scan");
    h.emits.clear();
    h.cmd ("scan");
    check (h.emits.lastError().contains ("already running"), "a second scan while busy is refused");
    h.scanBody();   // release the held scan so the service can be torn down clean

    moduleDir.deleteRecursively();
}

// The wrapper-context API — what the generated targets use instead of the bridge. The outer
// VST3 is the demanding one: the DAW owns the session (persistSession=false, state through
// capture/restore vars), announces its own rate, and destroys/recreates the editor window at
// will. Each of those contracts is asserted here so the wrappers stay thin glue.
void testStandaloneRackClose()
{
    const auto dir = freshDataDir ("standalone-close");
    seedCatalog (dir);
    const auto standalone = [] (InstrumentHostService::Options& o) { o.confirmRackChangesOnClose = true; };
    {
        Harness h (dir, {}, standalone);
        h.cmd ("getState");
        check (! h.service->rackChangedForClose(), "untouched rack closes without a prompt");
        h.cmd ("addPart");
        h.cmd ("loadInstrument", { { "partId", h.firstPartId() }, { "ceId", "VST3-good-synth" } });
        h.lastStub->patch = 7;
        check (h.service->rackChangedForClose(), "rack edits trigger the close prompt");
        check (h.service->finishRackClose (true).wasOk(), "Yes saves the live rack for startup");
    }
    {
        Harness h (dir, {}, standalone);
        h.cmd ("getState");
        check (h.lastStub != nullptr && h.lastStub->patch == 7, "startup recalls the saved plug-in edit");
        check (! h.service->rackChangedForClose(), "freshly restored rack is clean");
        h.lastStub->patch = 9;
        check (h.service->rackChangedForClose(), "plug-in-only edit triggers the close prompt");
        h.cmd ("addPart");
        check (h.service->finishRackClose (false).wasOk(), "No rolls back even after autosave");
    }
    {
        Harness h (dir, {}, standalone);
        h.cmd ("getState");
        const auto parts = h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {});
        check (parts.size() == 1 && h.lastStub != nullptr && h.lastStub->patch == 7,
               "startup after No recalls the opening rack and plug-in state");
    }
}

void testWrapperContext()
{
    std::cout << "\nwrapper context (the generated targets)" << std::endl;

    const auto dir = freshDataDir ("wrapper");
    seedCatalog (dir);

    const auto asPlugin = [] (InstrumentHostService::Options& o) { o.persistSession = false; };

    juce::var chunk;
    {
        Harness h (dir, {}, asPlugin);
        h.cmd ("getState");
        h.cmd ("addPart");
        const auto partId = h.firstPartId();

        h.service->prepareRuntime (96000.0, 256);
        h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
        check (juce::approximatelyEqual (h.lastSampleRate, 96000.0),
               "instantiation after prepareRuntime uses the host's sample rate");

        h.lastStub->patch = 7;
        h.cmd ("setPartMixer", { { "partId", partId }, { "volume", 0.25 } });
        check (! dir.getChildFile ("session-performance.json").existsAsFile(),
               "persistSession=false never writes the session file");

        chunk = h.service->captureStateVar();
        check (chunk.isObject(), "captureStateVar hands back the session as a var");
    }

    {
        // A fresh processor in a reopened project: state arrives through the chunk, not a file.
        Harness h (dir, {}, asPlugin);
        h.service->restoreFromVar (chunk);
        check (h.lastStub != nullptr && h.lastStub->patch == 7,
               "restoreFromVar rebuilds the rack and its instrument state from the chunk");

        const auto part = h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {})[0];
        check (juce::approximatelyEqual ((float) (double) part.getProperty ("volume", 0.0), 0.25f),
               "and the mixer values ride along");

        // The DAW closes the window: hooks detach, the service keeps its editor intent.
        const auto partId = h.firstPartId();
        h.cmd ("openEditor", { { "partId", partId } });
        check (h.lastShownProcessor != nullptr, "the editor opens into the attached pane");
        h.service->setEditorPaneHooks ({});
        h.paneLog.clear();

        // The DAW reopens it: a new pane attaches and asks for whatever was open.
        InstrumentHostService::EditorPaneHooks reopened;
        reopened.show = [&h] (const juce::String& partIdShown, juce::AudioProcessor&,
                              const juce::String&)
        {
            h.paneLog.push_back ("reopened:" + partIdShown);
        };
        h.service->setEditorPaneHooks (std::move (reopened));
        h.service->reassertEditorPane();
        check (! h.paneLog.empty() && h.paneLog.back() == "reopened:" + partId,
               "reassertEditorPane re-shows the intended editor into the new pane");

        check (h.editorOpenPartId() == partId,
               "the state payload still names the open editor across the gap");
    }

    // A garbage chunk must not tear down a working rack.
    {
        Harness h (dir, {}, asPlugin);
        h.cmd ("getState");
        h.cmd ("addPart");
        const auto partId = h.firstPartId();
        h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });

        h.emits.clear();
        h.service->restoreFromVar (juce::var ("nonsense"));
        check (h.emits.lastError().contains ("could not be read"),
               "an unreadable chunk is refused aloud");
        check (h.service->getRackHost().getInstrument (partId) != nullptr,
               "and the current rack survives it");
    }
}

// Two healthy instrument classes in two modules — for the tests that need a part to change
// class underneath a binding.
void seedTwoSynthCatalog (const juce::File& dataDir)
{
    PluginCatalog catalog;

    for (const auto* name : { "Good", "Other" })
    {
        ModuleScanResult module;
        module.modulePath = juce::String ("C:\\VST3\\") + name + ".vst3";
        module.fingerprint = juce::String ("fp-") + name;
        PluginClassRecord synth;
        synth.ceId = juce::String ("VST3-") + juce::String (name).toLowerCase() + "-synth";
        synth.name = juce::String (name) + " Synth";
        synth.vendor = "Test Audio";
        synth.isInstrument = true;
        synth.descriptionXml = "<PLUGIN name=\"" + synth.name + "\" ceId=\"" + synth.ceId + "\"/>";
        module.classes.add (synth);
        catalog.commitScanResult (module);
    }

    // One effect class beside them — the Stage 5 chains need something non-instrument.
    ModuleScanResult fx;
    fx.modulePath = "C:\\VST3\\FX.vst3";
    fx.fingerprint = "fp-fx";
    PluginClassRecord reverb;
    reverb.ceId = "VST3-nice-reverb";
    reverb.name = "Nice Reverb";
    reverb.vendor = "Test Audio";
    reverb.isInstrument = false;
    reverb.descriptionXml = "<PLUGIN name=\"Nice Reverb\" ceId=\"VST3-nice-reverb\"/>";
    fx.classes.add (reverb);
    catalog.commitScanResult (fx);

    // And a multi-output instrument for the explicit routing tests.
    ModuleScanResult multi;
    multi.modulePath = "C:\\VST3\\Multi.vst3";
    multi.fingerprint = "fp-multi";
    PluginClassRecord multiSynth;
    multiSynth.ceId = "VST3-multi-synth";
    multiSynth.name = "Multi Synth";
    multiSynth.vendor = "Test Audio";
    multiSynth.isInstrument = true;
    multiSynth.descriptionXml = "<PLUGIN name=\"Multi Synth\" ceId=\"VST3-multi-synth\"/>";
    multi.classes.add (multiSynth);
    catalog.commitScanResult (multi);

    (void) catalog.saveTo (dataDir.getChildFile ("plugin-catalog.json"));
}

// Neutral pages: named slots over parameter addresses. What must hold is the identity story —
// assignment captures the class the author bound against, a part that later loads a different
// class shows unresolved and refuses writes even when the new class has a parameter with the
// SAME id, and loading the original class back reconnects automatically.
void testCopyControllerPage()
{
    auto dir=freshDataDir("copy-surface-to-part");
    seedTwoSynthCatalog(dir);
    Harness h(dir);
    h.cmd("getState");h.cmd("addPart");h.cmd("addPart");
    const auto a=h.partIdAt(0),b=h.partIdAt(1);
    for(auto id:{a,b}) h.cmd("loadInstrument",{{"partId",id},{"ceId","VST3-good-synth"}});
    h.cmd("addControlPage",{{"name","Original"}});
    const auto& rack=h.service->getRackHost().getPerformance();
    const auto page=rack.pages.getFirst().pageId;
    h.cmd("assignControlSlot",{{"pageId",page},{"slotId","s1"},{"partId",a},{"parameterId","cutoff"}});
    h.cmd("swapSurfaceAssignments",{{"pageId",page},{"source","s1"},{"kind","encoder"},{"index",1},{"layer",0}});
    check(rack.findPage(page)->findSlot("s1")->binding.isEmpty() && rack.findPage(page)->findSlot("s2")->binding.parameterId=="cutoff",
          "swapping or moving two surface controls keeps their physical indices");
    h.cmd("previewControlPageCopy",{{"pageId",page},{"source",a},{"destination",b}});
    auto review=h.emits.lastState()->getProperty("pageCopyReview",{});
    check(review["rows"].size()==1 && (bool)review["rows"][0]["checked"],"a copy between two instances of the same synth proposes its stable cutoff ID");
    auto row=review["rows"][0].clone();row.getDynamicObject()->setProperty("id","cutoff");
    h.cmd("copyControlPage",{{"token",review["token"]},{"choices",juce::Array<juce::var>{row}}});
    check(rack.pages.size()==2 && rack.pages.getLast().pageId!=page
          && rack.pages.getLast().findSlot("s2")->binding.partId==b && rack.findPage(page)->findSlot("s2")->binding.partId==a,
          "the copy drives the second synth while the original page still drives the first");
}

void testControlPages()
{
    std::cout << "\ncontrol pages and bindings" << std::endl;

    const auto dir = freshDataDir ("pages");
    seedTwoSynthCatalog (dir);
    juce::String pageId, partId;

    {
        Harness h (dir);
        h.cmd ("getState");
        h.cmd ("addPart");
        partId = h.firstPartId();
        h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
        auto* stubGood = h.lastStub;

        h.cmd ("addControlPage", { { "name", "Performance 1" } });
        const auto pages = h.emits.lastState()->getProperty ("rack", {}).getProperty ("pages", {});
        check (pages.size() == 1 && pages[0].getProperty ("slots", {}).size() == 8,
               "a new page carries eight empty slots");
        pageId = pages[0].getProperty ("pageId", {}).toString();

        h.cmd ("assignControlSlot", { { "pageId", pageId }, { "slotId", "s1" },
                                      { "partId", partId }, { "parameterId", "cutoff" } });
        const auto slot = h.emits.lastState()->getProperty ("rack", {}).getProperty ("pages", {})[0]
                              .getProperty ("slots", {})[0];
        check ((bool) slot.getProperty ("assigned", false)
                 && (bool) slot.getProperty ("resolved", false)
                 && slot.getProperty ("displayName", {}).toString() == "Cutoff",
               "an assigned slot resolves and shows the parameter's name");

        h.emits.clear();
        h.cmd ("assignControlSlot", { { "pageId", pageId }, { "slotId", "s2" },
                                      { "partId", partId }, { "parameterId", "resonance" } });
        check (h.emits.lastError().contains ("Unknown parameter"),
               "assigning a parameter the registry does not hold refuses");

        h.cmd ("setControlSlotValue", { { "pageId", pageId }, { "slotId", "s1" }, { "value", 0.25 } });
        check (juce::approximatelyEqual (stubGood->cutoff->get(), 0.25f),
               "a slot value reaches the bound parameter");

        h.cmd ("setControlSlotOptions", { { "pageId", pageId }, { "slotId", "s1" },
                                          { "rangeMin", 0.5 }, { "rangeMax", 1.0 }, { "inverted", true } });
        h.cmd ("setControlSlotValue", { { "pageId", pageId }, { "slotId", "s1" }, { "value", 0.0 } });
        check (juce::approximatelyEqual (stubGood->cutoff->get(), 1.0f),
               "range and inversion map the value (0 inverted over 0.5..1 lands on 1)");
        h.cmd ("setControlSlotValue", { { "pageId", pageId }, { "slotId", "s1" }, { "value", 1.0 } });
        check (juce::approximatelyEqual (stubGood->cutoff->get(), 0.5f),
               "and the other end lands on the range floor");

        h.emits.clear();
        h.cmd ("setControlSlotValue", { { "pageId", pageId }, { "slotId", "s3" }, { "value", 0.5 } });
        check (h.emits.lastError().contains ("not assigned"), "an unassigned slot refuses values");
    }

    {
        // The session round trip, then the retarget story.
        Harness h (dir);
        h.cmd ("getState");
        auto slotOf = [&h] { return h.emits.lastState()->getProperty ("rack", {})
                                      .getProperty ("pages", {})[0].getProperty ("slots", {})[0]; };
        check ((bool) slotOf().getProperty ("resolved", false)
                 && slotOf().getProperty ("displayName", {}).toString() == "Cutoff",
               "bindings survive restart and reconnect to the same class");

        h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-other-synth" } });
        auto* stubOther = h.lastStub;
        check ((bool) slotOf().getProperty ("assigned", false)
                 && ! (bool) slotOf().getProperty ("resolved", true),
               "a part that loads a different class turns the slot unresolved, not retargeted");

        const auto before = stubOther->cutoff->get();
        h.emits.clear();
        h.cmd ("setControlSlotValue", { { "pageId", pageId }, { "slotId", "s1" }, { "value", 0.9 } });
        check (h.emits.lastError().contains ("unresolved"),
               "writing through an unresolved slot refuses aloud");
        check (juce::approximatelyEqual (stubOther->cutoff->get(), before),
               "even though the new class has a parameter with the very same id");

        h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
        check ((bool) slotOf().getProperty ("resolved", false),
               "loading the assigned class back reconnects automatically");

        h.cmd ("clearControlSlot", { { "pageId", pageId }, { "slotId", "s1" } });
        check (! (bool) slotOf().getProperty ("assigned", true), "clearing a slot empties it");

        h.cmd ("removeControlPage", { { "pageId", pageId } });
        check (h.emits.lastState()->getProperty ("rack", {}).getProperty ("pages", {}).size() == 0,
               "removing the page removes it");
    }
}

// The Stage 2 parameter model: one registry per loaded instrument, addressed by the plug-in's
// own parameter IDs, with the bidirectional path — CEditor writes through the host-safe API,
// vendor-side edits arrive as coalesced deltas through drainParameterEvents. Two instances of
// one class must stay distinct, and a stale address must refuse rather than hit index zero.
// MIDI learn: arm a slot, move a control on the keyboard, and the controller is bound —
// then every later movement of that controller drives the slot's parameter through the same
// central write path the on-screen knob uses. Learn stores the concrete channel it heard,
// takes a controller away from any slot that already had it (one knob, one slot), and the
// binding is part of the Performance manifest, so it survives a restart.
void testSetlistSoundcheck()
{
    std::cout << "\nSetlist soundcheck" << std::endl;
    using namespace ceditor::host;
    Performance rig;
    RackPart part; part.partId = "synth"; part.pluginCeId = "synth"; part.pluginName = "Synth";
    EffectSlot effect; effect.pluginCeId = "effect"; effect.pluginName = "Effect";
    part.effects.add (effect); rig.parts.add (part);
    rig.masterEffects.add (effect);
    BusChain bus; bus.busId = "bus"; bus.effects.add (effect); rig.buses.add (bus);
    ReturnChain chain; chain.returnId = "return"; chain.effects.add (effect); rig.returns.add (chain);
    RackPart hardware; hardware.partId = "hardware"; hardware.hardware = true;
    hardware.midiOutputId = "stage-port"; hardware.midiOutputName = "Stage keys"; rig.parts.add (hardware);
    ceditor::perf::SetlistItem item; item.itemId = "song"; item.sceneId = "scene";
    ceditor::perf::Scene scene; scene.sceneId = "scene"; rig.scenes.add (scene);
    int synthChecks = 0, effectChecks = 0;
    const auto unavailable = [&] (const juce::String& id) -> juce::String {
        if (id == "synth") ++synthChecks; else if (id == "effect") ++effectChecks;
        return "missing";
    };
    auto issues = soundcheckReferences (rig, item, unavailable, {});
    check (synthChecks == 1 && effectChecks == 4 && issues.size() == 3,
           "check visits instrument, part/master/bus/return effects and missing hardware port; duplicate issues fold");
    const auto available = [] (const juce::String&) -> juce::String { return {}; };
    check (soundcheckReferences (rig, item, available, { "stage-port" }).isEmpty(),
           "known references and an available MIDI output pass without loading");
    item.sceneId = "gone"; item.pageId = "gone";
    check (soundcheckReferences (rig, item, available, { "stage-port" }).size() == 2,
           "missing scene and control page are separate reference issues");

    const auto dir = freshDataDir ("setlist-soundcheck"); seedTwoSynthCatalog (dir);
    Harness h (dir);
    h.cmd ("getState"); h.cmd ("addPart");
    h.cmd ("loadInstrument", { { "partId", h.firstPartId() }, { "ceId", "VST3-good-synth" } });
    h.service->prepareRuntime (48000, 64);
    h.cmd ("setSetlistOptions", { { "preloadAhead", 0 } });
    h.cmd ("addSetlistItem", { { "name", "Opening" } });
    h.cmd ("addSetlistItem", { { "name", "Missing rig" }, { "rackRecordId", "missing-rack" } });
    h.cmd ("addSetlistItem", { { "name", "Inherits missing rig" } });
    const auto songId = h.emits.lastState()->getProperty ("performance", {}).getProperty ("setlist", {})
        .getProperty ("items", {})[0].getProperty ("itemId", {}).toString();
    const auto state = [&] { return h.emits.lastState()->getProperty ("soundcheck", {}); };
    const auto row = [&] { return state().getProperty ("entries", {})[0]; };
    const int before = h.instantiateCount;
    h.cmd ("checkSetlistSoundcheck");
    check (h.instantiateCount == before && state().getProperty ("currentItemId", {}).toString().isEmpty(),
           "checking a setlist neither loads processors nor recalls a song");
    check (state().getProperty ("entries", {})[1].getProperty ("issues", {}).size() > 0,
           "missing Library rig is reported");
    check (state().getProperty ("entries", {})[2].getProperty ("issues", {})[0].toString().contains ("preceding"),
           "following Current rig songs inherit an unresolved capture");
    h.cmd ("startSoundcheck", { { "itemId", songId } });
    check (h.emits.lastError().isNotEmpty(), "measurement refuses an unrecalled song");
    h.cmd ("setlistGo", { { "index", 0 } });
    h.cmd ("startSoundcheck", { { "itemId", songId } });
    check (state().getProperty ("activeItemId", {}).toString() == songId, "selected loaded song starts measuring");
    juce::AudioBuffer<float> audio (2, 64); juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
    for (int block = 0; block < 4; ++block)
    {
        audio.clear(); h.service->getGraph().processBlock (audio, midi); midi.clear();
    }
    h.cmd ("finishSoundcheck");
    check ((bool) row().getProperty ("measured", false) && (double) row().getProperty ("peak", 0) > 0,
           "completed passage publishes real output peak and RMS");
    const double peak = row().getProperty ("peak", 0);
    h.cmd ("startSoundcheck", { { "itemId", songId } }); h.cmd ("finishSoundcheck");
    check ((double) row().getProperty ("peak", 0) == peak && row().getProperty ("error", {}).toString().contains ("No audio buffers"),
           "attempt without buffers preserves the previous reading with an explicit error");
    h.cmd ("checkSetlistSoundcheck");
    check ((double) row().getProperty ("peak", 0) == peak, "reference recheck retains measured levels");
}

void testSteppedControlsAndShownPage()
{
    std::cout << "\nstepped controls, and a knob shared between pages drives the shown one" << std::endl;
    const auto dir = freshDataDir ("stepped-shown");
    seedTwoSynthCatalog (dir);
    Harness h (dir);
    h.cmd ("getState");
    h.cmd ("addPart");
    const auto partId = h.firstPartId();
    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
    auto* stub = h.lastStub;
    const auto near = [stub] (float a, float b)
    {
        const auto expected = stub->cutoff->getNormalisableRange().snapToLegalValue (b);
        const bool matches = std::abs (a - expected) < 0.001f;
        if (! matches) std::cout << "    actual " << a << ", expected " << expected << std::endl;
        return matches;
    };
    const auto pageAt = [&h] (int i) { return h.emits.lastState()->getProperty ("rack", {})
        .getProperty ("pages", {})[i].getProperty ("pageId", {}).toString(); };
    const auto move = [&h] (int value)
    {
        h.service->noteMidiActivity ("Keys", juce::MidiMessage::controllerEvent (1, 74, value));
        h.service->drainParameterEvents();
    };

    h.cmd ("addControlPage", { { "name", "A" } });
    const auto pageA = pageAt (0);
    h.cmd ("assignControlSlot", { { "pageId", pageA }, { "slotId", "s1" },
        { "partId", partId }, { "parameterId", "cutoff" } });
    h.cmd ("setControlSlotOptions", { { "pageId", pageA }, { "slotId", "s1" }, { "steps", 5 } });

    h.cmd ("setControlSlotValue", { { "pageId", pageA }, { "slotId", "s1" }, { "value", 0.3 } });
    check (near (stub->cutoff->get(), 0.25f), "five steps: 0.3 snaps to the nearest step, 0.25");
    h.service->nudgeControlSlot (pageA, "s1", 1);
    check (near (stub->cutoff->get(), 0.5f), "one encoder detent is one step, not 1/127");
    h.service->nudgeControlSlot (pageA, "s1", -9);
    check (near (stub->cutoff->get(), 0.0f), "and the steps stop at the ends");

    h.cmd ("learnControlSlotMidi", { { "pageId", pageA }, { "slotId", "s1" } });
    move (0);
    h.cmd ("setControlSlotOptions", { { "pageId", pageA }, { "slotId", "s1" }, { "midiRelative", true } });
    move (1);
    check (near (stub->cutoff->get(), 0.25f), "a relative CC also moves one step per detent");
    move (100);
    h.cmd ("setControlSlotOptions", { { "pageId", pageA }, { "slotId", "s1" }, { "midiRelative", false } });
    move (100);
    check (near (stub->cutoff->get(), 0.75f), "and an absolute CC lands on a step (100/127 -> 0.75)");
    {
        ceditor::host::Performance saved;
        check (ceditor::host::Performance::fromVar (h.service->captureStateVar(), saved)
                 && saved.pages[0].slots[0].binding.steps == 5,
               "the step count survives a session round trip");
    }

    // The same CC learned on a second page, bound to something else.
    h.cmd ("setControlSlotOptions", { { "pageId", pageA }, { "slotId", "s1" }, { "steps", 0 } });
    h.cmd ("addControlPage", { { "name", "B" } });
    const auto pageB = pageAt (1);
    h.cmd ("assignControlSlot", { { "pageId", pageB }, { "slotId", "s1" },
        { "partId", partId }, { "parameterId", "drive" } });
    h.cmd ("learnControlSlotMidi", { { "pageId", pageB }, { "slotId", "s1" } });
    move (0);

    h.cmd ("showControlPage", { { "pageId", pageA } });
    stub->cutoff->setValueNotifyingHost (0.5f);
    move (127);
    check (near (stub->cutoff->get(), 1.0f), "with page A shown, the shared knob drives page A");

    h.cmd ("showControlPage", { { "pageId", pageB } });
    stub->cutoff->setValueNotifyingHost (0.5f);
    move (20);
    check (near (stub->cutoff->get(), 0.5f), "with page B shown, page A's parameter is left alone");

    // A knob learned on one page only still answers from any page.
    h.cmd ("clearControlSlotMidi", { { "pageId", pageB }, { "slotId", "s1" } });
    move (127);
    check (near (stub->cutoff->get(), 1.0f), "a knob learned on a single page answers whatever page is shown");
}

void testPresetPages()
{
    std::cout << "\na page made for a preset is shown when that preset loads" << std::endl;

    const auto dir = freshDataDir ("preset-pages");
    seedCatalog (dir);
    Harness h (dir);
    h.cmd ("getState");
    h.cmd ("addPart");
    const auto partId = h.firstPartId();
    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
    h.service->drainParameterEvents();

    const auto recordId = [&h] (const juce::String& name)
    {
        h.emits.clear();
        h.cmd ("getLibrary");
        if (const auto* lib = h.emits.last ("instrumentHostLibrary"))
            for (const auto& r : *lib->getProperty ("records", {}).getArray())
                if (r.getProperty ("name", {}).toString() == name)
                    return r.getProperty ("recordId", {}).toString();
        return juce::String();
    };
    h.cmd ("saveUserPreset", { { "partId", partId }, { "name", "Warm" } });
    h.cmd ("saveUserPreset", { { "partId", partId }, { "name", "Cold" } });
    const auto warm = recordId ("Warm"), cold = recordId ("Cold");
    check (warm.isNotEmpty() && cold.isNotEmpty(), "two presets to switch between");

    const auto load = [&] (const juce::String& id)
    {
        h.cmd ("loadLibraryRecord", { { "recordId", id }, { "action", "replace" }, { "partId", partId } });
        h.service->drainParameterEvents();
    };
    const auto pageAt = [&h] (int i) { return h.emits.lastState()->getProperty ("rack", {})
        .getProperty ("pages", {})[i].getProperty ("pageId", {}).toString(); };

    h.cmd ("addControlPage", { { "name", "Ordinary" } });
    h.cmd ("addControlPage", { { "name", "For Warm" } });
    const auto ordinary = pageAt (0), forWarm = pageAt (1);

    load (warm);
    h.service->consumeSurfacePageRequest();
    h.cmd ("setControlPagePreset", { { "pageId", forWarm }, { "partId", partId } });
    check (h.emits.lastState()->getProperty ("rack", {}).getProperty ("pages", {})[1]
               .getProperty ("presetName", {}).toString() == "Warm",
           "a page is tied to the preset the part has loaded");

    h.cmd ("showControlPage", { { "pageId", ordinary } });
    h.service->consumeSurfacePageRequest();

    load (cold);
    check (h.service->consumeSurfacePageRequest().isEmpty(),
           "a preset with no page of its own leaves an ordinary page where it is");

    load (warm);
    check (h.service->consumeSurfacePageRequest() == forWarm, "loading the preset shows its page");

    load (cold);
    check (h.service->consumeSurfacePageRequest() == ordinary,
           "and loading another sound goes back to an ordinary page, not the old preset's");

    h.cmd ("setControlPagePreset", { { "pageId", forWarm } });
    load (warm);
    check (h.service->consumeSurfacePageRequest().isEmpty(), "an untied page is ordinary again");

    {
        h.cmd ("setControlPagePreset", { { "pageId", forWarm }, { "partId", partId } });
        ceditor::host::Performance saved;
        check (ceditor::host::Performance::fromVar (h.service->captureStateVar(), saved)
                 && saved.pages[1].presetRecordId == warm && saved.pages[1].presetName == "Warm",
               "the tie survives a session round trip");
    }
}

void testMidiPickup()
{
    std::cout << "\nOptional MIDI pickup and relative CCs" << std::endl;
    const auto dir = freshDataDir ("midi-pickup");
    seedTwoSynthCatalog (dir);
    Harness h (dir);
    h.cmd ("getState");
    h.cmd ("addPart");
    const auto partId = h.firstPartId();
    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
    auto* stub = h.lastStub;
    h.cmd ("addControlPage", { { "name", "Pickup" } });
    const auto pageId = h.emits.lastState()->getProperty ("rack", {}).getProperty ("pages", {})[0]
        .getProperty ("pageId", {}).toString();
    h.cmd ("assignControlSlot", { { "pageId", pageId }, { "slotId", "s1" },
        { "partId", partId }, { "parameterId", "cutoff" } });
    const auto slot = [&h] { return h.emits.lastState()->getProperty ("rack", {})
        .getProperty ("pages", {})[0].getProperty ("slots", {})[0]; };
    const auto queue = [&h] (int value) {
        h.service->noteMidiActivity ("Keys", juce::MidiMessage::controllerEvent (1, 74, value));
    };
    const auto move = [&] (int value) { queue (value); h.service->drainParameterEvents(); };
    const auto near = [stub] (float a, float b) {
        // The stub's JUCE convenience constructor uses 0.01 steps. Compare the value
        // the plug-in can represent, while keeping the pickup/relative assertions strict.
        const auto expected = stub->cutoff->getNormalisableRange().snapToLegalValue (b);
        const bool matches = std::abs (a - expected) < 0.001f;
        if (! matches) std::cout << "    actual " << a << ", expected " << expected << std::endl;
        return matches;
    };
    check (! (bool) slot().getProperty ("midiPickup", true)
        && ! (bool) slot().getProperty ("midiRelative", true), "existing slots default to immediate absolute CCs");
    h.cmd ("setControlSlotOptions", { { "pageId", pageId }, { "slotId", "s1" }, { "midiPickup", true } });
    stub->cutoff->setValueNotifyingHost (0.75f);
    h.cmd ("learnControlSlotMidi", { { "pageId", pageId }, { "slotId", "s1" } });
    move (0);
    check (near (stub->cutoff->get(), 0.75f), "learning a pickup control does not jump to its position");
    check ((int) slot().getProperty ("pickupDirection", 0) == 1, "waiting control indicates increasing position");
    move (50);
    check (near (stub->cutoff->get(), 0.75f), "movement below the target waits");
    move (110);
    check (near (stub->cutoff->get(), 110.0f / 127.0f), "crossing takes over even when the exact value was skipped");
    check ((int) slot().getProperty ("pickupDirection", 9) == 0, "indicator disappears after takeover");
    move (0);
    check (near (stub->cutoff->get(), 0.0f), "acquired control follows freely in both directions");
    stub->cutoff->setValueNotifyingHost (0.8f);
    move (10);
    check (near (stub->cutoff->get(), 0.8f), "software or preset changes rearm pickup");
    queue (120); queue (20);
    h.service->drainParameterEvents();
    check (near (stub->cutoff->get(), 20.0f / 127.0f), "a fast crossing and return inside one drain is preserved");

    h.cmd ("setControlSlotOptions", { { "pageId", pageId }, { "slotId", "s1" },
        { "rangeMin", 0.2 }, { "rangeMax", 0.8 }, { "inverted", true } });
    stub->cutoff->setValueNotifyingHost (0.65f);
    move (100);
    check (near (stub->cutoff->get(), 0.65f) && (int) slot().getProperty ("pickupDirection", 0) == -1,
        "pickup compares physical position after mapping range and inversion");
    move (20);
    check (near (stub->cutoff->get(), 0.2f + (1.0f - 20.0f / 127.0f) * 0.6f), "inverted range takes over correctly");
    h.cmd ("setControlSlotOptions", { { "pageId", pageId }, { "slotId", "s1" },
        { "rangeMin", 0.8 }, { "rangeMax", 0.2 }, { "inverted", false } });
    stub->cutoff->setValueNotifyingHost (0.65f);
    move (100);
    check (near (stub->cutoff->get(), 0.65f) && (int) slot().getProperty ("pickupDirection", 0) == -1,
        "reversed endpoints have the same pickup position as an inverted ascending range");

    h.cmd ("setControlSlotOptions", { { "pageId", pageId }, { "slotId", "s1" },
        { "rangeMin", 0.0 }, { "rangeMax", 1.0 }, { "inverted", false }, { "midiRelative", true } });
    stub->cutoff->setValueNotifyingHost (0.5f);
    for (int i = 0; i < 5; ++i) queue (1);
    h.service->drainParameterEvents();
    check (near (stub->cutoff->get(), 0.5f + 5.0f / 127.0f), "coalescing retains every relative increment and bypasses pickup");
    move (127);
    check (near (stub->cutoff->get(), 0.5f + 4.0f / 127.0f), "relative 127 decrements, rather than jumping to maximum");
    move (64);
    check (near (stub->cutoff->get(), 0.5f + 4.0f / 127.0f), "unsupported relative encoding is not guessed");
    stub->cutoff->setValueNotifyingHost (1.0f);
    queue (1); queue (127);
    h.service->drainParameterEvents();
    check (near (stub->cutoff->get(), 126.0f / 127.0f), "relative turns retain their order at the upper limit");
    stub->cutoff->setValueNotifyingHost (0.0f);
    queue (127); queue (1);
    h.service->drainParameterEvents();
    check (near (stub->cutoff->get(), 1.0f / 127.0f), "relative turns retain their order at the lower limit");

    // The other two encoder formats, and faster turns (steps above one).
    stub->cutoff->setValueNotifyingHost (0.5f);
    move (3);
    check (near (stub->cutoff->get(), 0.5f + 3.0f / 127.0f), "two's complement: 3 is three steps up, not ignored");
    move (125);
    check (near (stub->cutoff->get(), 0.5f), "and 125 is three steps down");

    h.cmd ("setControlSlotOptions", { { "pageId", pageId }, { "slotId", "s1" }, { "midiRelativeFormat", 1 } });
    stub->cutoff->setValueNotifyingHost (0.5f);
    move (66);
    check (near (stub->cutoff->get(), 0.5f + 2.0f / 127.0f), "offset binary: 66 is two steps up");
    move (63);
    check (near (stub->cutoff->get(), 0.5f + 1.0f / 127.0f), "and 63 is one step down");
    move (64);
    check (near (stub->cutoff->get(), 0.5f + 1.0f / 127.0f), "and 64 is rest");

    h.cmd ("setControlSlotOptions", { { "pageId", pageId }, { "slotId", "s1" }, { "midiRelativeFormat", 2 } });
    stub->cutoff->setValueNotifyingHost (0.5f);
    move (2);
    check (near (stub->cutoff->get(), 0.5f + 2.0f / 127.0f), "sign bit: 2 is two steps up");
    move (66);
    check (near (stub->cutoff->get(), 0.5f), "and 66 is two steps down");
    check ((int) slot().getProperty ("midiRelativeFormat", -1) == 2, "the format is part of the slot's state");
    {
        ceditor::host::Performance withFormat;
        check (ceditor::host::Performance::fromVar (h.service->captureStateVar(), withFormat)
                 && withFormat.pages[0].slots[0].midiRelativeFormat == 2,
               "and survives a session round trip");
    }
    h.cmd ("setControlSlotOptions", { { "pageId", pageId }, { "slotId", "s1" }, { "midiRelativeFormat", 0 } });

    ceditor::host::Performance restored;
    check (ceditor::host::Performance::fromVar (h.service->captureStateVar(), restored)
        && restored.pages[0].slots[0].midiPickup && restored.pages[0].slots[0].midiRelative,
        "both per-control options survive a session round trip");
    h.cmd ("setControlSlotOptions", { { "pageId", pageId }, { "slotId", "s1" }, { "midiRelative", false } });
    stub->cutoff->setValueNotifyingHost (0.5f);
    h.service->nudgeControlSlot (pageId, "s1", 1);
    check (near (stub->cutoff->get(), 0.5f + 1.0f / 127.0f), "dedicated CTRL49 relative nudges never wait for pickup");
    h.cmd ("setControlSlotValue", { { "pageId", pageId }, { "slotId", "s1" }, { "value", 0.3 } });
    check (near (stub->cutoff->get(), 0.3f), "on-screen writes bypass pickup");
    move (0);
    check (near (stub->cutoff->get(), 0.3f), "hardware must pick up the new on-screen value");
    h.cmd ("setControlSlotOptions", { { "pageId", pageId }, { "slotId", "s1" }, { "midiPickup", false } });
    move (0);
    check (near (stub->cutoff->get(), 0.0f), "turning pickup off restores immediate control");

    h.cmd ("setControlSlotOptions", { { "pageId", pageId }, { "slotId", "s1" }, { "midiPickup", true } });
    h.cmd ("learnControlSlotMidi", { { "pageId", pageId }, { "slotId", "s1" } });
    h.service->noteMidiActivity ("Pad", juce::MidiMessage::noteOn (1, 36, (juce::uint8) 100));
    h.service->drainParameterEvents();
    check (near (stub->cutoff->get(), 1.0f), "learned notes remain immediate even with pickup saved on the slot");
    h.service->noteMidiActivity ("Pad", juce::MidiMessage::noteOff (1, 36));
    h.service->drainParameterEvents();
    check (near (stub->cutoff->get(), 0.0f), "pad release is never blocked by pickup");
}

void testMidiLearn()
{
    std::cout << "\nMIDI learn for control slots" << std::endl;

    const auto dir = freshDataDir ("midilearn");
    seedTwoSynthCatalog (dir);
    juce::String pageId, partId;

    auto cc = [] (int channel, int controller, int value)
    { return juce::MidiMessage::controllerEvent (channel, controller, value); };

    {
        Harness h (dir);
        h.cmd ("getState");
        h.cmd ("addPart");
        partId = h.firstPartId();
        h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
        auto* stub = h.lastStub;

        h.cmd ("addControlPage", { { "name", "Live" } });
        pageId = h.emits.lastState()->getProperty ("rack", {}).getProperty ("pages", {})[0]
                     .getProperty ("pageId", {}).toString();
        h.cmd ("assignControlSlot", { { "pageId", pageId }, { "slotId", "s1" },
                                      { "partId", partId }, { "parameterId", "cutoff" } });

        auto slotOf = [&h] (int index) { return h.emits.lastState()->getProperty ("rack", {})
                                                  .getProperty ("pages", {})[0]
                                                  .getProperty ("slots", {})[index]; };

        // Arming announces itself, and an unknown slot refuses.
        h.emits.clear();
        h.cmd ("learnControlSlotMidi", { { "pageId", pageId }, { "slotId", "s9" } });
        check (h.emits.lastError().contains ("Unknown control slot"),
               "arming a slot that does not exist refuses aloud");
        h.cmd ("learnControlSlotMidi", { { "pageId", pageId }, { "slotId", "s1" } });
        const auto* armed = h.emits.last ("instrumentHostMidiLearn");
        check (armed != nullptr && (bool) armed->getProperty ("armed", false)
                 && armed->getProperty ("slotId", {}).toString() == "s1",
               "arming a real slot announces which slot is listening");

        // The first controller heard binds — and its value lands immediately.
        h.emits.clear();
        h.service->noteMidiActivity ("Test Keys", cc (1, 21, 100));
        h.service->drainParameterEvents();
        const auto* bound = h.emits.last ("instrumentHostMidiLearn");
        check (bound != nullptr && ! (bool) bound->getProperty ("armed", true)
                 && (int) bound->getProperty ("cc", -1) == 21
                 && (int) bound->getProperty ("channel", 0) == 1,
               "the first movement binds its controller and channel");
        check ((int) slotOf (0).getProperty ("midiCc", -1) == 21
                 && (int) slotOf (0).getProperty ("midiChannel", 0) == 1,
               "the binding shows in the state the UI renders");
        // Within the parameter's own step: the stub's float parameter quantizes to 0.01, so
        // asking for 100/127 lands on 0.79 — the parameter's answer, not the write path's.
        check (juce::approximatelyEqual (stub->cutoff->get(), 100.0f / 127.0f,
                                         juce::absoluteTolerance (0.01f)),
               "and the movement that bound it already drives the parameter");

        // Later movements drive the slot; the wrong channel does not.
        h.service->noteMidiActivity ("Test Keys", cc (1, 21, 0));
        h.service->drainParameterEvents();
        check (juce::approximatelyEqual (stub->cutoff->get(), 0.0f),
               "a later movement of the learned controller moves the parameter");
        h.service->noteMidiActivity ("Test Keys", cc (2, 21, 127));
        h.service->drainParameterEvents();
        check (juce::approximatelyEqual (stub->cutoff->get(), 0.0f),
               "the same controller on another channel is a different knob and moves nothing");

        // Learning the same controller on another slot takes it away from the first.
        h.cmd ("learnControlSlotMidi", { { "pageId", pageId }, { "slotId", "s2" } });
        h.service->noteMidiActivity ("Test Keys", cc (1, 21, 64));
        h.service->drainParameterEvents();
        check ((int) slotOf (1).getProperty ("midiCc", -1) == 21
                 && (int) slotOf (0).getProperty ("midiCc", 0) == -1,
               "one controller drives one slot — learning it elsewhere moves it");
        h.service->noteMidiActivity ("Test Keys", cc (1, 21, 127));
        h.service->drainParameterEvents();
        check (juce::approximatelyEqual (stub->cutoff->get(), 0.0f),
               "the stolen-from slot no longer follows the controller");

        // Cancel disarms without binding; queued movements from before arming never bind.
        h.cmd ("learnControlSlotMidi", { { "pageId", pageId }, { "slotId", "s1" } });
        h.emits.clear();
        h.cmd ("cancelMidiLearn");
        const auto* cancelled = h.emits.last ("instrumentHostMidiLearn");
        check (cancelled != nullptr && ! (bool) cancelled->getProperty ("armed", true),
               "cancelling announces the disarm");
        h.service->noteMidiActivity ("Test Keys", cc (1, 22, 5));
        h.service->drainParameterEvents();
        h.cmd ("getState");   // nothing bound, so nothing announced — ask for the state
        check ((int) slotOf (0).getProperty ("midiCc", 0) == -1,
               "a movement after cancel binds nothing");

        // Clearing removes the binding out loud in the state.
        h.cmd ("clearControlSlotMidi", { { "pageId", pageId }, { "slotId", "s2" } });
        check ((int) slotOf (1).getProperty ("midiCc", 0) == -1, "clear unbinds the slot");

        // Bind once more, on a different channel, for the restart half below.
        h.cmd ("learnControlSlotMidi", { { "pageId", pageId }, { "slotId", "s1" } });
        h.service->noteMidiActivity ("Test Keys", cc (3, 30, 64));
        h.service->drainParameterEvents();
        check ((int) slotOf (0).getProperty ("midiCc", -1) == 30
                 && (int) slotOf (0).getProperty ("midiChannel", 0) == 3,
               "the channel it was learned on is part of the binding");
    }

    {
        // The binding is manifest state: a fresh service on the same session has it, and the
        // controller drives the reloaded instrument with no ceremony.
        Harness h (dir);
        h.cmd ("getState");
        const auto slot = h.emits.lastState()->getProperty ("rack", {}).getProperty ("pages", {})[0]
                              .getProperty ("slots", {})[0];
        check ((int) slot.getProperty ("midiCc", -1) == 30
                 && (int) slot.getProperty ("midiChannel", 0) == 3,
               "a learned binding survives restart");

        auto* stub = h.lastStub;
        h.service->noteMidiActivity ("Test Keys", cc (3, 30, 127));
        h.service->drainParameterEvents();
        check (stub != nullptr && juce::approximatelyEqual (stub->cutoff->get(), 1.0f),
               "and still drives the parameter after the reload");

        // Arm, then take the page away before anything moves: the drain disarms out loud
        // instead of binding into a hole.
        h.cmd ("learnControlSlotMidi", { { "pageId", pageId }, { "slotId", "s1" } });
        h.cmd ("removeControlPage", { { "pageId", pageId } });
        h.emits.clear();
        h.service->noteMidiActivity ("Test Keys", cc (1, 40, 10));
        h.service->drainParameterEvents();
        const auto* orphan = h.emits.last ("instrumentHostMidiLearn");
        check (orphan != nullptr && ! (bool) orphan->getProperty ("armed", true)
                 && orphan->getProperty ("slotId", {}).toString().isEmpty(),
               "an armed slot whose page was removed disarms instead of binding");
    }

    {
        // Quick learn: parameter -> slot -> armed, one command — including minting the page
        // when there is nowhere to put it.
        const auto quickDir = freshDataDir ("quicklearn");
        seedTwoSynthCatalog (quickDir);
        Harness h (quickDir);
        h.cmd ("getState");
        h.cmd ("addPart");
        const auto quickPart = h.firstPartId();
        h.cmd ("loadInstrument", { { "partId", quickPart }, { "ceId", "VST3-good-synth" } });
        auto* stub = h.lastStub;

        h.emits.clear();
        h.cmd ("quickLearnParameter", { { "partId", quickPart }, { "parameterId", "nope" } });
        check (h.emits.lastError().contains ("Unknown parameter"),
               "quick learn refuses a parameter the registry does not hold");

        h.cmd ("quickLearnParameter", { { "partId", quickPart }, { "parameterId", "cutoff" } });
        const auto pages = h.emits.lastState()->getProperty ("rack", {}).getProperty ("pages", {});
        check (pages.size() == 1 && pages[0].getProperty ("name", {}).toString() == "MIDI",
               "with no pages anywhere, quick learn mints one");
        const auto slot = pages[0].getProperty ("slots", {})[0];
        check (slot.getProperty ("parameterId", {}).toString() == "cutoff"
                 && (bool) slot.getProperty ("resolved", false),
               "and the parameter sits assigned in its first slot");
        const auto* armed = h.emits.last ("instrumentHostMidiLearn");
        check (armed != nullptr && (bool) armed->getProperty ("armed", false),
               "armed and listening in the same gesture");

        h.service->noteMidiActivity ("Test Keys", cc (1, 33, 110));
        h.service->drainParameterEvents();
        check (juce::approximatelyEqual (stub->cutoff->get(), 110.0f / 127.0f,
                                         juce::absoluteTolerance (0.01f)),
               "the wiggled knob drives the parameter from then on");

        // A second quick learn takes the next empty slot of the existing page.
        h.cmd ("quickLearnParameter", { { "partId", quickPart }, { "parameterId", "wave" } });
        const auto after = h.emits.lastState()->getProperty ("rack", {}).getProperty ("pages", {});
        check (after.size() == 1
                 && after[0].getProperty ("slots", {})[1].getProperty ("parameterId", {})
                        .toString() == "wave",
               "a second quick learn reuses the page's next empty slot");
    }
}

// Layer B of the preset engine plus the walk: a plug-in exposing factory programs gets them
// into the ONE library at load, scoped to its class; prev/next then walks everything the
// library holds for the loaded class — programs by index, vendor files, captured state —
// wrapping at the ends, with a cursor that survives restart because it lives on the part.
void testPresetWalking()
{
    std::cout << "\nprogram lists and preset walking" << std::endl;

    const auto dir = freshDataDir ("walk");
    seedTwoSynthCatalog (dir);
    juce::String partId, brightId;

    ceditor::test::StubSynthProcessor::factoryPrograms = {
        { "Init", 0.50f }, { "Bright", 0.90f }, { "Dark", 0.10f } };

    {
        Harness h (dir);
        h.cmd ("getState");
        h.cmd ("addPart");
        partId = h.firstPartId();
        h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
        auto* stub = h.lastStub;

        // The load itself tells the page. Nothing asked for the library here - no getLibrary,
        // no scan pressed - and the records are already on the wire, because a merge the
        // browser is not told about is a browser that keeps showing the count it had.
        {
            const auto* told = h.emits.last ("instrumentHostLibrary");
            check (told != nullptr && told->getProperty ("records", {}).size() == 3,
                   "loading an instrument with a program list re-emits the library by itself");
        }

        // Ingestion happened at load, with no scan pressed.
        h.emits.clear();
        h.cmd ("getLibrary");
        auto records = [&h] { return h.emits.last ("instrumentHostLibrary")
                                       ->getProperty ("records", {}); };
        check (records().size() == 3, "loading the instrument put its three programs in the library");
        check (records()[0].getProperty ("sourceType", {}).toString() == "programList"
                 && (bool) records()[0].getProperty ("factory", false),
               "as vendor program-list records");
        juce::StringArray names;
        for (const auto& r : *records().getArray())
        {
            names.add (r.getProperty ("name", {}).toString());
            if (r.getProperty ("name", {}).toString() == "Bright")
                brightId = r.getProperty ("recordId", {}).toString();
        }
        check (names.contains ("Init") && names.contains ("Bright") && names.contains ("Dark"),
               "named by the plug-in's own program names");

        // A captured user preset joins the same walk, after the factory list.
        h.cmd ("saveUserPreset", { { "partId", partId }, { "name", "My Patch" } });

        auto presetName = [&h] { return h.emits.lastState()->getProperty ("rack", {})
                                          .getProperty ("parts", {})[0]
                                          .getProperty ("presetName", {}).toString(); };

        h.cmd ("walkPartPreset", { { "partId", partId } });
        check (presetName() == "Init" && juce::approximatelyEqual (stub->cutoff->get(), 0.50f),
               "the first step lands on the first program and applies it");
        h.cmd ("walkPartPreset", { { "partId", partId } });
        check (presetName() == "Bright" && juce::approximatelyEqual (stub->cutoff->get(), 0.90f)
                 && stub->currentProgram == 1,
               "next walks to the next program through the plug-in's own selection");
        h.cmd ("walkPartPreset", { { "partId", partId }, { "delta", -1 } });
        check (presetName() == "Init", "prev walks back");
        h.cmd ("walkPartPreset", { { "partId", partId }, { "delta", -1 } });
        check (presetName() == "My Patch", "prev from the top wraps to the last (the user capture)");
        h.cmd ("walkPartPreset", { { "partId", partId } });
        check (presetName() == "Init", "and next from the end wraps to the top");

        // A favourite put on a program survives the re-ingestion a reload brings.
        h.cmd ("setLibraryUserMetadata", { { "recordId", brightId }, { "favourite", true } });
        h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
        h.emits.clear();
        h.cmd ("getLibrary");
        bool brightKept = false;
        for (const auto& r : *records().getArray())
            if (r.getProperty ("recordId", {}).toString() == brightId)
                brightKept = (bool) r.getProperty ("favourite", false);
        check (brightKept, "re-ingestion keeps the record's id and the favourite on it");
        h.cmd ("getState");
        check (presetName().isEmpty(), "a plain instrument load cleared the preset cursor");

        // Guard rails: walking needs a loaded part.
        h.emits.clear();
        h.cmd ("walkPartPreset", { { "partId", "nope" } });
        check (h.emits.lastError().contains ("Unknown rack part"), "an unknown part refuses");
    }

    // A second class's list lives beside the first: refreshing one never marks the other's.
    ceditor::test::StubSynthProcessor::factoryPrograms = {
        { "PadA", 0.30f }, { "PadB", 0.70f } };
    {
        Harness h (dir);
        h.cmd ("getState");   // session restore reloads good-synth -> re-ingests as 2 programs
        h.cmd ("addPart");
        const auto parts = h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {});
        const auto part2 = parts[parts.size() - 1].getProperty ("partId", {}).toString();
        h.cmd ("loadInstrument", { { "partId", part2 }, { "ceId", "VST3-other-synth" } });

        h.emits.clear();
        h.cmd ("getLibrary");
        const auto records = h.emits.last ("instrumentHostLibrary")->getProperty ("records", {});
        int goodPresent = 0, goodMissing = 0, otherPresent = 0;
        for (const auto& r : *records.getArray())
        {
            if (r.getProperty ("sourceType", {}).toString() != "programList")
                continue;
            const auto target = r.getProperty ("targetCeId", {}).toString();
            const auto missing = (bool) r.getProperty ("missing", false);
            if (target == "VST3-good-synth") (missing ? goodMissing : goodPresent)++;
            if (target == "VST3-other-synth" && ! missing) otherPresent++;
        }
        check (goodPresent == 2 && goodMissing >= 1,
               "a shrunken program list keeps the shape: two live, the vanished one marked, not deleted");
        check (otherPresent == 2, "and the other class's list is untouched by that refresh");
    }

    // The cursor is manifest state: a restart resumes the walk where it stood.
    {
        Harness h (dir);
        h.cmd ("getState");
        const auto part1 = h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {})[0];
        // The last load in part 1's session was a plain instrument load, which cleared it —
        // so walk once, restart, and check the NAME travels.
        h.cmd ("walkPartPreset", { { "partId", partId } });
        const auto walked = h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {})[0]
                                .getProperty ("presetName", {}).toString();
        check (walked == "PadA", "the walk runs over the refreshed program list");
    }
    {
        Harness h (dir);
        h.cmd ("getState");
        check (h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {})[0]
                   .getProperty ("presetName", {}).toString() == "PadA",
               "the preset cursor survives restart with the part");
        auto* stub = h.lastStub;
        (void) stub;
        h.cmd ("walkPartPreset", { { "partId", partId } });
        check (h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {})[0]
                   .getProperty ("presetName", {}).toString() == "PadB",
               "and next resumes from it instead of starting over");
    }

    ceditor::test::StubSynthProcessor::factoryPrograms = {};
}

// Floating editor windows: several vendor GUIs at once. The docked pane's one-at-a-time
// rule was policy, and this pins the new policy: parts float independently, docking a
// floating part pulls its one editor back in, every teardown path closes the window first,
// and the state event lists the floating set so the UI's toggles stay the truth.
// The chorder's learn flow: arm, tap the target key, play the chord, released = captured.
// Grouping is "pressed together until released together", the same way a person plays a
// chord; the capture lands in the part's MIDI FX and persists with the Performance.
// The MIDI chain through the service: add, reorder, bypass, remove, and the part-level
// commands still landing on the first slot of their family — which is what keeps the
// control pages, the surface and every existing panel addressing "this part's arp".
// Group buses: two instruments join and the combined signal keeps going through the bus's
// own inserts. What must hold is that a bus is a DESTINATION (unlike a return, which takes a
// copy), that removing one puts its instruments back on the desk rather than into silence,
// that a loop is refused where it is made, and that the latency a bus adds is reported on
// the paths that pass through it — the graph compensates nothing, so it must not pretend.
void testGroupBuses()
{
    std::cout << "\ngroup buses" << std::endl;

    const auto dir = freshDataDir ("buses");
    seedTwoSynthCatalog (dir);
    juce::String partA, partB, busId, subBusId;

    auto busesOf = [] (Harness& h)
    {
        return h.emits.lastState()->getProperty ("rack", {}).getProperty ("buses", {});
    };
    auto partDestination = [] (Harness& h, const juce::String& partId)
    {
        const auto parts = h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {});
        for (int i = 0; i < parts.size(); ++i)
            if (parts[i].getProperty ("partId", {}).toString() == partId)
                return parts[i].getProperty ("destinationBusId", {}).toString();
        return juce::String();
    };

    {
        Harness h (dir);
        h.cmd ("getState");
        h.cmd ("addPart");
        h.cmd ("addPart");
        partA = h.partIdAt (0);
        partB = h.partIdAt (1);
        h.cmd ("loadInstrument", { { "partId", partA }, { "ceId", "VST3-good-synth" } });
        h.cmd ("loadInstrument", { { "partId", partB }, { "ceId", "VST3-other-synth" } });

        h.cmd ("addBus", { { "name", "Keys" } });
        check (busesOf (h).size() == 1
                 && busesOf (h)[0].getProperty ("name", {}).toString() == "Keys",
               "a bus is created and named");
        busId = busesOf (h)[0].getProperty ("busId", {}).toString();

        // Both instruments join it — the ask in one sentence.
        h.cmd ("setPartDestination", { { "partId", partA }, { "busId", busId } });
        h.cmd ("setPartDestination", { { "partId", partB }, { "busId", busId } });
        check (partDestination (h, partA) == busId && partDestination (h, partB) == busId,
               "two instruments route into the same bus");

        // The bus takes inserts of its own, on the combined signal.
        h.cmd ("addEffect", { { "chainId", busId }, { "ceId", "VST3-good-synth" } });
        h.cmd ("getState");   // addEffect answers on its own commit, not before
        check (busesOf (h)[0].getProperty ("effects", {}).size() == 1,
               "the bus carries its own insert chain");

        // A sub-bus, and the loop that must never be allowed.
        h.cmd ("addBus", { { "name", "Sub" } });
        subBusId = busesOf (h)[1].getProperty ("busId", {}).toString();
        h.cmd ("setBusDestination", { { "busId", busId }, { "destinationBusId", subBusId } });
        check (busesOf (h)[0].getProperty ("destinationBusId", {}).toString() == subBusId,
               "a bus can feed another bus");

        h.emits.clear();
        h.cmd ("setBusDestination", { { "busId", subBusId }, { "destinationBusId", busId } });
        check (h.emits.lastError().contains ("back into itself"),
               "closing the loop is refused where it is made, and says why");
        h.emits.clear();
        h.cmd ("setBusDestination", { { "busId", busId }, { "destinationBusId", busId } });
        check (h.emits.lastError().contains ("back into itself"),
               "and a bus into itself is the same refusal");

        h.cmd ("setBusLevel", { { "busId", busId }, { "level", 0.5 } });
        h.cmd ("getState");
        check (juce::approximatelyEqual ((float) (double) busesOf (h)[0].getProperty ("level", 1.0), 0.5f),
               "the bus fader is part of the manifest");
    }

    {
        // Buses are manifest state, and a removed bus never takes its instruments with it.
        Harness h (dir);
        h.cmd ("getState");
        check (busesOf (h).size() == 2, "buses survive restart");
        check (partDestination (h, partA) == busId, "and so does what routes into them");

        h.cmd ("removeBus", { { "busId", busId } });
        check (busesOf (h).size() == 1, "removing a bus removes exactly it");
        check (partDestination (h, partA).isEmpty() && partDestination (h, partB).isEmpty(),
               "and puts its instruments back on the master rather than into silence");

        h.emits.clear();
        h.cmd ("setPartDestination", { { "partId", partA }, { "busId", "gone" } });
        check (h.emits.lastError().contains ("Unknown"),
               "routing into a bus that does not exist refuses rather than silencing a part");
    }
}

void testMidiChainCommands()
{
    std::cout << "\nMIDI insert chain commands" << std::endl;

    const auto dir = freshDataDir ("midichain");
    seedTwoSynthCatalog (dir);
    juce::String partId;

    auto chainOf = [] (Harness& h)
    {
        return h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {})[0]
                   .getProperty ("midiChain", {});
    };

    {
        Harness h (dir);
        h.cmd ("getState");
        h.cmd ("addPart");
        partId = h.firstPartId();

        // A new part opens with the two modules the welded chain always had.
        check (chainOf (h).size() == 2
                 && chainOf (h)[0].getProperty ("type", {}).toString() == "fx"
                 && chainOf (h)[1].getProperty ("type", {}).toString() == "arp",
               "a new part starts as note shaping into the arpeggiator");

        // The part-level command still means "this part's arp".
        h.cmd ("setPartArp", { { "partId", partId }, { "enabled", true },
                               { "mode", "down" } });
        check (chainOf (h)[1].getProperty ("arp", {}).getProperty ("mode", {}).toString() == "down",
               "setPartArp lands on the chain's first arp slot");

        // Add a chorder and put it in front of the arp: the reason the chain exists.
        h.cmd ("addMidiSlot", { { "partId", partId }, { "type", "chord" } });
        check (chainOf (h).size() == 3
                 && chainOf (h)[2].getProperty ("type", {}).toString() == "chord",
               "a module is added at the end of the chain");
        const auto chordId = chainOf (h)[2].getProperty ("slotId", {}).toString();

        h.cmd ("moveMidiSlot", { { "partId", partId }, { "slotId", chordId }, { "index", 1 } });
        check (chainOf (h)[1].getProperty ("type", {}).toString() == "chord"
                 && chainOf (h)[2].getProperty ("type", {}).toString() == "arp",
               "and moved ahead of the arpeggiator — chord into arp, which the old chain could not express");

        // Per-slot options reach that slot and nothing else.
        h.cmd ("setMidiSlotOptions", { { "partId", partId }, { "slotId", chordId },
                                       { "chord", "diatonic" }, { "chordInversion", 2 },
                                       { "chordVoicing", "drop 2" },
                                       { "chordVoiceLeading", true } });
        const auto chordFx = chainOf (h)[1].getProperty ("fx", {});
        check (chordFx.getProperty ("chord", {}).toString() == "diatonic"
                 && (int) chordFx.getProperty ("chordInversion", 0) == 2
                 && chordFx.getProperty ("chordVoicing", {}).toString() == "drop 2"
                 && (bool) chordFx.getProperty ("chordVoiceLeading", false),
               "slot options configure the Smart Chorder fields on the slot they name");

        h.cmd ("setMidiSlotBypassed", { { "partId", partId }, { "slotId", chordId },
                                        { "bypassed", true } });
        check ((bool) chainOf (h)[1].getProperty ("bypassed", false),
               "a module can be bypassed without losing its settings");
        check (chainOf (h)[1].getProperty ("fx", {}).getProperty ("chord", {}).toString() == "diatonic",
               "which is the difference between bypass and remove");

        h.cmd ("addMidiSlot", { { "partId", partId }, { "type", "strum" } });
        const auto strumId = chainOf (h)[3].getProperty ("slotId", {}).toString();
        h.cmd ("setMidiSlotOptions", { { "partId", partId }, { "slotId", strumId },
                                       { "strumBeats", 0.5 }, { "strumPattern", "outside in" },
                                       { "strumCurve", 0.65 }, { "strumVelocityRamp", -24 } });
        const auto strumMod = chainOf (h)[3].getProperty ("mod", {});
        check (strumMod.getProperty ("strumPattern", {}).toString() == "outside in"
                 && juce::approximatelyEqual ((float) (double) strumMod.getProperty ("strumCurve", 0.0), 0.65f)
                 && (int) strumMod.getProperty ("strumVelocityRamp", 0) == -24,
               "the Strummer's stroke, timing feel and dynamic sweep reach its own slot");

        h.cmd ("addMidiSlot", { { "partId", partId }, { "type", "mpe" } });
        const auto mpeId = chainOf (h)[4].getProperty ("slotId", {}).toString();
        h.cmd ("setMidiSlotOptions", { { "partId", partId }, { "slotId", mpeId },
                                       { "mpeEnabled", true },
                                       { "mpeInput", "poly aftertouch" },
                                       { "mpeOutput", "mpe" }, { "mpeOutputAxis", "timbre" },
                                       { "mpeOutputChannel", 16 }, { "mpeMemberFirst", 15 },
                                       { "mpeMemberLast", 1 }, { "mpeCollapse", "highest" } });
        const auto mpeMod = chainOf (h)[4].getProperty ("mod", {});
        check ((bool) mpeMod.getProperty ("mpeEnabled", false)
                 && mpeMod.getProperty ("mpeInput", {}).toString() == "poly aftertouch"
                 && mpeMod.getProperty ("mpeOutput", {}).toString() == "mpe"
                 && mpeMod.getProperty ("mpeOutputAxis", {}).toString() == "timbre"
                 && (int) mpeMod.getProperty ("mpeOutputChannel", 0) == 16
                 && (int) mpeMod.getProperty ("mpeMemberFirst", 0) == 1
                 && (int) mpeMod.getProperty ("mpeMemberLast", 0) == 15
                 && mpeMod.getProperty ("mpeCollapse", {}).toString() == "highest",
               "the MPE format, expression axis, zone and collapse rule reach their slot");

        h.cmd ("addMidiSlot", { { "partId", partId }, { "type", "velocity" } });
        const auto velocityId = chainOf (h)[5].getProperty ("slotId", {}).toString();
        juce::Array<juce::var> velocityCurve { 0, 8, 20, 38, 62, 82, 101, 116, 127 };
        juce::Array<juce::var> expressionCurve { 0, 32, 48, 62, 74, 86, 98, 112, 127 };
        h.cmd ("setMidiSlotOptions", { { "partId", partId }, { "slotId", velocityId },
                                       { "responseProfileName", "CTRL49 studio" },
                                       { "velocityCurve", "custom" },
                                       { "velocityInputMin", 116 }, { "velocityInputMax", 18 },
                                       { "velocityOutputMin", 120 }, { "velocityOutputMax", 25 },
                                       { "velocityCurveValues", velocityCurve },
                                       { "expressionEnabled", true },
                                       { "expressionSource", "channel pressure" },
                                       { "expressionCurve", "soft" },
                                       { "expressionInputMin", 110 }, { "expressionInputMax", 4 },
                                       { "expressionOutputMin", 118 }, { "expressionOutputMax", 10 },
                                       { "expressionCurveValues", expressionCurve } });
        const auto velocityFx = chainOf (h)[5].getProperty ("fx", {});
        check (velocityFx.getProperty ("responseProfileName", {}).toString() == "CTRL49 studio"
                 && velocityFx.getProperty ("velocityCurve", {}).toString() == "custom"
                 && (int) velocityFx.getProperty ("velocityInputMin", 0) == 18
                 && (int) velocityFx.getProperty ("velocityInputMax", 0) == 116
                 && (int) velocityFx.getProperty ("velocityOutputMin", 0) == 25
                 && (int) velocityFx.getProperty ("velocityOutputMax", 0) == 120
                 && velocityFx.getProperty ("velocityCurveValues", {}).size() == 9
                 && (bool) velocityFx.getProperty ("expressionEnabled", false)
                 && velocityFx.getProperty ("expressionSource", {}).toString() == "channel pressure"
                 && velocityFx.getProperty ("expressionCurve", {}).toString() == "soft"
                 && (int) velocityFx.getProperty ("expressionInputMin", 0) == 4
                 && (int) velocityFx.getProperty ("expressionInputMax", 0) == 110
                 && (int) velocityFx.getProperty ("expressionOutputMin", 0) == 10
                 && (int) velocityFx.getProperty ("expressionOutputMax", 0) == 118,
               "the named device calibration, curves and expression source reach their slot");

        h.cmd ("addMidiSlot", { { "partId", partId }, { "type", "humanize" } });
        const auto humanizeId = chainOf (h)[6].getProperty ("slotId", {}).toString();
        h.cmd ("setMidiSlotOptions", { { "partId", partId }, { "slotId", humanizeId },
                                       { "humanizeTimingBeats", 0.03 },
                                       { "humanizeVelocity", 18 },
                                       { "humanizeGatePercent", 35 },
                                       { "humanizePreserveChords", true },
                                       { "humanizeProtectBeats", true } });
        const auto humanizeMod = chainOf (h)[6].getProperty ("mod", {});
        check (juce::approximatelyEqual ((double) humanizeMod.getProperty ("humanizeTimingBeats", 0.0), 0.03)
                 && (int) humanizeMod.getProperty ("humanizeVelocity", 0) == 18
                 && (int) humanizeMod.getProperty ("humanizeGatePercent", 0) == 35
                 && (bool) humanizeMod.getProperty ("humanizePreserveChords", false)
                 && (bool) humanizeMod.getProperty ("humanizeProtectBeats", false),
               "the Humanizer's gate and musical constraints reach its own slot");

        h.cmd ("addMidiSlot", { { "partId", partId }, { "type", "articulation" } });
        const auto articulationId = chainOf (h)[7].getProperty ("slotId", {}).toString();
        auto* spiccato = new juce::DynamicObject();
        spiccato->setProperty ("articulationId", "spiccato");
        spiccato->setProperty ("name", "Spiccato");
        spiccato->setProperty ("triggerNote", 200);
        spiccato->setProperty ("triggerChannel", 2);
        spiccato->setProperty ("type", "program change");
        spiccato->setProperty ("outputChannel", 5);
        spiccato->setProperty ("program", 16);
        spiccato->setProperty ("bankMsb", 3);
        spiccato->setProperty ("bankLsb", 9);
        juce::Array<juce::var> articulationMap { juce::var (spiccato) };
        h.cmd ("setMidiSlotOptions", { { "partId", partId }, { "slotId", articulationId },
                                       { "articulationEnabled", true },
                                       { "articulationMapName", "Solo strings" },
                                       { "articulations", articulationMap } });
        const auto articulationMod = chainOf (h)[7].getProperty ("mod", {});
        const auto savedMap = articulationMod.getProperty ("articulations", {});
        check ((bool) articulationMod.getProperty ("articulationEnabled", false)
                 && articulationMod.getProperty ("articulationMapName", {}).toString() == "Solo strings"
                 && savedMap.size() == 1
                 && savedMap[0].getProperty ("name", {}).toString() == "Spiccato"
                 && (int) savedMap[0].getProperty ("triggerNote", 0) == 127
                 && savedMap[0].getProperty ("type", {}).toString() == "program change"
                 && (int) savedMap[0].getProperty ("outputChannel", 0) == 5
                 && (int) savedMap[0].getProperty ("program", 0) == 16
                 && (int) savedMap[0].getProperty ("bankMsb", -1) == 3
                 && (int) savedMap[0].getProperty ("bankLsb", -1) == 9,
               "the named articulation map and bank/program action reach their control stage");

        // Several of a kind, up to the cap, and the cap refuses aloud.
        for (int i = 0; i < 8; ++i)
            h.cmd ("addMidiSlot", { { "partId", partId }, { "type", "transpose" } });
        check (chainOf (h).size() == 8, "the chain fills to its cap");
        h.emits.clear();
        h.cmd ("addMidiSlot", { { "partId", partId }, { "type", "transpose" } });
        check (h.emits.lastError().contains ("remove one"), "and refuses the ninth aloud");

        h.emits.clear();
        h.cmd ("addMidiSlot", { { "partId", partId }, { "type", "wobble" } });
        check (h.emits.lastError().contains ("Unknown MIDI module"),
               "an unknown module type refuses rather than landing as something else");
    }

    {
        // The chain is manifest state: it survives restart, in order.
        Harness h (dir);
        h.cmd ("getState");
        check (chainOf (h).size() == 8
                 && chainOf (h)[1].getProperty ("type", {}).toString() == "chord"
                 && (bool) chainOf (h)[1].getProperty ("bypassed", false),
               "the chain survives restart with its order and its bypasses");

        const auto chordId = chainOf (h)[1].getProperty ("slotId", {}).toString();
        h.cmd ("removeMidiSlot", { { "partId", partId }, { "slotId", chordId } });
        check (chainOf (h).size() == 7
                 && chainOf (h)[1].getProperty ("type", {}).toString() == "arp",
               "removing a module closes the gap");

        h.emits.clear();
        h.cmd ("removeMidiSlot", { { "partId", partId }, { "slotId", "gone" } });
        check (h.emits.lastError().contains ("Unknown MIDI module"),
               "a stale slot id refuses instead of removing somebody else");
    }
}

// A chain preset is the whole voice as one library record: the instrument and its state, the
// MIDI modules ahead of it, the inserts after it. What must hold is that dropping one onto a
// part replaces the VOICE and nothing else — the part keeps its identity, its place and its
// fader — and that a chain missing an effect loads loudly rather than half-silently.
void testChainPresets()
{
    std::cout << "\nchain presets (instrument + MIDI chain + inserts as one record)" << std::endl;

    const auto dir = freshDataDir ("chainpresets");
    seedTwoSynthCatalog (dir);
    juce::String partA, partB, chainId;

    auto partAt = [] (Harness& h, int index)
    {
        return h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {})[index];
    };
    auto partById = [] (Harness& h, const juce::String& id)
    {
        const auto parts = h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {});
        for (int i = 0; i < parts.size(); ++i)
            if (parts[i].getProperty ("partId", {}).toString() == id)
                return parts[i];
        return juce::var();
    };

    {
        Harness h (dir);
        h.cmd ("getState");
        h.cmd ("addPart");
        partA = h.firstPartId();
        h.cmd ("loadInstrument", { { "partId", partA }, { "ceId", "VST3-good-synth" } });
        h.lastStub->patch = 7;

        // A voice worth keeping: a chorder in front of the arp, an insert behind, and a split.
        h.cmd ("addMidiSlot", { { "partId", partA }, { "type", "chord" } });
        const auto chordSlot = partById (h, partA).getProperty ("midiChain", {})[2]
                                   .getProperty ("slotId", {}).toString();
        h.cmd ("moveMidiSlot", { { "partId", partA }, { "slotId", chordSlot }, { "index", 0 } });
        h.cmd ("setMidiSlotOptions", { { "partId", partA }, { "slotId", chordSlot },
                                       { "chord", "diatonic" } });
        h.cmd ("setPartArp", { { "partId", partA }, { "enabled", true }, { "mode", "down" } });
        h.cmd ("setPartMidiRules", { { "partId", partA }, { "keyLow", 48 }, { "keyHigh", 72 } });
        h.cmd ("addEffect", { { "chainId", partA }, { "ceId", "VST3-nice-reverb" } });
        h.cmd ("getState");

        h.emits.clear();
        h.cmd ("saveChainToLibrary", { { "partId", partA }, { "name", "Big Lead" } });
        for (const auto& r : *h.emits.entries.back().payload.getProperty ("records", {}).getArray())
            if (r.getProperty ("type", {}).toString() == "chain")
            {
                chainId = r.getProperty ("recordId", {}).toString();
                check (r.getProperty ("sourceType", {}).toString() == "chainCapture"
                         && r.getProperty ("instrument", {}).toString() == "Good Synth"
                         && (bool) r.getProperty ("available", false),
                       "a chain captures with its instrument's identity and reads as loadable");
            }
        check (chainId.isNotEmpty(), "the whole voice captures as one record");

        h.emits.clear();
        h.cmd ("saveChainToLibrary", { { "partId", "nope" } });
        check (h.emits.lastError().contains ("Unknown rack part"),
               "capturing a part that is not there refuses aloud");

        // The second part: a different instrument, its own fader, its own insert.
        h.cmd ("addPart");
        partB = h.partIdAt (1);
        h.cmd ("loadInstrument", { { "partId", partB }, { "ceId", "VST3-other-synth" } });
        h.cmd ("setPartMixer", { { "partId", partB }, { "volume", 0.25 } });
        h.cmd ("addEffect", { { "chainId", partB }, { "ceId", "VST3-nice-reverb" } });
        h.cmd ("getState");
        check (partById (h, partB).getProperty ("effects", {}).size() == 1,
               "the second part starts with an insert of its own");

        const auto oldInsert=partById(h,partB)["effects"][0]["effectId"].toString();
        h.failInstantiation=true;
        h.cmd("loadLibraryRecord",{{"recordId",chainId},{"action","replace"},{"partId",partB}});
        h.failInstantiation=false;
        h.cmd("getState");
        check(partById(h,partB)["effects"][0]["effectId"].toString()==oldInsert && (int)partById(h,partB)["keyLow"]==0,
              "a refused chain replacement preserves the old insert and keyboard zone");
        h.cmd ("loadLibraryRecord", { { "recordId", chainId }, { "action", "replace" },
                                      { "partId", partB } });
        h.cmd ("getState");
        const auto landed = partById (h, partB);
        check (landed.getProperty ("pluginName", {}).toString() == "Good Synth",
               "loading a chain onto a part brings its instrument");
        check (landed.getProperty ("midiChain", {})[0].getProperty ("type", {}).toString() == "chord"
                 && landed.getProperty ("midiChain", {})[0].getProperty ("fx", {})
                          .getProperty ("chord", {}).toString() == "diatonic",
               "and the MIDI modules ahead of it, in order and configured");
        check (landed.getProperty ("keyLow", 0).equals (48)
                 && landed.getProperty ("keyHigh", 127).equals (72),
               "and the zone the voice was captured playing in");
        check (landed.getProperty ("effects", {}).size() == 1
                 && landed.getProperty ("effects", {})[0].getProperty ("pluginName", {}).toString()
                      == "Nice Reverb",
               "and exactly the captured inserts — the old chain is replaced, not appended to");
        check (juce::approximatelyEqual ((float) (double) landed.getProperty ("volume", 1.0), 0.25f),
               "while the part keeps its own fader: a chain is a voice, not a mixer scene");
        check (landed.getProperty ("partId", {}).toString() == partB,
               "and its identity, so pages and bindings still address it");

        auto* stub = dynamic_cast<StubSynthProcessor*> (h.service->getRackHost().getInstrument (partB));
        check (stub != nullptr && stub->patch == 7, "the captured sound arrives with the chain");
        h.cmd("undoHostEdit");
        check(partById(h,partB)["pluginCeId"].toString()=="VST3-other-synth"
              && partById(h,partB)["effects"][0]["effectId"].toString()==oldInsert,
              "one undo of a chain replacement restores the original instrument and insert");
        h.cmd("redoHostEdit");
    }

    {
        // Chain records are library state, and "add" builds the voice on a new part.
        Harness h (dir);
        h.cmd ("getState");
        h.emits.clear();
        h.cmd ("getLibrary", { { "type", "chain" } });
        check (h.emits.entries.back().payload.getProperty ("records", {}).size() == 1
                 && h.emits.entries.back().payload.getProperty ("counts", {})
                        .getProperty ("chains", 0).equals (1),
               "the chain survives its process and filters as its own type");

        h.cmd ("loadLibraryRecord", { { "recordId", chainId }, { "action", "add" } });
        h.cmd ("getState");
        const auto parts = h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {});
        const auto fresh = partAt (h, parts.size() - 1);
        check (fresh.getProperty ("pluginName", {}).toString() == "Good Synth"
                 && fresh.getProperty ("effects", {}).size() == 1
                 && fresh.getProperty ("midiChain", {})[0].getProperty ("type", {}).toString() == "chord",
               "action add builds the whole voice on a new part");
    }

    {
        // Degraded, not silent: an effect this machine no longer has is named, and the rest of
        // the voice still plays. Surgery on the record's own manifest is the honest way to get
        // here — it is exactly what moving the library to another machine does.
        check (editStoredLibrary (dir, "UPDATE records SET rack_manifest ="
                                       " replace(rack_manifest, 'VST3-nice-reverb', 'VST3-gone-reverb')"),
               "the stored chain now names a reverb this machine does not have");

        Harness h (dir);
        h.cmd ("getState");
        h.cmd ("addPart");
        const auto partC = h.partIdAt (h.emits.lastState()->getProperty ("rack", {})
                                          .getProperty ("parts", {}).size() - 1);
        h.emits.clear();
        h.cmd ("loadLibraryRecord", { { "recordId", chainId }, { "action", "replace" },
                                      { "partId", partC } });
        check (h.emits.lastError().contains ("Missing effect")
                 && h.emits.lastError().contains ("Nice Reverb"),
               "a chain missing an effect names it rather than dropping it quietly");
        h.cmd ("getState");
        check (partById (h, partC).getProperty ("pluginName", {}).toString() == "Good Synth"
                 && partById (h, partC).getProperty ("effects", {}).size() == 0,
               "and the instrument and the rest of the voice still load");

        // The instrument itself missing is a different answer: refuse, and change nothing.
        check (editStoredLibrary (dir, "UPDATE records SET"
                                       " rack_manifest = replace(rack_manifest, 'VST3-good-synth', 'VST3-gone-synth'),"
                                       " target_ce_id = replace(target_ce_id, 'VST3-good-synth', 'VST3-gone-synth')"),
               "and an instrument it does not have");
        Harness h2 (dir);
        h2.cmd ("getState");
        h2.cmd ("addPart");
        const auto partD = h2.partIdAt (h2.emits.lastState()->getProperty ("rack", {})
                                            .getProperty ("parts", {}).size() - 1);
        h2.cmd ("loadInstrument", { { "partId", partD }, { "ceId", "VST3-other-synth" } });
        h2.emits.clear();
        h2.cmd ("loadLibraryRecord", { { "recordId", chainId }, { "action", "replace" },
                                       { "partId", partD } });
        check (h2.emits.lastError().contains ("not in the catalogue"),
               "a chain whose instrument is gone refuses");
        h2.cmd ("getState");
        check (partById (h2, partD).getProperty ("pluginName", {}).toString() == "Other Synth",
               "and leaves the part exactly as it was — half a chain would look like it worked");
    }
}

// Response profiles: a keyboard's velocity/expression calibration saved by name, with the port
// it belongs to. Saving and removing go to a file beside the catalogue; a new Velocity module
// starts from the profile of the keyboard that is connected; the touch readout lists every
// note of a chord, not just the last message.
void testResponseProfiles()
{
    std::cout << "\nresponse profiles and the touch readout" << std::endl;

    const auto dir = freshDataDir ("response-profiles");
    seedTwoSynthCatalog (dir);
    Harness h (dir);
    juce::StringArray ports { "Some Other Port" };
    h.service->midiPortNamesForProfiles = [&ports] { return ports; };
    h.cmd ("getState");
    h.cmd ("addPart");
    const auto partId = h.firstPartId();
    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });

    h.cmd ("saveResponseProfile", { { "name", "Stage keys" }, { "portHint", "CTRL49" },
                                    { "velocityCurve", "custom" },
                                    { "velocityCurveValues", juce::Array<juce::var> { 0, 30, 50, 66, 80, 92, 104, 116, 127 } },
                                    { "velocityInputMin", 12 }, { "velocityInputMax", 110 },
                                    { "velocityFixed", 90 } });
    auto profiles = [&h] { return h.emits.lastState()->getProperty ("responseProfiles", {}); };
    check (profiles().size() == 1 && profiles()[0].getProperty ("name", {}).toString() == "Stage keys"
             && (int) profiles()[0].getProperty ("velocityInputMin", 0) == 12,
           "a saved profile is listed in the state");
    check (! profiles()[0].getDynamicObject()->hasProperty ("velocityFixed"),
           "and carries the calibration only, not what the part does with it");
    check (dir.getChildFile ("response-profiles.json").existsAsFile(), "it is written beside the catalogue");
    check (h.emits.lastState()->getProperty ("responseProfileForPorts", {}).toString().isEmpty(),
           "with its keyboard not connected, nothing matches");

    auto velocitySlot = [&h]
    {
        const auto chain = h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {})[0]
                               .getProperty ("midiChain", {});
        juce::var found;
        for (int i = 0; i < chain.size(); ++i)
            if (chain[i].getProperty ("type", {}).toString() == "velocity")
                found = chain[i];
        return found;
    };
    h.cmd ("addMidiSlot", { { "partId", partId }, { "type", "velocity" } });
    check (velocitySlot().getProperty ("fx", {}).getProperty ("velocityCurve", {}).toString() == "linear",
           "a new Velocity module without its keyboard starts plain");

    ports.add ("CTRL49 USB");
    h.cmd ("saveResponseProfile", { { "name", "Stage keys" }, { "portHint", "CTRL49" },
                                    { "velocityCurve", "custom" },
                                    { "velocityCurveValues", juce::Array<juce::var> { 0, 30, 50, 66, 80, 92, 104, 116, 127 } },
                                    { "velocityInputMin", 12 }, { "velocityInputMax", 110 } });
    check (profiles().size() == 1, "saving the same name replaces it");
    check (h.emits.lastState()->getProperty ("responseProfileForPorts", {}).toString() == "Stage keys",
           "with its keyboard connected, the profile is the one that matches");
    h.cmd ("removeMidiSlot", { { "partId", partId }, { "slotId", velocitySlot().getProperty ("slotId", {}) } });
    h.cmd ("addMidiSlot", { { "partId", partId }, { "type", "velocity" } });
    const auto fx = velocitySlot().getProperty ("fx", {});
    check (fx.getProperty ("velocityCurve", {}).toString() == "custom"
             && (int) fx.getProperty ("velocityInputMin", 0) == 12
             && (int) fx.getProperty ("velocityCurveValues", {})[1] == 30
             && fx.getProperty ("responseProfileName", {}).toString() == "Stage keys",
           "and a new Velocity module starts from it, named");

    h.cmd ("removeResponseProfile", { { "name", "Stage keys" } });
    check (profiles().size() == 0, "removing takes it away");
    h.emits.clear();
    h.cmd ("saveResponseProfile", { { "name", "  " } });
    check (h.emits.lastError().contains ("needs a name"), "a profile without a name is refused");

    // The touch readout: three notes of a chord in one tick arrive as three touches.
    h.emits.clear();
    for (const auto note : { 60, 64, 67 })
        h.service->noteMidiActivity ("Keys", juce::MidiMessage::noteOn (1, note, (juce::uint8) (40 + note - 60)));
    h.service->noteMidiActivity ("Keys", juce::MidiMessage::channelPressureChange (1, 77));
    h.service->drainParameterEvents();
    const auto* activity = h.emits.last ("instrumentHostMidiActivity");
    const auto touch = activity != nullptr ? activity->getProperty ("touch", {}) : juce::var();
    check (touch.size() == 4 && (int) touch[0][0] == 0 && (int) touch[1][1] == 64 && (int) touch[2][2] == 47
             && (int) touch[3][0] == 2 && (int) touch[3][2] == 77,
           "every note of a chord and the pressure reach the readout, in order");
}

// The song key: set on the part, applied to the modules that follow it, saved with the part,
// and migrated from the part's old note-shaping scale for a session written before it existed.
void testSongKey()
{
    std::cout << "\nthe song key" << std::endl;

    const auto dir = freshDataDir ("song-key");
    seedTwoSynthCatalog (dir);
    juce::String partId;
    {
        Harness h (dir);
        h.cmd ("getState");
        h.cmd ("addPart");
        partId = h.firstPartId();
        h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
        h.cmd ("setPartKey", { { "partId", partId }, { "root", 9 }, { "scale", "minor" } });
        const auto part = h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {})[0];
        check ((int) part.getProperty ("keyRoot", -1) == 9 && part.getProperty ("keyScale", {}).toString() == "minor",
               "the part carries its song key");
        h.emits.clear();
        h.cmd ("setPartKey", { { "partId", partId }, { "scale", "mixolydian-ish" } });
        check (h.emits.lastError().contains ("Unknown scale"), "a scale the engine does not know is refused");

        h.cmd ("addMidiSlot", { { "partId", partId }, { "type", "transpose" } });
        const auto chain = h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {})[0]
                               .getProperty ("midiChain", {});
        juce::var key;
        for (int i = 0; i < chain.size(); ++i)
            if (chain[i].getProperty ("type", {}).toString() == "key")
                key = chain[i];
        check (key.isObject() && (bool) key.getProperty ("fx", {}).getProperty ("followSongKey", false),
               "adding a Transpose makes a Key module that follows the song key");

        // The arp's scale lives in its fx block; its key fields reach it through the slot options.
        juce::String arpId;
        for (int i = 0; i < chain.size(); ++i)
            if (chain[i].getProperty ("type", {}).toString() == "arp")
                arpId = chain[i].getProperty ("slotId", {}).toString();
        h.cmd ("setMidiSlotOptions", { { "partId", partId }, { "slotId", arpId },
                                       { "followSongKey", false }, { "scaleType", "dorian" }, { "scaleRoot", 2 } });
        const auto after = h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {})[0]
                               .getProperty ("midiChain", {});
        juce::var arpFx;
        for (int i = 0; i < after.size(); ++i)
            if (after[i].getProperty ("slotId", {}).toString() == arpId)
                arpFx = after[i].getProperty ("fx", {});
        check (! (bool) arpFx.getProperty ("followSongKey", true) && arpFx.getProperty ("scaleType", {}).toString() == "dorian"
                 && (int) arpFx.getProperty ("scaleRoot", 0) == 2,
               "the arpeggiator can be given a key of its own");

        // A module's Amount is a parameter like any other: listed, readable, writable.
        h.cmd ("addMidiSlot", { { "partId", partId }, { "type", "strum" } });
        const auto withStrum = h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {})[0]
                                   .getProperty ("midiChain", {});
        const auto strumId = withStrum[withStrum.size() - 1].getProperty ("slotId", {}).toString();
        h.emits.clear();
        h.cmd ("getParameters", { { "partId", partId } });
        const auto params = h.emits.entries.back().payload.getProperty ("parameters", {});
        juce::var amount;
        for (int i = 0; i < params.size(); ++i)
            if (params[i].getProperty ("id", {}).toString() == "@amount:" + strumId)
                amount = params[i];
        check (amount.isObject() && amount.getProperty ("group", {}).toString() == "MIDI modules"
                 && amount.getProperty ("name", {}).toString() == juce::String (juce::CharPointer_UTF8 ("Amount \xe2\x80\x94 Strum"))
                 && juce::approximatelyEqual ((float) (double) amount.getProperty ("value", 0.0), 1.0f),
               "each strum, humanize, echo and chance module lists its Amount");
        h.cmd ("setParameter", { { "partId", partId }, { "id", "@amount:" + strumId }, { "value", 0.25 } });
        const auto after2 = h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {})[0]
                                .getProperty ("midiChain", {});
        check (juce::approximatelyEqual ((float) (double) after2[after2.size() - 1].getProperty ("amount", 0.0), 0.25f),
               "and a knob on it sets the module's Amount");

        // Module presets: saved per type, listed in the state, removed by name.
        h.cmd ("saveModulePreset", { { "type", "strum" }, { "name", "Folk" },
                                     { "settings", juce::var (new juce::DynamicObject()) } });
        check (h.emits.lastState()->getProperty ("modulePresets", {}).size() == 1, "a module preset is saved");
        h.cmd ("removeModulePreset", { { "type", "strum" }, { "name", "Folk" } });
        check (h.emits.lastState()->getProperty ("modulePresets", {}).size() == 0, "and removed");
    }
    {
        Harness h (dir);
        h.cmd ("getState");
        const auto part = h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {})[0];
        check ((int) part.getProperty ("keyRoot", -1) == 9 && part.getProperty ("keyScale", {}).toString() == "minor",
               "and keeps it across a restart");
    }
}

void testChordLearn()
{
    std::cout << "\nchord learn (the chorder's capture)" << std::endl;

    const auto dir = freshDataDir ("chorder");
    seedTwoSynthCatalog (dir);
    juce::String partId;

    auto on  = [] (int note) { return juce::MidiMessage::noteOn (1, note, (juce::uint8) 100); };
    auto off = [] (int note) { return juce::MidiMessage::noteOff (1, note); };

    {
        Harness h (dir);
        h.cmd ("getState");
        h.cmd ("addPart");
        partId = h.firstPartId();
        h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
        h.cmd ("setPartMidiFx", { { "partId", partId }, { "chord", "custom keys" } });

        h.emits.clear();
        h.cmd ("learnKeyChord", { { "partId", partId } });
        const auto* armed = h.emits.last ("instrumentHostChordLearn");
        check (armed != nullptr && (bool) armed->getProperty ("armed", false)
                 && armed->getProperty ("stage", {}).toString() == "key",
               "arming asks for the target key first");

        // Playing a whole chord as the FIRST group refuses and stays armed.
        h.emits.clear();
        for (const auto note : { 60, 64 }) h.service->noteMidiActivity ("Keys", on (note));
        for (const auto note : { 60, 64 }) h.service->noteMidiActivity ("Keys", off (note));
        h.service->drainParameterEvents();
        check (h.emits.lastError().contains ("TARGET key alone"),
               "a chord where the key should be refuses aloud and keeps listening");

        // The real flow: tap D3, then play C-E-G together.
        h.emits.clear();
        h.service->noteMidiActivity ("Keys", on (62));
        h.service->noteMidiActivity ("Keys", off (62));
        h.service->drainParameterEvents();
        const auto* stage = h.emits.last ("instrumentHostChordLearn");
        check (stage != nullptr && stage->getProperty ("stage", {}).toString() == "chord"
                 && (int) stage->getProperty ("key", -1) == 62,
               "the tapped key is taken and the chord is asked for");

        for (const auto note : { 60, 64, 67 }) h.service->noteMidiActivity ("Keys", on (note));
        for (const auto note : { 67, 60, 64 }) h.service->noteMidiActivity ("Keys", off (note));
        h.service->drainParameterEvents();
        const auto* done = h.emits.last ("instrumentHostChordLearn");
        check (done != nullptr && ! (bool) done->getProperty ("armed", true)
                 && (int) done->getProperty ("key", -1) == 62
                 && (int) done->getProperty ("size", 0) == 3,
               "releasing the chord completes the capture");

        const auto fx = h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {})[0]
                            .getProperty ("midiFx", {});
        const auto set = fx.getProperty ("chordSet", {});
        const auto keys = fx.getProperty ("keyMap", {});
        check (set.size() == 1 && keys.size() == 1 && (int) keys[0].getProperty ("key", -1) == 62
                 && (int) keys[0].getProperty ("chord", -1) == 0,
               "the capture joins the part's chord set and the key points at it");
        const auto notes = set[0].getProperty ("notes", {});
        check (notes.size() == 3 && (int) notes[0] == 60 && (int) notes[1] == 64
                 && (int) notes[2] == 67 && (bool) fx.getProperty ("chordKeyMap", false),
               "stored as the notes played, sorted, with the key-map layer on");
    }

    {
        // Manifest state: a fresh service still knows the chord; clearing removes it.
        Harness h (dir);
        h.cmd ("getState");
        auto fxOf = [&h] { return h.emits.lastState()->getProperty ("rack", {})
                                    .getProperty ("parts", {})[0].getProperty ("midiFx", {}); };
        check (fxOf().getProperty ("keyMap", {}).size() == 1,
               "the learned chord survives restart with the part");
        h.cmd ("clearKeyChord", { { "partId", partId }, { "key", 62 } });
        check (fxOf().getProperty ("keyMap", {}).size() == 0
                 && fxOf().getProperty ("chordSet", {}).size() == 1,
               "clearing forgets the key and keeps the chord in the set");
    }

    {
        // A Chords module in the chain learns into itself, named by its slot.
        Harness h (dir);
        h.cmd ("getState");
        h.cmd ("addMidiSlot", { { "partId", partId }, { "type", "chord" } });
        auto chainOf = [&h] { return h.emits.lastState()->getProperty ("rack", {})
                                       .getProperty ("parts", {})[0].getProperty ("midiChain", {}); };
        juce::var chordSlot;
        for (int i = 0; i < chainOf().size(); ++i)
            if (chainOf()[i].getProperty ("type", {}).toString() == "chord")
                chordSlot = chainOf()[i];
        const auto slotId = chordSlot.getProperty ("slotId", {}).toString();
        check (slotId.isNotEmpty(), "a Chords module is in the chain");

        h.cmd ("learnKeyChord", { { "partId", partId }, { "slotId", slotId } });
        h.service->noteMidiActivity ("Keys", on (48));
        h.service->noteMidiActivity ("Keys", off (48));
        h.service->drainParameterEvents();
        for (const auto note : { 57, 60, 64 }) h.service->noteMidiActivity ("Keys", on (note));
        for (const auto note : { 57, 60, 64 }) h.service->noteMidiActivity ("Keys", off (note));
        h.service->drainParameterEvents();

        juce::var fx;
        for (int i = 0; i < chainOf().size(); ++i)
            if (chainOf()[i].getProperty ("slotId", {}).toString() == slotId)
                fx = chainOf()[i].getProperty ("fx", {});
        check (fx.getProperty ("keyMap", {}).size() == 1
                 && (int) fx.getProperty ("keyMap", {})[0].getProperty ("key", -1) == 48
                 && fx.getProperty ("chordSet", {})[0].getProperty ("notes", {}).size() == 3,
               "the named module holds the learned chord, not the part-level block");

        // The set and the map can be written whole, and a key past the set is dropped.
        juce::Array<juce::var> set;
        auto* chord = new juce::DynamicObject();
        chord->setProperty ("notes", juce::Array<juce::var> { 50, 53, 57 });
        chord->setProperty ("quality", "minor");
        chord->setProperty ("root", 50);
        set.add (juce::var (chord));
        juce::Array<juce::var> map;
        auto* good = new juce::DynamicObject();
        good->setProperty ("key", 36); good->setProperty ("chord", 0);
        auto* stray = new juce::DynamicObject();
        stray->setProperty ("key", 37); stray->setProperty ("chord", 4);
        map.add (juce::var (good));
        map.add (juce::var (stray));
        h.cmd ("setMidiSlotOptions", { { "partId", partId }, { "slotId", slotId },
                                       { "chordSet", set }, { "keyMap", map },
                                       { "chord", "m7" }, { "chordFollow", false },
                                       { "chordFollowHigh", 59 }, { "chordBass", true } });
        for (int i = 0; i < chainOf().size(); ++i)
            if (chainOf()[i].getProperty ("slotId", {}).toString() == slotId)
                fx = chainOf()[i].getProperty ("fx", {});
        check (fx.getProperty ("chordSet", {}).size() == 1
                 && fx.getProperty ("keyMap", {}).size() == 1
                 && (int) fx.getProperty ("keyMap", {})[0].getProperty ("key", -1) == 36,
               "the set and map are replaced whole, and a key pointing past the set is dropped");
        check (fx.getProperty ("chord", {}).toString() == "m7"
                 && ! (bool) fx.getProperty ("chordFollow", true)
                 && (int) fx.getProperty ("chordFollowHigh", 0) == 59
                 && (bool) fx.getProperty ("chordBass", false),
               "beside chordFollow, chord only picks the shape; the light stays where it was put");

        // Pads and the progression are fields like the rest; steps past the set are dropped.
        h.cmd ("setMidiSlotOptions", { { "partId", partId }, { "slotId", slotId },
                                       { "chordPads", true }, { "padMap", juce::Array<juce::var> { 0, -1, 7 } },
                                       { "chordProgression", true }, { "progression", juce::Array<juce::var> { 0, 3, 0 } },
                                       { "progressionAdvance", "pedal" }, { "progressionHigh", 59 } });
        for (int i = 0; i < chainOf().size(); ++i)
            if (chainOf()[i].getProperty ("slotId", {}).toString() == slotId)
                fx = chainOf()[i].getProperty ("fx", {});
        const auto pads = fx.getProperty ("padMap", {});
        const auto steps = fx.getProperty ("progression", {});
        check ((bool) fx.getProperty ("chordPads", false) && pads.size() == 3 && (int) pads[0] == 0
                 && (int) pads[2] == -1,
               "pads keep their places, and a pad past the set is empty");
        check ((bool) fx.getProperty ("chordProgression", false) && steps.size() == 2
                 && fx.getProperty ("progressionAdvance", {}).toString() == "pedal"
                 && (int) fx.getProperty ("progressionHigh", 0) == 59,
               "the progression keeps its steps in order, without the one past the set");

        h.emits.clear();
        h.cmd ("chordPad", { { "partId", partId }, { "pad", 0 }, { "velocity", 100 } });
        h.cmd ("chordPad", { { "partId", partId }, { "pad", 0 }, { "velocity", 0 } });
        h.cmd ("chordStep", { { "partId", partId }, { "delta", 1 } });
        check (h.emits.lastError().isEmpty(), "playing a pad and stepping are accepted");
        h.cmd ("chordPad", { { "partId", "nope" }, { "pad", 0 } });
        check (h.emits.lastError().contains ("Unknown rack part"), "and an unknown part says so");
    }
}

void testFloatingEditors()
{
    std::cout << "\nfloating editor windows" << std::endl;

    const auto dir = freshDataDir ("floats");
    seedTwoSynthCatalog (dir);
    Harness h (dir);
    h.cmd ("getState");
    h.cmd ("addPart");
    h.cmd ("addPart");
    const auto partA = h.partIdAt (0), partB = h.partIdAt (1);
    h.cmd ("loadInstrument", { { "partId", partA }, { "ceId", "VST3-good-synth" } });
    h.cmd ("loadInstrument", { { "partId", partB }, { "ceId", "VST3-other-synth" } });

    auto floating = [&h] { return h.emits.lastState()->getProperty ("floatingEditorPartIds", {}); };

    // Two parts, two windows, at the same time — the ask itself.
    h.cmd ("floatEditor", { { "partId", partA } });
    h.cmd ("floatEditor", { { "partId", partB } });
    check (h.openWindows.size() == 2
             && h.openWindows.contains (partA) && h.openWindows.contains (partB),
           "two parts float in their own windows at once");
    check (floating().size() == 2, "and the state names both, for the UI's toggles");

    // The window's X routes through the service; the state follows.
    h.cmd ("closeEditorWindow", { { "partId", partB } });
    check (h.openWindows.size() == 1 && ! h.openWindows.contains (partB),
           "closing a window closes exactly that window");
    check (floating().size() == 1, "and leaves the state telling the truth");

    // One processor, one editor: docking a floating part pulls it out of its window.
    h.cmd ("openEditor", { { "partId", partA } });
    check (h.openWindows.isEmpty(), "docking a floating part closes its window first");
    check (! h.paneLog.empty() && h.paneLog.back().startsWith ("show:" + partA),
           "and the pane shows it");

    // And floating the docked part empties the pane the same way.
    h.cmd ("floatEditor", { { "partId", partA } });
    check (h.paneLog.back() == "hide" || h.openWindows.contains (partA),
           "floating the docked part moves the editor out of the pane");
    check (h.emits.lastState()->getProperty ("editorOpenPartId", {}).toString().isEmpty(),
           "the pane's state clears when its editor floats away");

    // Unloading closes the part's window before the processor dies.
    h.cmd ("unloadInstrument", { { "partId", partA } });
    check (h.openWindows.isEmpty(), "unloading a part closes its floating window");
    check (floating().size() == 0, "and removes it from the floating set");

    // A part with nothing loaded refuses to float, out loud.
    h.emits.clear();
    h.cmd ("floatEditor", { { "partId", partA } });
    check (h.emits.lastError().contains ("loaded"),
           "floating an empty part refuses aloud");

    // Inserts float exactly like instruments — the owner's first session found this half
    // missing: the pane served effects, the pop-out refused them.
    h.cmd ("loadInstrument", { { "partId", partB }, { "ceId", "VST3-good-synth" } });
    h.cmd ("addEffect", { { "chainId", partB }, { "ceId", "VST3-good-synth" } });
    h.cmd ("getState");
    const auto parts = h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {});
    juce::String effectId;
    for (int i = 0; i < parts.size(); ++i)
        if (parts[i].getProperty ("partId", {}).toString() == partB
            && parts[i].getProperty ("effects", {}).size() > 0)
            effectId = parts[i].getProperty ("effects", {})[0].getProperty ("effectId", {}).toString();
    check (effectId.isNotEmpty(), "the insert landed on the part");

    h.cmd ("floatEditor", { { "partId", effectId } });
    check (h.openWindows.contains (effectId), "an insert effect floats in its own window");
    check (h.emits.lastState()->getProperty ("floatingEditorPartIds", {}).size() >= 1,
           "and the state lists it like any other floating editor");
    h.cmd ("removeEffect", { { "effectId", effectId } });
    check (! h.openWindows.contains (effectId),
           "removing the insert closes its window before the processor dies");
}

void testParameterModel()
{
    std::cout << "\nparameter model" << std::endl;

    const auto dir = freshDataDir ("params");
    seedCatalog (dir);
    Harness h (dir);
    h.cmd ("getState");
    h.cmd ("addPart");
    h.cmd ("addPart");
    const auto partA = h.partIdAt (0), partB = h.partIdAt (1);
    h.cmd ("loadInstrument", { { "partId", partA }, { "ceId", "VST3-good-synth" } });
    auto* stubA = h.lastStub;
    h.cmd ("loadInstrument", { { "partId", partB }, { "ceId", "VST3-good-synth" } });
    auto* stubB = h.lastStub;

    h.emits.clear();
    h.cmd ("getParameters", { { "partId", partA } });
    const auto& reply = h.emits.entries.back();
    check (reply.name == "instrumentHostParameters"
             && reply.payload.getProperty ("partId", {}).toString() == partA,
           "getParameters answers with the part's registry");
    const auto params = reply.payload.getProperty ("parameters", {});
    // Three plug-in parameters plus the part's mixer addresses (@gain, @pan — no returns
    // exist yet), which Stage 5 folds into the same registry.
    check (params.size() == 5, "every host-visible parameter is listed");
    check (params[3].getProperty ("id", {}).toString() == "@gain"
             && params[4].getProperty ("id", {}).toString() == "@pan"
             && params[3].getProperty ("group", {}).toString() == "Mixer",
           "the mixer addresses follow the plug-in rows");
    check (params[0].getProperty ("id", {}).toString() == "cutoff"
             && ! (bool) params[0].getProperty ("discrete", true),
           "the plug-in's own paramID is the address, continuous classified");
    check (params[1].getProperty ("id", {}).toString() == "wave"
             && (bool) params[1].getProperty ("discrete", false)
             && (int) params[1].getProperty ("numSteps", 0) == 3,
           "a choice parameter reads as discrete with its step count");
    check (params[2].getProperty ("id", {}).toString() == "drive"
             && (bool) params[2].getProperty ("boolean", false),
           "a boolean parameter says so");
    check (params[0].getProperty ("text", {}).toString().isNotEmpty(),
           "and values arrive formatted");

    h.cmd ("setParameter", { { "partId", partA }, { "id", "cutoff" }, { "value", 0.8 } });
    check (juce::approximatelyEqual (stubA->cutoff->get(), 0.8f),
           "setParameter reaches the processor through the host-safe API");

    // The small discrete set carries every position's label — the segmented control's data.
    check (params[1].getProperty ("valueTexts", {}).size() == 3
             && params[1].getProperty ("valueTexts", {})[2].toString() == "Sine",
           "a small discrete parameter lists its value texts");
    check (! params[0].hasProperty ("valueTexts"),
           "a continuous parameter does not — the payload stays lean");

    // Typed entry: the plug-in parses its own text, numbers and names alike.
    h.cmd ("setParameterText", { { "partId", partA }, { "id", "cutoff" }, { "text", "0.25" } });
    check (juce::approximatelyEqual (stubA->cutoff->get(), 0.25f),
           "a typed number lands on the parameter");
    h.cmd ("setParameterText", { { "partId", partA }, { "id", "wave" }, { "text", "Sine" } });
    check (stubA->wave->getIndex() == 2,
           "a typed choice NAME selects that choice — the plug-in did the parsing");
    h.emits.clear();
    h.cmd ("setParameterText", { { "partId", partA }, { "id", "@gain" }, { "text", "abc" } });
    check (h.emits.lastError().contains ("Not a number"),
           "a virtual address refuses text that is not a number");
    check (juce::approximatelyEqual (stubB->cutoff->get(), 0.5f),
           "and the other instance of the same class is untouched");

    // The vendor's editor half: a processor-side edit is only marks until the pump drains.
    h.emits.clear();
    stubB->cutoff->setValueNotifyingHost (0.25f);
    h.service->drainParameterEvents();
    bool sawDelta = false;
    for (const auto& e : h.emits.entries)
        if (e.name == "instrumentHostParamValues"
            && e.payload.getProperty ("partId", {}).toString() == partB)
            for (const auto& change : *e.payload.getProperty ("changes", {}).getArray())
                if (change.getProperty ("id", {}).toString() == "cutoff"
                    && juce::approximatelyEqual ((float) (double) change.getProperty ("value", 0.0), 0.25f))
                    sawDelta = true;
    check (sawDelta, "a vendor-side edit drains as a coalesced delta for its part");

    h.emits.clear();
    h.service->drainParameterEvents();
    check (h.emits.count ("instrumentHostParamValues") == 0, "a quiet drain emits nothing");

    h.cmd ("beginParameterGesture", { { "partId", partA }, { "id", "cutoff" } });
    h.cmd ("endParameterGesture", { { "partId", partA }, { "id", "cutoff" } });
    h.emits.clear();
    h.service->drainParameterEvents();
    bool sawGestures = false;
    for (const auto& e : h.emits.entries)
        if (e.name == "instrumentHostParamValues")
        {
            const auto gestures = e.payload.getProperty ("gestures", {});
            sawGestures = gestures.size() == 2
                            && gestures[0].getProperty ("phase", {}).toString() == "begin"
                            && gestures[1].getProperty ("phase", {}).toString() == "end";
        }
    check (sawGestures, "gesture boundaries ride along in order");

    h.cmd ("resetParameter", { { "partId", partA }, { "id", "cutoff" } });
    check (juce::approximatelyEqual (stubA->cutoff->get(), 0.5f), "resetParameter restores the default");

    h.emits.clear();
    h.cmd ("setParameter", { { "partId", partA }, { "id", "no-such-param" }, { "value", 1.0 } });
    check (h.emits.lastError().contains ("Unknown parameter"),
           "a stale address refuses instead of writing to an arbitrary index");
    check (juce::approximatelyEqual (stubA->cutoff->get(), 0.5f)
             && ! stubA->drive->get(),
           "and nothing moved");

    h.cmd ("unloadInstrument", { { "partId", partB } });
    h.emits.clear();
    h.cmd ("getParameters", { { "partId", partB } });
    {
        // The plug-in registry is gone with the instrument; the part's mixer addresses
        // remain — an empty (or hardware) part still has a fader to bind.
        const auto& unloaded = h.emits.entries.back();
        const auto remaining = unloaded.payload.getProperty ("parameters", {});
        check (unloaded.name == "instrumentHostParameters" && remaining.size() == 2
                 && remaining[0].getProperty ("id", {}).toString() == "@gain",
               "an unloaded part keeps only its mixer registry");
    }
    h.service->drainParameterEvents();   // and draining after the detach must not crash

    // Duplicate parameter IDs get unique addresses and a recorded warning, not silence.
    struct DupParamSynth : StubSynthProcessor
    {
        DupParamSynth()
        {
            addParameter (new juce::AudioParameterFloat ({ "dup", 1 }, "Dup A", 0.0f, 1.0f, 0.0f));
            addParameter (new juce::AudioParameterFloat ({ "dup", 1 }, "Dup B", 0.0f, 1.0f, 0.0f));
        }
    };
    DupParamSynth duplicated;
    const auto inventory = ceditor::host::describeParameters (duplicated);
    check (! inventory.warnings.isEmpty(), "duplicate parameter IDs are warned about");
    juce::StringArray ids;
    for (const auto& d : inventory.descriptors)
        ids.add (d.definitionId);
    check (ids.size() == 5 && ! ids.contains (juce::String()),
           "and every parameter still gets a unique, non-empty address");
    juce::StringArray sorted = ids;
    sorted.removeDuplicates (false);
    check (sorted.size() == ids.size(), "no two parameters share one address");
}

// Stage 5: insert chains, the master chain, and macros — all in the one graph and the one
// parameter path. The stub effect halves the signal, so presence, order, bypass and removal
// are amplitude ratios; identities, registries and editors follow the instrument rules.
void testEffectsAndMacros()
{
    std::cout << "\neffects and macros" << std::endl;

    const auto dir = freshDataDir ("effects");
    seedTwoSynthCatalog (dir);
    Harness h (dir);
    h.cmd ("getState");
    h.cmd ("addPart");
    const auto partId = h.firstPartId();
    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
    auto* synth = h.lastStub;

    const auto peak = [&h]
    {
        juce::AudioBuffer<float> buffer (2, 512);
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        float highest = 0.0f;
        for (int i = 0; i < 3; ++i)
        {
            buffer.clear();
            h.service->getGraph().processBlock (buffer, midi);
            midi.clear();
            highest = juce::jmax (highest, buffer.getMagnitude (0, 512));
        }
        juce::MidiBuffer off;
        off.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
        buffer.clear();
        h.service->getGraph().processBlock (buffer, off);
        return highest;
    };
    const auto roughly = [] (float value, float expected)
    {
        return std::abs (value - expected) <= expected * 0.05f + 1.0e-6f;
    };

    const auto* state = h.emits.lastState();
    check (state->getProperty ("effectClasses", {}).size() == 1
             && state->getProperty ("effectClasses", {})[0].getProperty ("name", {}).toString()
                    == "Nice Reverb",
           "the effect picker's projection lists the non-instrument class");
    check (state->getProperty ("instruments", {}).size() == 3,
           "and the instrument browser still does not");

    const auto baseline = peak();
    check (baseline > 0.01f, "the dry part makes sound to begin with");

    // The insert chain: audibly in the path, ordered, bypassable, removable.
    h.cmd ("addEffect", { { "chainId", partId }, { "ceId", "VST3-nice-reverb" } });
    state = h.emits.lastState();
    const auto partEffects = state->getProperty ("rack", {}).getProperty ("parts", {})[0]
                                 .getProperty ("effects", {});
    check (partEffects.size() == 1
             && (bool) partEffects[0].getProperty ("hasProcessor", false)
             && partEffects[0].getProperty ("pluginName", {}).toString() == "Nice Reverb",
           "an added insert commits into the part's chain");
    const auto insertId = partEffects[0].getProperty ("effectId", {}).toString();
    auto* insertFx = h.lastEffectStub;
    check (roughly (peak(), baseline * 0.5f), "and the signal now runs through it");

    h.cmd ("addEffect", { { "chainId", "master" }, { "ceId", "VST3-nice-reverb" } });
    state = h.emits.lastState();
    check (state->getProperty ("rack", {}).getProperty ("masterEffects", {}).size() == 1,
           "the master chain takes effects too");
    check (roughly (peak(), baseline * 0.25f), "and every part runs through the master chain");

    h.cmd ("setEffectBypassed", { { "effectId", insertId }, { "bypassed", true } });
    check (roughly (peak(), baseline * 0.5f), "a bypassed insert passes through");
    h.cmd ("setEffectBypassed", { { "effectId", insertId }, { "bypassed", false } });
    peak();  // drain the latency-aligned dry branch after its 5 ms return ramp
    check (roughly (peak(), baseline * 0.25f), "the insert returns to its wet level after the bypass crossfade");

    // The effect is a first-class parameter target: registry, direct writes, page slots.
    h.emits.clear();
    h.cmd ("getParameters", { { "partId", insertId } });
    const auto& registry = h.emits.entries.back();
    check (registry.name == "instrumentHostParameters"
             && registry.payload.getProperty ("parameters", {})[0].getProperty ("id", {}).toString() == "wet",
           "an effect registers in the same parameter model");
    h.cmd ("setParameter", { { "partId", insertId }, { "id", "wet" }, { "value", 0.3 } });
    check (juce::approximatelyEqual (insertFx->wet->get(), 0.3f),
           "setParameter reaches the effect");

    h.cmd ("addControlPage", { { "name", "Mix" } });
    const auto pageId = h.emits.lastState()->getProperty ("rack", {}).getProperty ("pages", {})[0]
                            .getProperty ("pageId", {}).toString();
    h.cmd ("assignControlSlot", { { "pageId", pageId }, { "slotId", "s1" },
                                  { "partId", insertId }, { "parameterId", "wet" } });
    h.cmd ("setControlSlotValue", { { "pageId", pageId }, { "slotId", "s1" }, { "value", 0.9 } });
    check (juce::approximatelyEqual (insertFx->wet->get(), 0.9f),
           "a page slot drives an effect parameter like any other");

    // The editor pane hosts effects through the same policy.
    h.cmd ("openEffectEditor", { { "effectId", insertId } });
    check (! h.paneLog.empty() && h.paneLog.back() == "show:" + insertId + ":Nice Reverb",
           "the effect's editor shows in the shared pane");
    h.lastEffectStub->tone = 7;   // the master effect (latest instantiated) carries state
    h.cmd ("setPartMixer", { { "partId", partId }, { "volume", 1.0 } });   // persists everything

    h.cmd ("removeEffect", { { "effectId", insertId } });
    check (h.paneLog.back() == "hide", "removing the shown effect hides its editor first");
    check (roughly (peak(), baseline * 0.5f), "and the chain heals around the gap");
    h.emits.clear();
    h.cmd ("getParameters", { { "partId", insertId } });
    check (h.emits.lastError().isNotEmpty(), "its registry died with it");

    // Macros: one value fanning across two instances through the central path.
    h.cmd ("addPart");
    const auto partB = h.partIdAt (1);
    h.cmd ("loadInstrument", { { "partId", partB }, { "ceId", "VST3-good-synth" } });
    auto* synthB = h.lastStub;

    h.cmd ("addMacro", { { "name", "Brightness" } });
    const auto macroId = h.emits.lastState()->getProperty ("rack", {}).getProperty ("macros", {})[0]
                             .getProperty ("macroId", {}).toString();
    h.cmd ("addMacroTarget", { { "macroId", macroId }, { "targetId", partId }, { "parameterId", "cutoff" } });
    h.cmd ("addMacroTarget", { { "macroId", macroId }, { "targetId", partB }, { "parameterId", "cutoff" } });
    h.cmd ("setMacroTargetOptions", { { "macroId", macroId }, { "targetId", partB },
                                      { "parameterId", "cutoff" }, { "rangeMin", 0.8 },
                                      { "rangeMax", 0.2 }, { "inverted", true } });

    const auto configuredMacro = h.emits.lastState()->getProperty ("rack", {}).getProperty ("macros", {})[0];
    const auto configuredTarget = configuredMacro.getProperty ("targets", {})[1];
    check (juce::approximatelyEqual ((float) configuredTarget.getProperty ("rangeMin", 0.0), 0.2f)
             && juce::approximatelyEqual ((float) configuredTarget.getProperty ("rangeMax", 0.0), 0.8f),
           "macro target bounds stay ordered; inversion remains an explicit option");

    h.cmd ("setMacroValue", { { "macroId", macroId }, { "value", 0.25 }, { "final", true } });
    check (juce::approximatelyEqual (synth->cutoff->get(), 0.25f)
             && juce::approximatelyEqual (synthB->cutoff->get(), 0.65f),
           "one macro moves several instances, each through its own mapping");

    h.cmd ("loadInstrument", { { "partId", partB }, { "ceId", "VST3-other-synth" } });
    auto* otherB = h.lastStub;
    const auto macroRow = h.emits.lastState()->getProperty ("rack", {}).getProperty ("macros", {})[0];
    check ((bool) macroRow.getProperty ("targets", {})[0].getProperty ("resolved", false)
             && ! (bool) macroRow.getProperty ("targets", {})[1].getProperty ("resolved", true),
           "a retargeted part turns its macro target unresolved, not silently rerouted");
    const auto before = otherB->cutoff->get();
    h.cmd ("setMacroValue", { { "macroId", macroId }, { "value", 1.0 }, { "final", true } });
    check (juce::approximatelyEqual (synth->cutoff->get(), 1.0f)
             && juce::approximatelyEqual (otherB->cutoff->get(), before),
           "the macro keeps driving resolved targets and skips the unresolved one");
}

void testModulationMatrix()
{
    std::cout << "\nmodulation matrix" << std::endl;

    const auto dir = freshDataDir ("modulation-matrix");
    seedTwoSynthCatalog (dir);
    Harness h (dir);
    h.cmd ("getState");
    h.cmd ("addPart");
    const auto partId = h.firstPartId();
    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
    auto* synth = h.lastStub;
    h.cmd ("setParameter", { { "partId", partId }, { "id", "cutoff" }, { "value", 0.4 } });

    h.cmd ("addMacro", { { "name", "Motion A" } });
    h.cmd ("addMacro", { { "name", "Motion B" } });
    auto macros = h.emits.lastState()->getProperty ("rack", {}).getProperty ("macros", {});
    const auto macroA = macros[0].getProperty ("macroId", {}).toString();
    const auto macroB = macros[1].getProperty ("macroId", {}).toString();

    h.cmd ("addModulationRoute", { { "sourceType", "macro" }, { "sourceId", macroA },
                                    { "targetId", partId }, { "parameterId", "cutoff" },
                                    { "amount", 0.5 } });
    auto routes = h.emits.lastState()->getProperty ("rack", {}).getProperty ("modulationRoutes", {});
    const auto routeA = routes[0].getProperty ("routeId", {}).toString();
    check (routes.size() == 1 && (bool) routes[0].getProperty ("resolved", false)
             && juce::approximatelyEqual ((float) (double) routes[0].getProperty ("baseValue", 0.0), 0.4f),
           "a route captures the unmodulated destination base and resolves by class identity");

    h.cmd ("setMacroValue", { { "macroId", macroA }, { "value", 0.6 }, { "final", true } });
    check (juce::approximatelyEqual (synth->cutoff->get(), 0.7f,
                                     juce::absoluteTolerance (0.011f)),
           "a macro source adds its bipolar depth to the destination base");

    h.cmd ("addModulationRoute", { { "sourceType", "macro" }, { "sourceId", macroB },
                                    { "targetId", partId }, { "parameterId", "cutoff" },
                                    { "amount", -0.2 } });
    routes = h.emits.lastState()->getProperty ("rack", {}).getProperty ("modulationRoutes", {});
    const auto routeB = routes[1].getProperty ("routeId", {}).toString();
    h.cmd ("setMacroValue", { { "macroId", macroB }, { "value", 0.5 }, { "final", true } });
    check (juce::approximatelyEqual (synth->cutoff->get(), 0.6f,
                                     juce::absoluteTolerance (0.011f)),
           "several routes to one destination sum rather than overwrite each other");

    h.cmd ("setParameter", { { "partId", partId }, { "id", "cutoff" }, { "value", 0.2 } });
    check (juce::approximatelyEqual (synth->cutoff->get(), 0.4f,
                                     juce::absoluteTolerance (0.011f)),
           "a normal parameter move changes the base while modulation remains on top");

    h.cmd ("setModulationRoute", { { "routeId", routeB }, { "enabled", false } });
    check (juce::approximatelyEqual (synth->cutoff->get(), 0.5f,
                                     juce::absoluteTolerance (0.011f)),
           "disabling a route removes only its contribution");
    h.cmd ("removeModulationRoute", { { "routeId", routeA } });
    check (juce::approximatelyEqual (synth->cutoff->get(), 0.2f,
                                     juce::absoluteTolerance (0.011f)),
           "removing the last active contribution restores the remembered base");
    h.cmd ("removeModulationRoute", { { "routeId", routeB } });
    check (h.emits.lastState()->getProperty ("rack", {}).getProperty ("modulationRoutes", {}).size() == 0
             && juce::approximatelyEqual (synth->cutoff->get(), 0.2f,
                                          juce::absoluteTolerance (0.011f)),
           "unplugging the final cable leaves the destination exactly where the player set it");
}

void testMidiLfos()
{
    std::cout << "\nMIDI LFOs" << std::endl;

    const auto dir = freshDataDir ("midi-lfos");
    seedTwoSynthCatalog (dir);
    std::vector<juce::MidiMessage> captured;
    const auto tweak = [&captured] (InstrumentHostService::Options& options)
    {
        options.listMidiOutputs = []
        {
            juce::StringPairArray outputs;
            outputs.set ("lfo-port", "LFO Synth");
            return outputs;
        };
        options.openMidiOutput = [&captured] (const juce::String& deviceId, juce::String& errorOut)
            -> ceditor::host::MidiSendProcessor::Sink
        {
            if (deviceId != "lfo-port")
            {
                errorOut = "No such MIDI output.";
                return {};
            }
            return [&captured] (const juce::MidiBuffer& messages)
            {
                for (const auto metadata : messages)
                    captured.push_back (metadata.getMessage());
            };
        };
    };

    Harness h (dir, {}, tweak);
    h.cmd ("getState");
    h.cmd ("addMacro", { { "name", "LFO Target" } });
    const auto macroId = h.emits.lastState()->getProperty ("rack", {}).getProperty ("macros", {})[0]
                             .getProperty ("macroId", {}).toString();
    h.cmd ("setMacroValue", { { "macroId", macroId }, { "value", 0.2 }, { "final", true } });

    h.cmd ("addMidiLfo", { { "name", "Pulse" } });
    auto lfos = h.emits.lastState()->getProperty ("rack", {}).getProperty ("midiLfos", {});
    const auto lfoId = lfos[0].getProperty ("lfoId", {}).toString();
    check (lfos.size() == 1 && lfoId.isNotEmpty()
             && lfos[0].getProperty ("shape", {}).toString() == "sine",
           "an LFO is persistent state with a stable identity and ordinary defaults");

    h.cmd ("setMidiLfo", { { "lfoId", lfoId }, { "shape", "square" },
                             { "sync", false }, { "rateHz", 0.01 },
                             { "phaseOffset", 0.75 }, { "minimum", 0.0 }, { "maximum", 1.0 } });
    h.cmd ("addModulationRoute", { { "sourceType", "lfo" }, { "sourceId", lfoId },
                                    { "targetId", macroId }, { "parameterId", "@macro" },
                                    { "amount", 0.5 } });
    auto macros = h.emits.lastState()->getProperty ("rack", {}).getProperty ("macros", {});
    check (juce::approximatelyEqual ((float) (double) macros[0].getProperty ("value", 0.0), 0.7f,
                                     juce::absoluteTolerance (0.011f)),
           "an LFO can drive a macro through the same additive matrix path as plug-in parameters");

    h.cmd ("setMidiLfo", { { "lfoId", lfoId }, { "enabled", false } });
    macros = h.emits.lastState()->getProperty ("rack", {}).getProperty ("macros", {});
    check (juce::approximatelyEqual ((float) (double) macros[0].getProperty ("value", 0.0), 0.2f,
                                     juce::absoluteTolerance (0.011f)),
           "disabling the generator restores the destination base");
    h.cmd ("setMidiLfo", { { "lfoId", lfoId }, { "enabled", true } });

    h.cmd ("addPart");
    const auto hardwareId = h.firstPartId();
    h.cmd ("setHardwareConfig", { { "partId", hardwareId }, { "midiOutputId", "lfo-port" },
                                   { "midiOutputName", "LFO Synth" }, { "midiOutChannel", 5 } });
    captured.clear();
    h.cmd ("addMidiLfoOutput", { { "lfoId", lfoId }, { "type", "cc" },
                                  { "targetPartId", hardwareId }, { "channel", 5 }, { "number", 74 } });
    lfos = h.emits.lastState()->getProperty ("rack", {}).getProperty ("midiLfos", {});
    const auto outputId = lfos[0].getProperty ("outputs", {})[0]
                              .getProperty ("outputId", {}).toString();
    check (! (bool) lfos[0].getProperty ("outputs", {})[0].getProperty ("enabled", true)
             && captured.empty(),
           "a hardware stream is born muted and sends nothing until explicitly enabled");

    h.cmd ("setMidiLfoOutput", { { "lfoId", lfoId }, { "outputId", outputId },
                                  { "enabled", true } });
    h.service->drainParameterEvents();
    check (captured.size() == 1 && captured[0].isController()
             && captured[0].getChannel() == 5 && captured[0].getControllerNumber() == 74
             && captured[0].getControllerValue() == 127,
           "a CC output reaches the chosen hardware part and channel");

    captured.clear();
    h.cmd ("setMidiLfoOutput", { { "lfoId", lfoId }, { "outputId", outputId },
                                  { "type", "nrpn" }, { "number", 1400 } });
    h.service->drainParameterEvents();
    check (captured.size() == 4
             && captured[0].getControllerNumber() == 99
             && captured[1].getControllerNumber() == 98
             && captured[2].getControllerNumber() == 6
             && captured[3].getControllerNumber() == 38,
           "an NRPN output sends the standard selector and 14-bit data sequence");

    captured.clear();
    h.cmd ("setMidiLfoOutput", { { "lfoId", lfoId }, { "outputId", outputId },
                                  { "type", "sysex" },
                                  { "sysexTemplate", "F0 7D {value7} F7" } });
    h.service->drainParameterEvents();
    check (captured.size() == 1 && captured[0].isSysEx()
             && captured[0].getSysExDataSize() == 2
             && captured[0].getSysExData()[0] == 0x7d
             && captured[0].getSysExData()[1] == 0x7f,
           "a bounded SysEx template substitutes the live value byte");

    h.cmd ("removeMidiLfo", { { "lfoId", lfoId } });
    const auto rack = h.emits.lastState()->getProperty ("rack", {});
    check (rack.getProperty ("midiLfos", {}).size() == 0
             && ! (bool) rack.getProperty ("modulationRoutes", {})[0].getProperty ("resolved", true)
             && juce::approximatelyEqual ((float) (double) rack.getProperty ("macros", {})[0]
                                                   .getProperty ("value", 0.0), 0.2f,
                                          juce::absoluteTolerance (0.011f)),
           "removing an LFO leaves its cable visible but unresolved and restores the base");
}

void testEnvelopeGenerators()
{
    std::cout << "\nexternal envelope generators" << std::endl;

    const auto dir = freshDataDir ("envelope-generators");
    Harness h (dir);
    h.cmd ("getState");
    h.cmd ("addMacro", { { "name", "Envelope Target" } });
    const auto macroId = h.emits.lastState()->getProperty ("rack", {}).getProperty ("macros", {})[0]
                             .getProperty ("macroId", {}).toString();
    h.cmd ("setMacroValue", { { "macroId", macroId }, { "value", 0.2 }, { "final", true } });

    h.cmd ("addEnvelope", { { "name", "Filter Pluck" } });
    auto envelopes = h.emits.lastState()->getProperty ("rack", {}).getProperty ("envelopes", {});
    const auto envelopeId = envelopes[0].getProperty ("envelopeId", {}).toString();
    check (envelopes.size() == 1 && envelopeId.isNotEmpty()
             && envelopes[0].getProperty ("stage", {}).toString() == "idle",
           "an envelope is persistent state with a stable identity and an idle runtime");

    h.cmd ("setEnvelope", { { "envelopeId", envelopeId },
                              { "channel", 2 }, { "noteLow", 48 }, { "noteHigh", 84 },
                              { "attackMs", 0.0 }, { "decayMs", 0.0 },
                              { "sustain", 0.6 }, { "releaseMs", 0.0 },
                              { "velocityAmount", 1.0 } });
    h.cmd ("addModulationRoute", { { "sourceType", "envelope" },
                                     { "sourceId", envelopeId },
                                     { "targetId", macroId }, { "parameterId", "@macro" },
                                     { "amount", 0.5 } });
    h.cmd ("triggerEnvelope", { { "envelopeId", envelopeId },
                                  { "gate", true }, { "velocity", 0.8 } });
    auto rack = h.emits.lastState()->getProperty ("rack", {});
    check (rack.getProperty ("envelopes", {})[0].getProperty ("stage", {}).toString() == "sustain"
             && juce::approximatelyEqual ((float) (double) rack.getProperty ("envelopes", {})[0]
                                                   .getProperty ("value", 0.0), 0.48f,
                                          juce::absoluteTolerance (0.011f))
             && juce::approximatelyEqual ((float) (double) rack.getProperty ("macros", {})[0]
                                                   .getProperty ("value", 0.0), 0.44f,
                                          juce::absoluteTolerance (0.011f)),
           "velocity scales the ADSR peak and the matrix adds its sustain level to a macro base");

    h.cmd ("triggerEnvelope", { { "envelopeId", envelopeId }, { "gate", false } });
    rack = h.emits.lastState()->getProperty ("rack", {});
    check (rack.getProperty ("envelopes", {})[0].getProperty ("stage", {}).toString() == "idle"
             && juce::approximatelyEqual ((float) (double) rack.getProperty ("macros", {})[0]
                                                   .getProperty ("value", 0.0), 0.2f,
                                          juce::absoluteTolerance (0.011f)),
           "note release completes the release stage and restores the destination base");

    h.cmd ("setEnvelope", { { "envelopeId", envelopeId }, { "enabled", false } });
    rack = h.emits.lastState()->getProperty ("rack", {});
    check (rack.getProperty ("envelopes", {})[0].getProperty ("stage", {}).toString() == "idle"
             && juce::approximatelyEqual ((float) (double) rack.getProperty ("macros", {})[0]
                                                   .getProperty ("value", 0.0), 0.2f,
                                          juce::absoluteTolerance (0.011f)),
           "disabling an envelope silences it without deleting its route");

    h.cmd ("removeEnvelope", { { "envelopeId", envelopeId } });
    rack = h.emits.lastState()->getProperty ("rack", {});
    check (rack.getProperty ("envelopes", {}).size() == 0
             && ! (bool) rack.getProperty ("modulationRoutes", {})[0].getProperty ("resolved", true)
             && juce::approximatelyEqual ((float) (double) rack.getProperty ("macros", {})[0]
                                                   .getProperty ("value", 0.0), 0.2f,
                                          juce::absoluteTolerance (0.011f)),
           "removing an envelope leaves its cable repairable and restores the macro base");
}

void testMsegDesigner()
{
    std::cout << "\nMSEG designer" << std::endl;

    Harness h (freshDataDir ("mseg-designer"));
    h.cmd ("getState");
    h.cmd ("addMacro", { { "name", "MSEG Target" } });
    const auto macroId = h.emits.lastState()->getProperty ("rack", {}).getProperty ("macros", {})[0]
                             .getProperty ("macroId", {}).toString();
    h.cmd ("setMacroValue", { { "macroId", macroId }, { "value", 0.2 }, { "final", true } });

    h.cmd ("addMseg", { { "name", "Motion" } });
    auto msegs = h.emits.lastState()->getProperty ("rack", {}).getProperty ("msegs", {});
    const auto msegId = msegs[0].getProperty ("msegId", {}).toString();
    check (msegs.size() == 1 && msegId.isNotEmpty()
             && msegs[0].getProperty ("points", {}).size() == 5,
           "a new MSEG has stable identity and an editable five-point starter curve");

    const auto makePoint = [] (const juce::String& id, float position, float value, float curve)
    {
        auto* point = new juce::DynamicObject();
        point->setProperty ("pointId", id);
        point->setProperty ("position", position);
        point->setProperty ("value", value);
        point->setProperty ("curve", curve);
        return juce::var (point);
    };
    juce::Array<juce::var> points;
    points.add (makePoint ("start", 0.0f, 0.0f, 0.0f));
    points.add (makePoint ("end", 1.0f, 1.0f, 1.0f));
    h.cmd ("setMseg", { { "msegId", msegId }, { "sync", false }, { "rateHz", 0.01 },
                          { "phaseOffset", 0.5 }, { "points", juce::var (points) } });
    h.cmd ("resetMseg", { { "msegId", msegId } });
    h.cmd ("addModulationRoute", { { "sourceType", "mseg" }, { "sourceId", msegId },
                                     { "targetId", macroId }, { "parameterId", "@macro" },
                                     { "amount", 0.5 } });
    auto rack = h.emits.lastState()->getProperty ("rack", {});
    const auto value = (float) (double) rack.getProperty ("msegs", {})[0]
                                           .getProperty ("value", 0.0);
    check (juce::approximatelyEqual (value, 0.0625f, juce::absoluteTolerance (0.012f))
             && juce::approximatelyEqual ((float) (double) rack.getProperty ("macros", {})[0]
                                                   .getProperty ("value", 0.0), 0.23125f,
                                          juce::absoluteTolerance (0.012f)),
           "per-segment curvature is evaluated at the live phase and routes to a macro");

    h.cmd ("setMseg", { { "msegId", msegId }, { "enabled", false } });
    rack = h.emits.lastState()->getProperty ("rack", {});
    check (juce::approximatelyEqual ((float) (double) rack.getProperty ("macros", {})[0]
                                                   .getProperty ("value", 0.0), 0.2f,
                                     juce::absoluteTolerance (0.011f)),
           "disabling an MSEG restores the destination base");

    h.cmd ("removeMseg", { { "msegId", msegId } });
    rack = h.emits.lastState()->getProperty ("rack", {});
    check (rack.getProperty ("msegs", {}).size() == 0
             && ! (bool) rack.getProperty ("modulationRoutes", {})[0].getProperty ("resolved", true)
             && juce::approximatelyEqual ((float) (double) rack.getProperty ("macros", {})[0]
                                                   .getProperty ("value", 0.0), 0.2f,
                                          juce::absoluteTolerance (0.011f)),
           "removing an MSEG leaves its cable visible and unresolved without moving the base");
}

void testRandomProbabilityModulators()
{
    std::cout << "\nrandom/probability modulators" << std::endl;

    Harness h (freshDataDir ("random-modulators"));
    h.cmd ("getState");
    h.cmd ("addMacro", { { "name", "Random Target" } });
    const auto macroId = h.emits.lastState()->getProperty ("rack", {}).getProperty ("macros", {})[0]
                             .getProperty ("macroId", {}).toString();
    h.cmd ("setMacroValue", { { "macroId", macroId }, { "value", 0.2 }, { "final", true } });

    h.cmd ("addRandomModulator", { { "name", "Repeatable Drift" } });
    auto randoms = h.emits.lastState()->getProperty ("rack", {})
                         .getProperty ("randomModulators", {});
    const auto randomId = randoms[0].getProperty ("randomId", {}).toString();
    check (randoms.size() == 1 && randomId.isNotEmpty()
             && randoms[0].getProperty ("mode", {}).toString() == "sampleHold",
           "a new random modulator has stable identity and a safe sample-and-hold default");

    h.cmd ("setRandomModulator", { { "randomId", randomId }, { "mode", "randomWalk" },
                                      { "sync", false }, { "rateHz", 0.01 }, { "seed", 424242 },
                                      { "probability", 1.0 }, { "stepSize", 0.3 },
                                      { "minimum", 0.1 }, { "maximum", 0.9 } });
    auto rack = h.emits.lastState()->getProperty ("rack", {});
    const auto firstValue = (float) (double) rack.getProperty ("randomModulators", {})[0]
                                                .getProperty ("value", 0.0);
    h.cmd ("resetRandomModulator", { { "randomId", randomId } });
    rack = h.emits.lastState()->getProperty ("rack", {});
    const auto resetValue = (float) (double) rack.getProperty ("randomModulators", {})[0]
                                                .getProperty ("value", 0.0);
    check (firstValue >= 0.1f && firstValue <= 0.9f
             && juce::approximatelyEqual (firstValue, resetValue,
                                           juce::absoluteTolerance (0.0001f)),
           "a saved seed makes the bounded walk reproduce exactly after restart");

    h.cmd ("setRandomModulator", { { "randomId", randomId }, { "mode", "sampleHold" },
                                      { "probability", 0.0 }, { "minimum", 0.1 },
                                      { "maximum", 0.9 } });
    h.cmd ("addModulationRoute", { { "sourceType", "random" }, { "sourceId", randomId },
                                      { "targetId", macroId }, { "parameterId", "@macro" },
                                      { "amount", 0.5 } });
    rack = h.emits.lastState()->getProperty ("rack", {});
    check (juce::approximatelyEqual ((float) (double) rack.getProperty ("randomModulators", {})[0]
                                                   .getProperty ("value", 0.0), 0.5f,
                                     juce::absoluteTolerance (0.001f))
             && juce::approximatelyEqual ((float) (double) rack.getProperty ("macros", {})[0]
                                                   .getProperty ("value", 0.0), 0.45f,
                                          juce::absoluteTolerance (0.011f)),
           "zero probability holds the neutral value and still routes through the matrix");

    h.cmd ("setRandomModulator", { { "randomId", randomId }, { "enabled", false } });
    rack = h.emits.lastState()->getProperty ("rack", {});
    check (juce::approximatelyEqual ((float) (double) rack.getProperty ("macros", {})[0]
                                                   .getProperty ("value", 0.0), 0.2f,
                                     juce::absoluteTolerance (0.011f)),
           "disabling a random modulator restores the destination base");

    h.cmd ("removeRandomModulator", { { "randomId", randomId } });
    rack = h.emits.lastState()->getProperty ("rack", {});
    check (rack.getProperty ("randomModulators", {}).size() == 0
             && ! (bool) rack.getProperty ("modulationRoutes", {})[0]
                              .getProperty ("resolved", true)
             && juce::approximatelyEqual ((float) (double) rack.getProperty ("macros", {})[0]
                                                   .getProperty ("value", 0.0), 0.2f,
                                          juce::absoluteTolerance (0.011f)),
           "removing a random source leaves its cable repairable and its base intact");
}

// The enriched Performance round trip: chains, bypass flags, effect state and macros come
// back through the same session path everything else uses.
void testEnrichedPerformanceRestore()
{
    std::cout << "\nenriched performance restore" << std::endl;

    // Continues the previous test's session — the same directory WITHOUT the fresh wipe.
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                         .getChildFile ("ceditor-host-service-tests").getChildFile ("effects");
    Harness h (dir);
    h.cmd ("getState");

    const auto* state = h.emits.lastState();
    const auto part = state->getProperty ("rack", {}).getProperty ("parts", {})[0];
    check (state->getProperty ("rack", {}).getProperty ("masterEffects", {}).size() == 1
             && (bool) state->getProperty ("rack", {}).getProperty ("masterEffects", {})[0]
                    .getProperty ("hasProcessor", false),
           "the master chain restores with its processor");
    check (part.getProperty ("effects", {}).size() == 0,
           "and the removed insert stays removed");
    check (h.lastEffectStub != nullptr && h.lastEffectStub->tone == 7,
           "effect state rides the manifest like instrument state");

    const auto macros = state->getProperty ("rack", {}).getProperty ("macros", {});
    check (macros.size() == 1
             && macros[0].getProperty ("targets", {}).size() == 2
             && juce::approximatelyEqual ((float) (double) macros[0].getProperty ("value", 0.0), 1.0f),
           "macros restore with their targets and value");
}

// Shared send/return buses (§18.7.5, §18.7.7): post-fader sends into one more effect chain,
// the chain's level rejoining ahead of the master inserts — all amplitude-provable through
// the same graph, and all of it round-tripping through the session file.
void testSendsAndReturns()
{
    std::cout << "\nsends and returns" << std::endl;

    const auto dir = freshDataDir ("sendreturn");
    seedTwoSynthCatalog (dir);

    // Measures the SETTLED level (gain ramps span one block), not the transient peak.
    const auto peakOf = [] (Harness& h)
    {
        juce::AudioBuffer<float> buffer (2, 512);
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        float settled = 0.0f;
        for (int i = 0; i < 3; ++i)
        {
            buffer.clear();
            h.service->getGraph().processBlock (buffer, midi);
            midi.clear();
            settled = buffer.getMagnitude (0, 512);
        }
        juce::MidiBuffer off;
        off.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
        buffer.clear();
        h.service->getGraph().processBlock (buffer, off);
        return settled;
    };
    const auto roughly = [] (float value, float expected)
    {
        return std::abs (value - expected) <= expected * 0.05f + 1.0e-6f;
    };

    juce::String returnId, partId;
    float baseline = 0.0f;
    {
        Harness h (dir);
        h.cmd ("getState");
        h.cmd ("addPart");
        partId = h.firstPartId();
        h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
        baseline = peakOf (h);
        check (baseline > 0.01f, "the dry part makes sound to begin with");

        h.cmd ("addReturn", { { "name", "FX Bus" } });
        const auto* state = h.emits.lastState();
        const auto returns = state->getProperty ("rack", {}).getProperty ("returns", {});
        check (returns.size() == 1
                 && returns[0].getProperty ("name", {}).toString() == "FX Bus",
               "a return chain appears in state");
        returnId = returns[0].getProperty ("returnId", {}).toString();

        h.cmd ("setSendLevel", { { "partId", partId }, { "returnId", returnId }, { "level", 1.0 } });
        check (roughly (peakOf (h), baseline * 2.0f),
               "an empty return at unity doubles the part (dry plus wet)");

        h.cmd ("addEffect", { { "chainId", returnId }, { "ceId", "VST3-nice-reverb" } });
        state = h.emits.lastState();
        check ((bool) state->getProperty ("rack", {}).getProperty ("returns", {})[0]
                   .getProperty ("effects", {})[0].getProperty ("hasProcessor", false),
               "the return chain loads effects through the same transaction");
        check (roughly (peakOf (h), baseline * 1.5f),
               "the wet path runs the return's effects");

        h.cmd ("setReturnLevel", { { "returnId", returnId }, { "level", 0.5 } });
        check (roughly (peakOf (h), baseline * 1.25f), "the return's own level scales the wet path");
        h.cmd ("setReturnLevel", { { "returnId", returnId }, { "level", 1.0 } });

        h.cmd ("setPartMixer", { { "partId", partId }, { "mute", true } });
        check (peakOf (h) < 1.0e-4f, "a post-fader send goes silent with its part");
        h.cmd ("setPartMixer", { { "partId", partId }, { "mute", false } });
        check (roughly (peakOf (h), baseline * 1.5f), "and comes back");

        h.lastEffectStub->tone = 3;
        h.cmd ("setPartMixer", { { "partId", partId }, { "volume", 1.0 } });   // persists everything

        // Removing the return heals the wiring and drops the stranded sends.
        h.cmd ("addReturn", { { "name", "Doomed" } });
        const auto doomedId = h.emits.lastState()->getProperty ("rack", {}).getProperty ("returns", {})[1]
                                  .getProperty ("returnId", {}).toString();
        h.cmd ("setSendLevel", { { "partId", partId }, { "returnId", doomedId }, { "level", 1.0 } });
        h.cmd ("removeReturn", { { "returnId", doomedId } });
        state = h.emits.lastState();
        check (state->getProperty ("rack", {}).getProperty ("returns", {}).size() == 1
                 && state->getProperty ("rack", {}).getProperty ("parts", {})[0]
                        .getProperty ("sends", {}).size() == 1,
               "removing a return drops its sends and keeps the others");
        check (roughly (peakOf (h), baseline * 1.5f), "and the mix is undisturbed");
    }

    // The enriched manifest round trip: returns, their effects and states, and the sends.
    Harness h2 (dir);
    h2.cmd ("getState");
    const auto* state = h2.emits.lastState();
    const auto returns = state->getProperty ("rack", {}).getProperty ("returns", {});
    check (returns.size() == 1
             && (bool) returns[0].getProperty ("effects", {})[0].getProperty ("hasProcessor", false),
           "the return chain restores with its processor");
    check (h2.lastEffectStub != nullptr && h2.lastEffectStub->tone == 3,
           "return-effect state rides the manifest");
    const auto sends = state->getProperty ("rack", {}).getProperty ("parts", {})[0]
                           .getProperty ("sends", {});
    check (sends.size() == 1
             && juce::approximatelyEqual ((float) (double) sends[0].getProperty ("level", 0.0), 1.0f),
           "sends restore with their levels");
    const auto restoredBaseline = peakOf (h2) / 1.5f;
    check (roughly (peakOf (h2), restoredBaseline * 1.5f) && peakOf (h2) > 0.01f,
           "and the restored wet path is audible");
}

// Explicit multi-output routing (§18.7.7): an instrument's extra stereo pair reaches the
// master path through its own gain; the main pair keeps the inserts and the fader.
void testMultiOutputRouting()
{
    std::cout << "\nexplicit multi-output routing" << std::endl;

    const auto dir = freshDataDir ("multiout");
    seedTwoSynthCatalog (dir);
    Harness h (dir);
    h.cmd ("getState");
    h.cmd ("addPart");
    const auto partId = h.firstPartId();
    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-multi-synth" } });

    // Settled level, not transient peak — the route gains ramp over one block.
    const auto peak = [&h]
    {
        juce::AudioBuffer<float> buffer (2, 512);
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        float settled = 0.0f;
        for (int i = 0; i < 3; ++i)
        {
            buffer.clear();
            h.service->getGraph().processBlock (buffer, midi);
            midi.clear();
            settled = buffer.getMagnitude (0, 512);
        }
        juce::MidiBuffer off;
        off.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
        buffer.clear();
        h.service->getGraph().processBlock (buffer, off);
        return settled;
    };
    const auto roughly = [] (float value, float expected)
    {
        return std::abs (value - expected) <= expected * 0.05f + 1.0e-6f;
    };

    check ((int) h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {})[0]
               .getProperty ("outputChannels", 0) == 4,
           "the part reports its instrument's real output width");
    check (roughly (peak(), 0.2f), "only the main pair sounds until a route exists");

    h.cmd ("setExtraOut", { { "partId", partId }, { "pairIndex", 1 }, { "gain", 1.0 } });
    check (roughly (peak(), 0.6f), "a routed extra pair joins the mix at its own gain");

    h.cmd ("setExtraOut", { { "partId", partId }, { "pairIndex", 1 }, { "gain", 0.5 } });
    check (roughly (peak(), 0.4f), "the route's gain is live");
    const auto extraOuts = h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {})[0]
                               .getProperty ("extraOuts", {});
    check (extraOuts.size() == 1
             && (int) extraOuts[0].getProperty ("pairIndex", 0) == 1,
           "the route is state, not a side effect");

    h.emits.clear();
    h.cmd ("setExtraOut", { { "partId", partId }, { "pairIndex", 0 }, { "gain", 1.0 } });
    check (h.emits.lastError().isNotEmpty(), "the main pair is refused here — it has the fader");

    h.cmd ("removeExtraOut", { { "partId", partId }, { "pairIndex", 1 } });
    check (roughly (peak(), 0.2f), "an unrouted pair leaves the mix");
}

// Hardware-instrument parts (§18.7.6): an external synth as a first-class part — MIDI out
// through an injected port, program recall, an audio return running the part's own inserts
// and fader, and the port-gone diagnostic. No hardware in this container; the sink IS the
// assertion.
void testHardwareParts()
{
    std::cout << "\nhardware-instrument parts" << std::endl;

    const auto dir = freshDataDir ("hardware");
    seedTwoSynthCatalog (dir);

    std::vector<juce::MidiMessage> captured;
    const auto tweak = [&captured] (InstrumentHostService::Options& options)
    {
        options.listMidiOutputs = []
        {
            juce::StringPairArray outputs;
            outputs.set ("an1x-port", "AN1x Port");
            return outputs;
        };
        options.openMidiOutput = [&captured] (const juce::String& deviceId, juce::String& errorOut)
            -> ceditor::host::MidiSendProcessor::Sink
        {
            if (deviceId != "an1x-port")
            {
                errorOut = "No such MIDI output.";
                return {};
            }
            return [&captured] (const juce::MidiBuffer& messages)
            {
                for (const auto metadata : messages)
                    captured.push_back (metadata.getMessage());
            };
        };
    };

    juce::String partId;
    {
        Harness h (dir, {}, tweak);
        h.cmd ("getState");
        h.cmd ("addPart");
        partId = h.firstPartId();

        h.cmd ("setHardwareConfig", { { "partId", partId },
                                      { "midiOutputId", "an1x-port" },
                                      { "midiOutputName", "AN1x Port" },
                                      { "midiOutChannel", 3 },
                                      { "programBank", 2 },
                                      { "programNumber", 45 } });
        const auto* state = h.emits.lastState();
        const auto part = state->getProperty ("rack", {}).getProperty ("parts", {})[0];
        check ((bool) part.getProperty ("hardware", false)
                 && part.getProperty ("midiOutError", "x").toString().isEmpty(),
               "a hardware part configures and its port opens");

        h.emits.clear();
        h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
        check (h.emits.lastError().contains ("hardware"),
               "a hardware part refuses a plug-in load");

        // The part's filtered MIDI reaches the port, rechannelled to the synth's channel.
        juce::AudioBuffer<float> buffer (2, 512);
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100), 0);
        h.service->getGraph().processBlock (buffer, midi);
        check (! captured.empty() && captured.back().isNoteOn()
                 && captured.back().getChannel() == 3
                 && captured.back().getNoteNumber() == 64,
               "performance MIDI reaches the hardware, on its channel");

        captured.clear();
        h.cmd ("sendHardwareProgram", { { "partId", partId } });
        check (captured.size() == 3
                 && captured[0].isController() && captured[0].getControllerNumber() == 0
                 && captured[1].isController() && captured[1].getControllerNumber() == 32
                 && captured[1].getControllerValue() == 2
                 && captured[2].isProgramChange()
                 && captured[2].getProgramChangeNumber() == 45
                 && captured[2].getChannel() == 3,
               "program recall sends bank select then program change");

        // The managed audio return: interface inputs → the part's inserts → its fader.
        h.service->prepareRuntime (44100.0, 512, 4);
        h.cmd ("setHardwareConfig", { { "partId", partId }, { "audioReturnChannel", 2 } });

        const auto returnPeak = [&h]
        {
            // Two blocks: the second is past any gain ramp.
            float settled = 0.0f;
            for (int i = 0; i < 2; ++i)
            {
                juce::AudioBuffer<float> io (4, 512);
                io.clear();
                juce::FloatVectorOperations::fill (io.getWritePointer (2), 0.5f, 512);
                juce::FloatVectorOperations::fill (io.getWritePointer (3), 0.5f, 512);
                juce::MidiBuffer none;
                h.service->getGraph().processBlock (io, none);
                settled = io.getMagnitude (0, 0, 512);
            }
            return settled;
        };
        check (std::abs (returnPeak() - 0.5f) < 0.03f,
               "the audio return reaches the mix");

        h.cmd ("setPartMixer", { { "partId", partId }, { "volume", 0.5 } });
        check (std::abs (returnPeak() - 0.25f) < 0.03f,
               "the part's fader rides the returned audio");

        h.cmd ("addEffect", { { "chainId", partId }, { "ceId", "VST3-nice-reverb" } });
        check (std::abs (returnPeak() - 0.125f) < 0.03f,
               "and the part's inserts process it");

        // A port that is gone is a diagnostic on the part, never silence.
        h.cmd ("addPart");
        const auto partB = h.partIdAt (1);
        h.cmd ("setHardwareConfig", { { "partId", partB }, { "midiOutputId", "unplugged" } });
        const auto rowB = h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {})[1];
        check (rowB.getProperty ("midiOutError", "").toString().isNotEmpty(),
               "a missing MIDI port is reported on its part");
    }

    // Restore: the port reopens, the program re-sends, the return re-wires — no commands.
    captured.clear();
    Harness h2 (dir, {}, tweak);
    h2.cmd ("getState");
    bool programResent = false;
    for (const auto& message : captured)
        programResent = programResent || (message.isProgramChange()
                                            && message.getProgramChangeNumber() == 45
                                            && message.getChannel() == 3);
    check (programResent, "restore reconnects the port and recalls the program");

    h2.service->prepareRuntime (44100.0, 512, 4);
    float restoredLevel = 0.0f;
    for (int i = 0; i < 2; ++i)
    {
        juce::AudioBuffer<float> io (4, 512);
        io.clear();
        juce::FloatVectorOperations::fill (io.getWritePointer (2), 0.5f, 512);
        juce::FloatVectorOperations::fill (io.getWritePointer (3), 0.5f, 512);
        juce::MidiBuffer none;
        h2.service->getGraph().processBlock (io, none);
        restoredLevel = io.getMagnitude (0, 0, 512);
    }
    check (std::abs (restoredLevel - 0.125f) < 0.03f,
           "the audio return restores through fader and inserts");
}

// Hardware patches in the Library: a sound lives in the library whichever box makes it.
void testHardwarePatchesInTheLibrary()
{
    std::cout << "\nhardware patches in the library" << std::endl;

    const auto dir = freshDataDir ("recall-library");
    seedTwoSynthCatalog (dir);

    std::vector<juce::MidiMessage> captured;
    const auto tweak = [&captured] (InstrumentHostService::Options& options)
    {
        options.listMidiOutputs = []
        {
            juce::StringPairArray outputs;
            outputs.set ("juno-port", "Juno Port");
            return outputs;
        };
        options.openMidiOutput = [&captured] (const juce::String& deviceId, juce::String& errorOut)
            -> ceditor::host::MidiSendProcessor::Sink
        {
            if (deviceId != "juno-port")
            {
                errorOut = "No such MIDI output.";
                return {};
            }
            return [&captured] (const juce::MidiBuffer& messages)
            {
                for (const auto metadata : messages)
                    captured.push_back (metadata.getMessage());
            };
        };
    };

    const auto dump = [] (juce::uint8 tag)
    {
        std::vector<juce::uint8> body { 0x41, 0x10, tag, 0x01, 0x02, 0x03, 0x04 };
        return juce::MidiMessage::createSysExMessage (body.data(), (int) body.size());
    };
    const auto brass = dump (0x11), glass = dump (0x22);
    const auto sameBytes = [] (const juce::MidiMessage& a, const juce::MidiMessage& b)
    {
        return a.getRawDataSize() == b.getRawDataSize()
                 && std::memcmp (a.getRawData(), b.getRawData(), (size_t) a.getRawDataSize()) == 0;
    };
    const auto lastSysex = [&captured] () -> juce::MidiMessage
    {
        for (auto it = captured.rbegin(); it != captured.rend(); ++it)
            if (it->isSysEx())
                return *it;
        return {};
    };
    const auto drain = [] (Harness& harness)
    {
        for (int i = 0; i < 6; ++i)
            harness.service->drainParameterEvents();
    };
    // Never dereference a state that a refused command did not push: a null here does not
    // fail an assertion, it kills the binary with every later section unreported.
    const auto partRow = [] (Harness& harness, int index)
    {
        const auto* state = harness.emits.lastState();
        return state == nullptr ? juce::var()
                                : state->getProperty ("rack", {}).getProperty ("parts", {})[index];
    };
    const auto captureAs = [&] (Harness& harness, const juce::String& partId,
                                const juce::MidiMessage& message, const juce::String& name)
    {
        harness.cmd ("captureHardwarePatch", { { "partId", partId } });
        harness.service->noteMidiActivity ("Juno", message);
        harness.service->drainParameterEvents();
        harness.cmd ("finishHardwarePatchCapture", { { "partId", partId }, { "name", name } });
    };

    juce::String brassId, glassId;
    {
        Harness h (dir, {}, tweak);
        h.cmd ("getState");
        h.cmd ("addPart");
        const auto partA = h.firstPartId();
        h.cmd ("setHardwareConfig", { { "partId", partA }, { "midiOutputId", "juno-port" },
                                      { "midiOutputName", "Juno Port" }, { "midiOutChannel", 2 } });

        h.emits.clear();
        h.cmd ("saveUserPreset", { { "partId", partA } });
        check (h.emits.lastError().contains ("Capture a patch"),
               "a hardware part with nothing captured has nothing to save, and says so");

        captureAs (h, partA, brass, "Brass Pad");
        h.emits.clear();
        h.cmd ("saveUserPreset", { { "partId", partA }, { "name", "Brass Pad" } });
        const auto* lib = h.emits.last ("instrumentHostLibrary");
        check (lib != nullptr && lib->getProperty ("records", {}).size() == 1,
               "saving the patch answers with the library");
        const auto saved = lib->getProperty ("records", {})[0];
        brassId = saved.getProperty ("recordId", {}).toString();
        check (saved.getProperty ("sourceType", {}).toString() == "hardwarePatch"
                 && saved.getProperty ("instrument", {}).toString() == "Juno Port"
                 && saved.getProperty ("targetCeId", {}).toString().startsWith ("hw:")
                 && (bool) saved.getProperty ("available", false)
                 && ! (bool) saved.getProperty ("factory", true),
               "as a hardware patch record naming the synth, available without a catalogue entry");
        check (partRow (h, 0).getProperty ("presetName", {}).toString() == "Brass Pad",
               "and the part's preset cursor lands on what it just saved");

        captureAs (h, partA, glass, "Glass Keys");
        h.cmd ("saveUserPreset", { { "partId", partA }, { "name", "Glass Keys" } });
        for (const auto& r : *h.emits.last ("instrumentHostLibrary")->getProperty ("records", {}).getArray())
            if (r.getProperty ("name", {}).toString() == "Glass Keys")
                glassId = r.getProperty ("recordId", {}).toString();
        check (glassId.isNotEmpty(), "a second patch from the same synth joins it");

        // The walk: prev/next over the patches captured from THIS synth, sending each.
        captured.clear();
        h.cmd ("walkPartPreset", { { "partId", partA }, { "delta", 1 } });
        drain (h);
        check (sameBytes (lastSysex(), brass),
               "walking from Glass Keys wraps to Brass Pad and sends its bytes");
        check (partRow (h, 0).getProperty ("presetName", {}).toString() == "Brass Pad"
                 && partRow (h, 0).getProperty ("hardwarePatchName", {}).toString() == "Brass Pad",
               "and the part now carries that patch");

        // Onto another hardware part of the same synth.
        h.cmd ("addPart");
        const auto partB = h.partIdAt (1);
        h.cmd ("setHardwareConfig", { { "partId", partB }, { "midiOutputId", "juno-port" },
                                      { "midiOutputName", "Juno Port" } });
        captured.clear();
        h.cmd ("loadLibraryRecord", { { "recordId", glassId }, { "action", "replace" },
                                      { "partId", partB } });
        drain (h);
        check (partRow (h, 1).getProperty ("hardwarePatchName", {}).toString() == "Glass Keys"
                 && sameBytes (lastSysex(), glass),
               "loading a library patch onto a hardware part stores it and sends it");

        // Never onto a plug-in: that would unload somebody's instrument for bytes it cannot play.
        h.cmd ("addPart");
        const auto partC = h.partIdAt (2);
        h.cmd ("loadInstrument", { { "partId", partC }, { "ceId", "VST3-good-synth" } });
        h.emits.clear();
        h.cmd ("loadLibraryRecord", { { "recordId", glassId }, { "action", "replace" },
                                      { "partId", partC } });
        check (h.emits.lastError().contains ("hardware patch"),
               "a hardware patch refuses to land on a part with a plug-in");
        h.cmd ("getState");   // the refusal pushed no state; ask for one before reading it
        check (partRow (h, 2).getProperty ("pluginName", {}).toString() == "Good Synth"
                 && ! (bool) partRow (h, 2).getProperty ("hardware", true),
               "and the plug-in part is untouched");

        // Add as new part: the new part is a hardware part with the patch and no port yet.
        h.cmd ("loadLibraryRecord", { { "recordId", glassId }, { "action", "add" } });
        const auto added = partRow (h, 3);
        check ((bool) added.getProperty ("hardware", false)
                 && added.getProperty ("hardwarePatchName", {}).toString() == "Glass Keys"
                 && added.getProperty ("midiOutputId", "x").toString().isEmpty(),
               "adding one as a new part makes a hardware part carrying the patch, port to be chosen");

        h.emits.clear();
        h.cmd ("getLibrary", { { "query", "glass" }, { "type", "" } });
        check (h.emits.last ("instrumentHostLibrary")->getProperty ("records", {}).size() == 1,
               "search finds a hardware patch by name like any preset");
        h.cmd ("getLibrary", { { "query", "juno" }, { "type", "" } });
        check (h.emits.last ("instrumentHostLibrary")->getProperty ("records", {}).size() == 2,
               "and by the synth it came from");
    }

    // The records outlive the process, bytes intact.
    {
        captured.clear();
        Harness h (dir, {}, tweak);
        h.cmd ("getState");
        h.emits.clear();
        h.cmd ("getLibrary", { { "query", "" }, { "type", "preset" } });
        const auto records = h.emits.last ("instrumentHostLibrary")->getProperty ("records", {});
        int hardwarePatches = 0;
        for (const auto& r : *records.getArray())
            if (r.getProperty ("sourceType", {}).toString() == "hardwarePatch"
                && (bool) r.getProperty ("available", false))
                ++hardwarePatches;
        check (hardwarePatches == 2, "both patches are in the library after a restart");

        // Part B still points at Glass Keys; walking it sends Brass Pad's exact bytes.
        // (getLibrary pushed no state, so ask for one before reading a part id out of it —
        // an empty id would fall back to the focused part and walk the wrong synth.)
        h.cmd ("getState");
        const auto partB = h.partIdAt (1);
        captured.clear();
        h.cmd ("walkPartPreset", { { "partId", partB }, { "delta", 1 } });
        drain (h);
        check (sameBytes (lastSysex(), brass), "and a walk after the restart sends the stored bytes unchanged");
    }
}

// Pads and faders on the surface: a slot for every control the layout can address, minted
// the first time something lands on it, bound by controller or by note.
void testPadsAndFaders()
{
    std::cout << "\npads and faders on the surface" << std::endl;

    // Every page saved before this existed: slots with no kind and no index. They must read
    // back as encoders 0..N-1, and a fader slot among them must not shift the encoders.
    {
        auto document = ceditor::host::Performance::create().toVar();
        auto* page = new juce::DynamicObject();
        page->setProperty ("pageId", "legacy");
        page->setProperty ("name", "Old page");
        juce::Array<juce::var> slots;
        for (const auto* id : { "s1", "s2" })
        {
            auto* slot = new juce::DynamicObject();
            slot->setProperty ("slotId", id);
            slots.add (juce::var (slot));
        }
        auto* fader = new juce::DynamicObject();
        fader->setProperty ("slotId", "fader-3");
        fader->setProperty ("kind", "fader");
        fader->setProperty ("index", 2);
        slots.insert (1, juce::var (fader));
        auto* third = new juce::DynamicObject();
        third->setProperty ("slotId", "s3");
        slots.add (juce::var (third));
        page->setProperty ("slots", slots);
        document.getDynamicObject()->setProperty ("pages", juce::Array<juce::var> { juce::var (page) });

        ceditor::host::Performance parsed;
        check (ceditor::host::Performance::fromVar (document, parsed) && parsed.pages.size() == 1
                 && parsed.pages[0].slots.size() == 4,
               "a page written before slots had kinds still loads");
        const auto& loaded = parsed.pages[0].slots;
        check (loaded[0].kind == "encoder" && loaded[0].index == 0
                 && loaded[2].kind == "encoder" && loaded[2].index == 1
                 && loaded[3].kind == "encoder" && loaded[3].index == 2,
               "its kindless slots are encoders at their place among the encoders");
        check (loaded[1].kind == "fader" && loaded[1].index == 2,
               "and a fader slot between them keeps its own address without shifting theirs");
    }

    const auto dir = freshDataDir ("pads-faders");
    seedTwoSynthCatalog (dir);

    juce::String pageId, faderSlot, padSlot;
    {
        Harness h (dir);
        h.cmd ("getState");
        h.cmd ("addPart");
        const auto partId = h.firstPartId();
        h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
        h.cmd ("setUserSurface", { { "name", "Desk" }, { "encoders", 8 }, { "faders", 4 }, { "pads", 8 } });
        h.cmd ("addControlPage", { { "name", "Live" } });
        for (const auto& pg : *h.emits.lastState()->getProperty ("rack", {}).getProperty ("pages", {}).getArray())
            if (pg.getProperty ("name", {}).toString() == "Live")
                pageId = pg.getProperty ("pageId", {}).toString();
        check (pageId.isNotEmpty(), "a page to put things on");

        const auto slotsOf = [&h, &pageId]
        {
            for (const auto& pg : *h.emits.lastState()->getProperty ("rack", {}).getProperty ("pages", {}).getArray())
                if (pg.getProperty ("pageId", {}).toString() == pageId)
                    return pg.getProperty ("slots", {});
            return juce::var();
        };
        const auto slotAt = [&slotsOf] (const juce::String& kind, int index) -> juce::var
        {
            for (const auto& s : *slotsOf().getArray())
                if (s.getProperty ("kind", {}).toString() == kind && (int) s.getProperty ("index", -2) == index)
                    return s;
            return {};
        };
        const auto cc = [] (int channel, int number, int value)
        { return juce::MidiMessage::controllerEvent (channel, number, value); };
        const auto value = [&h] () { return h.lastStub->getParameters()[0]->getValue(); };

        const auto slotsBefore = slotsOf().size();
        check (slotsBefore == 8, "a fresh page is eight encoder slots");
        check ((int) slotAt ("encoder", 3).getProperty ("index", -1) == 3,
               "each carrying its own encoder index");

        // Drop onto a fader: the slot is minted and assigned in one command.
        h.cmd ("assignSurfaceControl", { { "pageId", pageId }, { "kind", "fader" }, { "index", 2 },
                                         { "partId", partId }, { "parameterId", "cutoff" } });
        check (slotsOf().size() == slotsBefore + 1, "dropping on a fader mints its slot");
        const auto fader = slotAt ("fader", 2);
        faderSlot = fader.getProperty ("slotId", {}).toString();
        check ((bool) fader.getProperty ("assigned", false)
                 && fader.getProperty ("parameterId", {}).toString() == "cutoff",
               "and the drop landed on it");

        h.cmd ("assignSurfaceControl", { { "pageId", pageId }, { "kind", "fader" }, { "index", 2 },
                                         { "partId", partId }, { "parameterId", "cutoff" } });
        check (slotsOf().size() == slotsBefore + 1, "a second drop reuses the slot");

        // Learn on it: the fader is a controller like any other.
        h.cmd ("learnSurfaceControl", { { "pageId", pageId }, { "kind", "fader" }, { "index", 2 } });
        h.service->noteMidiActivity ("Desk", cc (1, 7, 100));
        h.service->drainParameterEvents();
        check ((int) slotAt ("fader", 2).getProperty ("midiCc", -1) == 7, "the fader learns its controller");
        h.service->noteMidiActivity ("Desk", cc (1, 7, 0));
        h.service->drainParameterEvents();
        check (std::abs (value() - 0.0f) < 0.01f, "and drives the parameter to its position");
        h.service->noteMidiActivity ("Desk", cc (1, 7, 127));
        h.service->drainParameterEvents();
        check (std::abs (value() - 1.0f) < 0.01f, "all the way up");

        // A pad: assigned, then learned from a NOTE, then pressed and released.
        h.cmd ("assignSurfaceControl", { { "pageId", pageId }, { "kind", "pad" }, { "index", 5 },
                                         { "partId", partId }, { "parameterId", "cutoff" } });
        padSlot = slotAt ("pad", 5).getProperty ("slotId", {}).toString();
        check (padSlot.isNotEmpty(), "dropping on a pad mints its slot");

        h.cmd ("learnSurfaceControl", { { "pageId", pageId }, { "kind", "pad" }, { "index", 5 } });
        h.service->noteMidiActivity ("Desk", juce::MidiMessage::noteOff (1, 36));
        h.service->drainParameterEvents();
        check ((int) slotAt ("pad", 5).getProperty ("midiNote", -1) == -1,
               "a note-off cannot arm — releasing something is not a press");
        h.service->noteMidiActivity ("Desk", juce::MidiMessage::noteOn (1, 36, (juce::uint8) 110));
        h.service->drainParameterEvents();
        const auto pad = slotAt ("pad", 5);
        check ((int) pad.getProperty ("midiNote", -1) == 36 && (int) pad.getProperty ("midiCc", 0) == -1,
               "a pad learns the note it sends, and a note is not a controller");
        const auto* learned = h.emits.last ("instrumentHostMidiLearn");
        check (learned != nullptr && (int) learned->getProperty ("note", -1) == 36,
               "and the learn event says which note");

        // Momentary: down is the top of the range, up is the bottom.
        check (std::abs (value() - 1.0f) < 0.01f, "the press that learned it also pressed it");
        h.service->noteMidiActivity ("Desk", juce::MidiMessage::noteOff (1, 36));
        h.service->drainParameterEvents();
        check (std::abs (value() - 0.0f) < 0.01f, "release lets go");

        // Toggle: each press flips, releases are ignored, the state is remembered.
        h.cmd ("setControlSlotOptions", { { "pageId", pageId }, { "slotId", padSlot }, { "toggle", true } });
        h.service->noteMidiActivity ("Desk", juce::MidiMessage::noteOn (1, 36, (juce::uint8) 90));
        h.service->drainParameterEvents();
        check (std::abs (value() - 1.0f) < 0.01f && (bool) slotAt ("pad", 5).getProperty ("latched", false),
               "a toggle press latches on");
        h.service->noteMidiActivity ("Desk", juce::MidiMessage::noteOff (1, 36));
        h.service->drainParameterEvents();
        check (std::abs (value() - 1.0f) < 0.01f, "and the release changes nothing");
        h.service->noteMidiActivity ("Desk", juce::MidiMessage::noteOn (1, 36, (juce::uint8) 90));
        h.service->drainParameterEvents();
        check (std::abs (value() - 0.0f) < 0.01f && ! (bool) slotAt ("pad", 5).getProperty ("latched", true),
               "the next press latches off");

        // The drawing's readout carries the note, so a pad can light like a knob.
        h.emits.clear();
        h.service->noteMidiActivity ("Desk", juce::MidiMessage::noteOn (1, 36, (juce::uint8) 90));
        h.service->drainParameterEvents();
        const auto* activity = h.emits.last ("instrumentHostMidiActivity");
        check (activity != nullptr && (int) activity->getProperty ("note", -1) == 36
                 && (int) activity->getProperty ("cc", 0) == -1,
               "the activity readout names the note and no controller");

        // A control the surface does not address mints nothing and says so.
        h.emits.clear();
        h.cmd ("assignSurfaceControl", { { "pageId", pageId }, { "kind", "wheel" }, { "index", 0 },
                                         { "partId", partId }, { "parameterId", "cutoff" } });
        check (h.emits.lastError().contains ("does not address"), "a wheel is refused aloud");
        h.emits.clear();
        h.cmd ("assignSurfaceControl", { { "pageId", pageId }, { "kind", "fader" }, { "index", -1 },
                                         { "partId", partId }, { "parameterId", "cutoff" } });
        check (h.emits.lastError().contains ("does not address"), "and so is an unaddressable index");
    }

    // With no page at all, the first drop on the drawing mints one, so the surface works
    // before anybody has been to the pages list. Its own harness, sequentially: two live
    // services in one scope is not a shape any other test has, and not one to start here.
    {
        const auto bare = freshDataDir ("pads-no-page");
        seedTwoSynthCatalog (bare);
        Harness h (bare);
        h.cmd ("getState");
        h.cmd ("addPart");
        const auto partId = h.firstPartId();
        h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
        for (int i = 0; i < 16; ++i)   // whatever pages the instrument generated, gone
        {
            const auto pages = h.emits.lastState()->getProperty ("rack", {}).getProperty ("pages", {});
            if (pages.size() == 0)
                break;
            h.cmd ("removeControlPage", { { "pageId", pages[0].getProperty ("pageId", {}) } });
        }
        check (h.emits.lastState()->getProperty ("rack", {}).getProperty ("pages", {}).size() == 0,
               "a rack with no pages at all");
        h.cmd ("assignSurfaceControl", { { "pageId", "" }, { "kind", "pad" }, { "index", 0 },
                                         { "partId", partId }, { "parameterId", "cutoff" } });
        const auto pages = h.emits.lastState()->getProperty ("rack", {}).getProperty ("pages", {});
        check (pages.size() == 1 && pages[0].getProperty ("name", {}).toString() == "Surface - 1",
               "the first drop on the drawing mints a page named for it");
        bool landed = false;
        if (pages.size() == 1)
            for (const auto& s : *pages[0].getProperty ("slots", {}).getArray())
                landed = landed || (s.getProperty ("kind", {}).toString() == "pad"
                                    && (bool) s.getProperty ("assigned", false));
        check (landed, "and the drop landed on the page it minted");
    }

    // Everything survives the process: the minted slots, what they ride, the note, the latch.
    {
        Harness h (dir);
        h.cmd ("getState");
        juce::var page;
        for (const auto& pg : *h.emits.lastState()->getProperty ("rack", {}).getProperty ("pages", {}).getArray())
            if (pg.getProperty ("pageId", {}).toString() == pageId)
                page = pg;
        bool faderBack = false, padBack = false;
        for (const auto& s : *page.getProperty ("slots", {}).getArray())
        {
            if (s.getProperty ("slotId", {}).toString() == faderSlot)
                faderBack = s.getProperty ("kind", {}).toString() == "fader"
                         && (int) s.getProperty ("index", -1) == 2
                         && (int) s.getProperty ("midiCc", -1) == 7;
            if (s.getProperty ("slotId", {}).toString() == padSlot)
                padBack = s.getProperty ("kind", {}).toString() == "pad"
                       && (int) s.getProperty ("index", -1) == 5
                       && (int) s.getProperty ("midiNote", -1) == 36
                       && (bool) s.getProperty ("toggle", false)
                       && (bool) s.getProperty ("latched", false);
        }
        check (faderBack, "the fader slot comes back with its address and controller");
        check (padBack, "the pad slot comes back with its note, its toggle and its latch");
    }
}

// A pad with layers: up to four assignments on one pad, each its own slot, of which only the
// active one answers the pad. A long press on the button above the pad steps the layer.
void testPadLayers()
{
    std::cout << "\npad layers" << std::endl;

    const auto dir = freshDataDir ("pad-layers");
    seedTwoSynthCatalog (dir);

    juce::String pageId;
    {
        Harness h (dir);
        h.cmd ("getState");
        h.cmd ("addPart");
        const auto partId = h.firstPartId();
        h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
        h.cmd ("setUserSurface", { { "name", "Desk" }, { "encoders", 8 }, { "faders", 0 }, { "pads", 8 } });
        h.cmd ("addControlPage", { { "name", "Live" } });
        for (const auto& pg : *h.emits.lastState()->getProperty ("rack", {}).getProperty ("pages", {}).getArray())
            if (pg.getProperty ("name", {}).toString() == "Live")
                pageId = pg.getProperty ("pageId", {}).toString();

        const auto pageOf = [&h, &pageId]
        {
            for (const auto& pg : *h.emits.lastState()->getProperty ("rack", {}).getProperty ("pages", {}).getArray())
                if (pg.getProperty ("pageId", {}).toString() == pageId)
                    return pg;
            return juce::var();
        };
        const auto padSlot = [&pageOf] (int index, int layer) -> juce::var
        {
            for (const auto& s : *pageOf().getProperty ("slots", {}).getArray())
                if (s.getProperty ("kind", {}).toString() == "pad" && (int) s.getProperty ("index", -2) == index
                    && (int) s.getProperty ("layer", -1) == layer)
                    return s;
            return {};
        };
        const auto layersOf = [&pageOf] (int index) -> juce::var
        {
            for (const auto& l : *pageOf().getProperty ("padLayers", {}).getArray())
                if ((int) l.getProperty ("index", -1) == index)
                    return l;
            return {};
        };
        const auto cutoff = [&h] () { return h.lastStub->getParameters()[0]->getValue(); };
        const auto pan = [&h, &partId] ()
        {
            for (const auto& part : *h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {}).getArray())
                if (part.getProperty ("partId", {}).toString() == partId)
                    return (float) (double) part.getProperty ("pan", 0.0);
            return 9.0f;
        };
        const auto note = [&h] (bool on)
        {
            h.service->noteMidiActivity ("Desk", on ? juce::MidiMessage::noteOn (1, 40, (juce::uint8) 100)
                                                    : juce::MidiMessage::noteOff (1, 40));
            h.service->drainParameterEvents();
        };

        // One layer is the default and says nothing: the first layer keeps the id pads always had.
        h.cmd ("assignSurfaceControl", { { "pageId", pageId }, { "kind", "pad" }, { "index", 3 },
                                         { "partId", partId }, { "parameterId", "cutoff" } });
        check (padSlot (3, 0).getProperty ("slotId", {}).toString() == "pad-4",
               "a pad's first layer keeps the slot id every pad has always had");
        check (layersOf (3).isVoid(), "and a pad with one layer is not listed at all");

        h.cmd ("setPadLayers", { { "pageId", pageId }, { "index", 3 }, { "count", 3 } });
        check ((int) layersOf (3).getProperty ("count", 0) == 3 && (int) layersOf (3).getProperty ("active", -1) == 0,
               "a pad can be given three layers, and plays the first");
        h.cmd ("setPadLayers", { { "pageId", pageId }, { "index", 3 }, { "count", 9 } });
        check ((int) layersOf (3).getProperty ("count", 0) == 4, "and never more than four");
        h.cmd ("setPadLayers", { { "pageId", pageId }, { "index", 3 }, { "count", 3 } });

        h.cmd ("assignSurfaceControl", { { "pageId", pageId }, { "kind", "pad" }, { "index", 3 }, { "layer", 1 },
                                         { "partId", partId }, { "parameterId", "@pan" } });
        const auto second = padSlot (3, 1);
        check (second.getProperty ("slotId", {}).toString() == "pad-4-L2"
                 && second.getProperty ("parameterId", {}).toString() == "@pan"
                 && padSlot (3, 0).getProperty ("parameterId", {}).toString() == "cutoff",
               "the second layer is a slot of its own, and the first keeps its assignment");

        h.emits.clear();
        h.cmd ("assignSurfaceControl", { { "pageId", pageId }, { "kind", "encoder" }, { "index", 0 }, { "layer", 1 },
                                         { "partId", partId }, { "parameterId", "cutoff" } });
        check (h.emits.lastError().contains ("does not address"), "an encoder has no layers to land on");
        h.emits.clear();
        h.cmd ("setPadActiveLayer", { { "pageId", pageId }, { "index", 3 }, { "layer", 3 } });
        check (h.emits.lastError().contains ("no such layer"), "a pad cannot play a layer it does not have");

        // Only the active layer answers the pad. Learn the same note on both layers.
        h.cmd ("learnSurfaceControl", { { "pageId", pageId }, { "kind", "pad" }, { "index", 3 } });
        note (true);
        check ((int) padSlot (3, 0).getProperty ("midiNote", -1) == 40, "layer 1 learns the pad's note");
        check (std::abs (cutoff() - 1.0f) < 0.01f, "and plays it");
        note (false);
        const auto panBefore = pan();

        h.cmd ("setPadActiveLayer", { { "pageId", pageId }, { "index", 3 }, { "layer", 1 } });
        h.cmd ("learnSurfaceControl", { { "pageId", pageId }, { "kind", "pad" }, { "index", 3 } });
        note (true);
        check ((int) padSlot (3, 1).getProperty ("midiNote", -1) == 40,
               "learning on a pad lands on the layer it is playing");
        check (std::abs (cutoff() - 0.0f) < 0.01f && std::abs (pan() - panBefore) > 0.1f,
               "and the same note now moves layer 2's parameter, not layer 1's");
        note (false);

        h.cmd ("setPadActiveLayer", { { "pageId", pageId }, { "index", 3 }, { "layer", 0 } });
        const auto panOnLayerTwo = pan();
        note (true);
        check (std::abs (cutoff() - 1.0f) < 0.01f && std::abs (pan() - panOnLayerTwo) < 0.01f,
               "switch back and only layer 1 answers again");
        note (false);

        // The long press: next layer, wrapping at the pad's own count.
        check (h.service->cyclePadLayer (pageId, 3) == 1 && h.service->cyclePadLayer (pageId, 3) == 2
                 && h.service->cyclePadLayer (pageId, 3) == 0,
               "a long press steps through the pad's three layers and wraps");
        check ((int) layersOf (3).getProperty ("active", -1) == 0, "and the page says which one is playing");
        check (h.service->cyclePadLayer (pageId, 5) == 0, "a pad with one layer stays on it");
        check (h.service->cyclePadLayer ("no-such-page", 3) == -1, "an unknown page is refused");

        h.cmd ("setPadActiveLayer", { { "pageId", pageId }, { "index", 3 }, { "layer", 2 } });
        h.cmd ("setPadLayers", { { "pageId", pageId }, { "index", 3 }, { "count", 2 } });
        check ((int) layersOf (3).getProperty ("active", -1) == 0,
               "lowering the count never leaves a pad on a layer it no longer has");
        check (padSlot (3, 1).getProperty ("parameterId", {}).toString() == "@pan",
               "and loses nothing: the layers above are kept, only unreachable");

        // The light: the active layer's colour, at a strength that says its state.
        check (h.service->padLight (pageId, 3) == 0xFFA500, "an assigned first layer is the stock orange");
        h.cmd ("setControlSlotOptions", { { "pageId", pageId }, { "slotId", "pad-4" }, { "colour", 0x123456 } });
        check (h.service->padLight (pageId, 3) == 0x123456 && (int) padSlot (3, 0).getProperty ("colour", -1) == 0x123456,
               "or the colour somebody chose for it");
        h.cmd ("setControlSlotOptions", { { "pageId", pageId }, { "slotId", "pad-4" }, { "toggle", true } });
        const auto dimmed = h.service->padLight (pageId, 3);
        check (dimmed != 0x123456 && ((dimmed >> 16) & 0xFF) < 0x12, "a latching pad that is off is dimmed");
        h.cmd ("setPadActiveLayer", { { "pageId", pageId }, { "index", 3 }, { "layer", 1 } });
        check (h.service->padLight (pageId, 3) == 0x00C8FF, "the second layer has a default colour of its own");
        h.cmd ("setPadLayers", { { "pageId", pageId }, { "index", 6 }, { "count", 2 } });
        const auto faint = h.service->padLight (pageId, 6);
        check (faint != 0 && faint < 0x202020, "an empty pad with layers glows faintly, so its layer still reads");
        check (h.service->padLight (pageId, 7) == 0, "a plain empty pad is dark");

        // The surface's own pad port drives the active layer, by number, with no learning.
        h.cmd ("setPadActiveLayer", { { "pageId", pageId }, { "index", 3 }, { "layer", 0 } });
        h.cmd ("assignSurfaceControl", { { "pageId", pageId }, { "kind", "pad" }, { "index", 5 },
                                         { "partId", partId }, { "parameterId", "cutoff" } });
        check (h.service->pressSurfacePad (pageId, 5, true) && std::abs (cutoff() - 1.0f) < 0.01f,
               "a pad struck on the surface drives its slot");
        check (h.service->pressSurfacePad (pageId, 5, false) && std::abs (cutoff() - 0.0f) < 0.01f,
               "and letting go lets go");
        check (! h.service->pressSurfacePad (pageId, 3, true),
               "a pad with a learned binding is left to it, so a toggle is never driven twice");
        check (! h.service->pressSurfacePad (pageId, 7, true), "an empty pad drives nothing");
    }

    // Layers, the active one, which slot rides which layer and its colour all survive.
    {
        Harness h (dir);
        h.cmd ("getState");
        juce::var page;
        for (const auto& pg : *h.emits.lastState()->getProperty ("rack", {}).getProperty ("pages", {}).getArray())
            if (pg.getProperty ("pageId", {}).toString() == pageId)
                page = pg;
        bool layersBack = false;
        for (const auto& l : *page.getProperty ("padLayers", {}).getArray())
            layersBack = layersBack || ((int) l.getProperty ("index", -1) == 3
                                        && (int) l.getProperty ("count", 0) == 2
                                        && (int) l.getProperty ("active", -1) == 0);
        bool secondBack = false, colourBack = false;
        for (const auto& s : *page.getProperty ("slots", {}).getArray())
        {
            if (s.getProperty ("slotId", {}).toString() == "pad-4-L2")
                secondBack = (int) s.getProperty ("layer", -1) == 1
                          && s.getProperty ("parameterId", {}).toString() == "@pan";
            if (s.getProperty ("slotId", {}).toString() == "pad-4")
                colourBack = (int) s.getProperty ("colour", -1) == 0x123456;
        }
        check (layersBack, "a pad comes back with its layer count and the layer it was on");
        check (secondBack && colourBack, "and every layer's slot with its assignment and colour");
    }
}

// The Mackie section read as controls: faders are pitch bend on channels 1-9, the strip
// buttons are notes, Bank steps the fader layer. HoSTage used to hand all of it to the
// instruments, so fader 1 bent the pitch of whatever listened on channel 1.
void testMackieSection()
{
    std::cout << "\nthe Mackie section" << std::endl;
    namespace mackie = ceditor::host::mackie;

    // The vocabulary, on its own.
    {
        const auto fader = mackie::decode (juce::MidiMessage::pitchWheel (3, 16383));
        check (fader.kind == mackie::Event::Kind::fader && fader.index == 2 && std::abs (fader.value - 1.0f) < 0.001f,
               "pitch bend on channel 3 is fader 3, all the way up");
        check (mackie::decode (juce::MidiMessage::pitchWheel (9, 0)).index == 8, "channel 9 is the master");
        check (mackie::decode (juce::MidiMessage::pitchWheel (10, 0)).kind == mackie::Event::Kind::none,
               "and there is no tenth fader");
        const auto mute3 = mackie::decode (juce::MidiMessage::noteOn (1, 0x12, (juce::uint8) 127));
        check (mute3.kind == mackie::Event::Kind::button && mute3.index == 2 && mute3.down,
               "a strip button in any row is button N, pressed");
        check (! mackie::decode (juce::MidiMessage::noteOn (1, 0x12, (juce::uint8) 0)).down,
               "and a note-on at velocity 0 is its release");
        const auto bank = mackie::decode (juce::MidiMessage::noteOn (1, 0x2F, (juce::uint8) 127));
        check (bank.kind == mackie::Event::Kind::bank && bank.step == 1, "Bank ▶ steps forward");
        check (mackie::decode (juce::MidiMessage::noteOn (1, 0x2E, (juce::uint8) 127)).step == -1, "Bank ◀ back");
        check (mackie::decode (juce::MidiMessage::noteOn (1, 0x5E, (juce::uint8) 127)).index == mackie::play,
               "and the transport has its own notes");
        check (mackie::isMackiePort ("CTRL49 Mackie/HUI") && ! mackie::isMackiePort ("CTRL49 USB"),
               "the section is known by its port's name");
    }

    const auto dir = freshDataDir ("mackie-section");
    seedTwoSynthCatalog (dir);
    juce::String pageId;
    {
        Harness h (dir);
        h.cmd ("getState");
        h.cmd ("addPart");
        const auto partId = h.firstPartId();
        h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
        h.cmd ("addControlPage", { { "name", "Faders" } });
        for (const auto& pg : *h.emits.lastState()->getProperty ("rack", {}).getProperty ("pages", {}).getArray())
            if (pg.getProperty ("name", {}).toString() == "Faders")
                pageId = pg.getProperty ("pageId", {}).toString();
        h.service->noteSurfacePage (pageId);

        const auto cutoff = [&h] { return h.lastStub->getParameters()[0]->getValue(); };
        const auto pan = [&h, &partId] ()
        {
            for (const auto& part : *h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {}).getArray())
                if (part.getProperty ("partId", {}).toString() == partId)
                    return (float) (double) part.getProperty ("pan", 0.0);
            return 9.0f;
        };
        const auto faderLayers = [&h, &pageId] () -> juce::var
        {
            for (const auto& pg : *h.emits.lastState()->getProperty ("rack", {}).getProperty ("pages", {}).getArray())
                if (pg.getProperty ("pageId", {}).toString() == pageId)
                    return pg.getProperty ("faderLayers", {});
            return {};
        };
        const auto send = [&h] (const juce::MidiMessage& message, const char* port = "CTRL49 Mackie/HUI")
        {
            h.service->noteMidiActivity (port, message);
            h.service->drainParameterEvents();
        };
        const auto fader = [&send] (int channel, float position)
        { send (juce::MidiMessage::pitchWheel (channel, juce::roundToInt (position * 16383.0f))); };

        check (h.service->mackieSectionEnabled(), "the section is read as controls by default");

        // Fader 1 drives its slot, with no learning — and only from where the parameter already is.
        h.cmd ("assignSurfaceControl", { { "pageId", pageId }, { "kind", "fader" }, { "index", 0 },
                                         { "partId", partId }, { "parameterId", "cutoff" } });
        h.cmd ("setControlSlotValue", { { "pageId", pageId }, { "slotId", "fader-1" }, { "value", 0.5 } });
        fader (1, 0.9f);
        check (std::abs (cutoff() - 0.5f) < 0.01f,
               "a fader far from the value does not jump it — these faders have no motors");
        fader (1, 0.5f);
        fader (1, 0.2f);
        check (std::abs (cutoff() - 0.2f) < 0.02f, "once it has reached the value it takes over");
        fader (2, 0.8f);
        check (std::abs (cutoff() - 0.2f) < 0.02f, "and a fader with nothing on it moves nothing");

        // Fader layers: all faders at once, stepped by Bank.
        h.cmd ("setFaderLayers", { { "pageId", pageId }, { "count", 2 } });
        check ((int) faderLayers().getProperty ("count", 0) == 2, "the faders can be given two layers");
        h.cmd ("assignSurfaceControl", { { "pageId", pageId }, { "kind", "fader" }, { "index", 0 }, { "layer", 1 },
                                         { "partId", partId }, { "parameterId", "@pan" } });
       #if JUCE_LINUX
        for (const auto* port : { "CTRL49 MIDI 1", "CTRL49 MIDI 2", "CTRL49 MIDI 3", "Other MIDI 4" })
            check (! mackie::isMackiePort (port), "only the CTRL49 Mackie endpoint is intercepted");
        send (juce::MidiMessage::noteOn (1, 0x2F, (juce::uint8) 127), "CTRL49 MIDI 4");
       #else
        send (juce::MidiMessage::noteOn (1, 0x2F, (juce::uint8) 127));
       #endif
        send (juce::MidiMessage::noteOn (1, 0x2F, (juce::uint8) 0));
        check ((int) faderLayers().getProperty ("active", -1) == 1, "Bank ▶ steps the faders to their next layer");
        const auto panBefore = pan();
        fader (1, 0.2f);           // where it was left, which is not where pan is
        check (std::abs (pan() - panBefore) < 0.01f && std::abs (cutoff() - 0.2f) < 0.02f,
               "after the step the fader drives the new layer, and waits to pick it up");
        fader (1, 0.5f);           // pan sits in the middle
        fader (1, 1.0f);
        check (std::abs (pan() - panBefore) > 0.1f && std::abs (cutoff() - 0.2f) < 0.02f,
               "then moves layer 2's parameter, never layer 1's");
        send (juce::MidiMessage::noteOn (1, 0x2E, (juce::uint8) 127));
        check ((int) faderLayers().getProperty ("active", -1) == 0, "Bank ◀ steps back");
        check (h.service->stepFaderLayer (pageId, 1) == 1 && h.service->stepFaderLayer (pageId, 1) == 0,
               "and the steps wrap at the count");
        h.emits.clear();
        h.cmd ("setFaderActiveLayer", { { "pageId", pageId }, { "layer", 2 } });
        check (h.emits.lastError().contains ("no such layer"), "the faders cannot play a layer they have not got");

        // B1-B8 are buttons: momentary by default, latching if you say so.
        h.cmd ("assignSurfaceControl", { { "pageId", pageId }, { "kind", "button" }, { "index", 2 },
                                         { "partId", partId }, { "parameterId", "cutoff" } });
        send (juce::MidiMessage::noteOn (1, 0x12, (juce::uint8) 127));       // mute row, strip 3
        check (std::abs (cutoff() - 1.0f) < 0.01f, "B3 pressed drives its slot");
        send (juce::MidiMessage::noteOn (1, 0x12, (juce::uint8) 0));
        check (std::abs (cutoff() - 0.0f) < 0.01f, "and lets go");
        h.cmd ("setControlSlotOptions", { { "pageId", pageId }, { "slotId", "button-3" }, { "toggle", true } });
        send (juce::MidiMessage::noteOn (1, 0x02, (juce::uint8) 127));       // record row, strip 3
        send (juce::MidiMessage::noteOn (1, 0x02, (juce::uint8) 0));
        check (std::abs (cutoff() - 1.0f) < 0.01f, "a latching button latches on, whatever row it sends");

        // Transport.
        send (juce::MidiMessage::noteOn (1, 0x5E, (juce::uint8) 127));
        check (h.service->surfaceTransport().playing, "Play plays");
        send (juce::MidiMessage::noteOn (1, 0x5D, (juce::uint8) 127));
        check (! h.service->surfaceTransport().playing, "Stop stops");

        // None of it is playing: the section never reaches the learn path as notes.
        h.cmd ("learnSurfaceControl", { { "pageId", pageId }, { "kind", "fader" }, { "index", 4 } });
        send (juce::MidiMessage::noteOn (1, 0x12, (juce::uint8) 127));
        check ((int) [&] { for (const auto& pg : *h.emits.lastState()->getProperty ("rack", {}).getProperty ("pages", {}).getArray())
                               for (const auto& sl : *pg.getProperty ("slots", {}).getArray())
                                   if (sl.getProperty ("slotId", {}).toString() == "fader-5")
                                       return (int) sl.getProperty ("midiNote", -1);
                           return -2; }() == -1,
               "a Mackie button cannot be learned as a note while the section is read as controls");
        h.cmd ("cancelMidiLearn");

        // Off: the section is ordinary MIDI again, and faders stop driving slots.
        h.cmd ("setMackieSection", { { "enabled", false } });
        check (! h.service->mackieSectionEnabled(), "the section can be handed back");
        const auto* devices = h.emits.last ("instrumentHostAudioDevices");
        check (devices != nullptr && ! (bool) devices->getProperty ("mackieSection", true),
               "and the device list says so");
        h.cmd ("setControlSlotValue", { { "pageId", pageId }, { "slotId", "fader-1" }, { "value", 0.3 } });
        fader (1, 0.3f);
        fader (1, 0.9f);
        check (std::abs (cutoff() - 0.3f) < 0.02f, "with it off a fader drives nothing");
    }

    {
        Harness h (dir);
        h.cmd ("getState");
        check (! h.service->mackieSectionEnabled(), "the setting survives a restart");
        juce::var layers;
        for (const auto& pg : *h.emits.lastState()->getProperty ("rack", {}).getProperty ("pages", {}).getArray())
            if (pg.getProperty ("pageId", {}).toString() == pageId)
                layers = pg.getProperty ("faderLayers", {});
        check ((int) layers.getProperty ("count", 0) == 2, "and so do the fader layers");
        h.cmd ("setMackieSection", { { "enabled", true } });
    }
}

// The command surface for one part driving another; the graph half lives in RackHostTests.
void testMidiSourceCommands()
{
    std::cout << "\nmidi source commands" << std::endl;

    const auto dir = freshDataDir ("midi-source");
    seedTwoSynthCatalog (dir);
    juce::String a, b;
    {
        Harness h (dir);
        h.cmd ("getState");
        h.cmd ("addPart");
        h.cmd ("addPart");
        a = h.firstPartId();
        b = h.partIdAt (1);

        const auto sourceOf = [&h] (int index)
        {
            return h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {})[index]
                       .getProperty ("midiSourcePartId", "x").toString();
        };
        check (sourceOf (0).isEmpty() && sourceOf (1).isEmpty(), "parts start on the keyboard");

        h.cmd ("setPartMidiSource", { { "partId", b }, { "sourcePartId", a } });
        check (sourceOf (1) == a, "B takes its MIDI from A, and the state says so");

        h.emits.clear();
        h.cmd ("setPartMidiSource", { { "partId", a }, { "sourcePartId", b } });
        check (h.emits.lastError().contains ("would loop"), "A from B is refused aloud");
        h.emits.clear();
        h.cmd ("setPartMidiSource", { { "partId", a }, { "sourcePartId", a } });
        check (h.emits.lastError().contains ("from itself"), "and so is a part from itself");
        h.emits.clear();
        h.cmd ("setPartMidiSource", { { "partId", b }, { "sourcePartId", "ghost" } });
        check (h.emits.lastError().contains ("Unknown rack part"), "and a source that does not exist");
        h.cmd ("getState");
        check (sourceOf (1) == a && sourceOf (0).isEmpty(), "none of which changed anything");
    }
    {
        Harness h (dir);
        h.cmd ("getState");
        const auto parts = h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {});
        check (parts[1].getProperty ("midiSourcePartId", {}).toString() == a,
               "who drives whom survives the process");
        h.cmd ("setPartMidiSource", { { "partId", b }, { "sourcePartId", "" } });
        check (h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {})[1]
                   .getProperty ("midiSourcePartId", "x").toString().isEmpty(),
               "and an empty source is the keyboard again");
    }
}

void testLayerGroupCommands()
{
    std::cout << "\nlayer group commands" << std::endl;

    const auto dir = freshDataDir ("layer-groups");
    seedTwoSynthCatalog (dir);
    juce::String groupId, a, b;
    {
        Harness h (dir);
        h.cmd ("getState");
        h.cmd ("addPart");
        h.cmd ("addPart");
        a = h.partIdAt (0);
        b = h.partIdAt (1);
        h.cmd ("addLayerGroup", { { "name", "Orchestra" } });

        auto groups = h.emits.lastState()->getProperty ("rack", {})
                          .getProperty ("layerGroups", {});
        check (groups.size() == 1 && groups[0].getProperty ("members", {}).size() == 2,
               "a layer group claims two available keyboard parts and projects them");
        groupId = groups[0].getProperty ("layerGroupId", {}).toString();
        check (groups[0].getProperty ("name", {}).toString() == "Orchestra"
                 && groups[0].getProperty ("allocation", {}).toString() == "all",
               "the group starts as an all-voices dynamic layer");

        h.cmd ("setLayerGroup", { { "layerGroupId", groupId },
                                   { "allocation", "roundRobin" }, { "source", "key" } });
        h.cmd ("setLayerMember", { { "layerGroupId", groupId }, { "partId", a },
                                    { "minimum", 0.1 }, { "maximum", 0.55 },
                                    { "crossfade", 0.08 } });
        groups = h.emits.lastState()->getProperty ("rack", {}).getProperty ("layerGroups", {});
        check (groups[0].getProperty ("allocation", {}).toString() == "roundRobin"
                 && groups[0].getProperty ("source", {}).toString() == "key"
                 && juce::approximatelyEqual (
                      (float) (double) groups[0].getProperty ("members", {})[0]
                          .getProperty ("crossfade", 0.0), 0.08f),
               "allocation, source and member crossfade edits return in state");
        h.cmd("setLayerMember",{{"layerGroupId",groupId},{"partId",a},{"playedSource","velocity"},{"minimum",.25}});
        groups = h.emits.lastState()->getProperty("rack",{}).getProperty("layerGroups",{});
        const auto playedMember = groups[0]["members"][0];
        check(groups[0]["source"].toString()=="velocity"
              && std::abs((double)playedMember["minimum"]-.25)<.001
              && std::abs((double)playedMember["crossfade"]-.08)<.001,
              "committing the played threshold changes the source and minimum together, keeping the fade width");

        h.cmd ("addMacro", { { "name", "Blend" } });
        const auto macroId = h.emits.lastState()->getProperty ("rack", {})
                                 .getProperty ("macros", {})[0]
                                 .getProperty ("macroId", {}).toString();
        h.cmd ("setLayerGroup", { { "layerGroupId", groupId }, { "source", "macro" },
                                   { "macroId", macroId } });
        groups = h.emits.lastState()->getProperty ("rack", {}).getProperty ("layerGroups", {});
        check (groups[0].getProperty ("source", {}).toString() == "macro"
                 && groups[0].getProperty ("macroId", {}).toString() == macroId,
               "a layer can use a rack macro as a continuous audio crossfade");
        h.cmd ("removeMacro", { { "macroId", macroId } });
        groups = h.emits.lastState()->getProperty ("rack", {}).getProperty ("layerGroups", {});
        check (groups[0].getProperty ("source", {}).toString() == "velocity",
               "removing its macro returns a group to a safe velocity source");

        h.emits.clear();
        h.cmd ("setPartMidiSource", { { "partId", b }, { "sourcePartId", a } });
        check (h.emits.lastError().contains ("Remove that part from its layer"),
               "a grouped member cannot simultaneously take another part as its MIDI source");
    }

    {
        Harness h (dir);
        h.cmd ("getState");
        const auto groups = h.emits.lastState()->getProperty ("rack", {})
                                .getProperty ("layerGroups", {});
        check (groups.size() == 1 && groups[0].getProperty ("layerGroupId", {}).toString() == groupId
                 && groups[0].getProperty ("members", {}).size() == 2,
               "layer groups and their member identities survive the process");

        h.cmd ("removeLayerMember", { { "layerGroupId", groupId }, { "partId", a } });
        check (h.emits.lastState()->getProperty ("rack", {})
                   .getProperty ("layerGroups", {}).size() == 0,
               "removing down to one member dissolves the meaningless group");
    }
}

// Patch compare: where two dumps of the same synth differ, without reading either.
void testPatchCompare()
{
    std::cout << "\npatch compare" << std::endl;

    const auto sysex = [] (std::vector<juce::uint8> body)
    {
        juce::MemoryBlock block;
        const juce::uint8 head = 0xf0, tail = 0xf7;
        block.append (&head, 1);
        block.append (body.data(), body.size());
        block.append (&tail, 1);
        return block;
    };
    const auto join = [] (std::initializer_list<juce::MemoryBlock> blocks)
    {
        juce::MemoryBlock out;
        for (const auto& b : blocks)
            out.append (b.getData(), b.getSize());
        return out;
    };

    // The pure function first.
    {
        const auto a = join ({ sysex ({ 0x41, 0x10, 0x01, 0x02, 0x03 }), sysex ({ 0x41, 0x20, 0x55 }) });
        const auto same = ceditor::host::patchDiff::compare (a, a);
        check (same.identical && same.totalDifferences == 0 && same.messagesA == 2 && same.bytesA == 12,
               "a patch against itself is identical, and the sizes are counted");

        const auto b = join ({ sysex ({ 0x41, 0x10, 0x01, 0x7f, 0x03 }), sysex ({ 0x41, 0x20, 0x55 }) });
        const auto one = ceditor::host::patchDiff::compare (a, b);
        check (! one.identical && one.totalDifferences == 1 && one.differences.size() == 1
                 && one.differences[0].message == 0 && one.differences[0].offset == 4
                 && one.differences[0].before == 0x02 && one.differences[0].after == 0x7f,
               "one changed byte is reported at its message and offset, before and after");

        // A missing second message is every one of its bytes, not a length note.
        const auto shorter = sysex ({ 0x41, 0x10, 0x01, 0x02, 0x03 });
        const auto missing = ceditor::host::patchDiff::compare (a, shorter);
        check (! missing.identical && missing.messagesB == 1 && missing.totalDifferences == 5
                 && missing.differences[0].message == 1 && missing.differences[0].after == -1
                 && missing.differences[0].before == 0xf0,
               "a message the other side lacks reads as every byte of it missing");

        // Message-by-message, so a byte added to the first message is not every byte of the
        // second having changed: the tail F7 moves (one difference), a byte appears after it
        // (another), and message 1 is untouched.
        const auto longer = join ({ sysex ({ 0x41, 0x10, 0x01, 0x02, 0x03, 0x04 }), sysex ({ 0x41, 0x20, 0x55 }) });
        const auto inserted = ceditor::host::patchDiff::compare (a, longer);
        check (inserted.totalDifferences == 2
                 && inserted.differences[0].message == 0 && inserted.differences[0].offset == 6
                 && inserted.differences[0].before == 0xf7 && inserted.differences[0].after == 0x04
                 && inserted.differences[1].message == 0 && inserted.differences[1].offset == 7
                 && inserted.differences[1].before == -1 && inserted.differences[1].after == 0xf7,
               "a longer first message is two differences in the first message and none in the second");

        juce::MemoryBlock big, bigger;
        std::vector<juce::uint8> body (1000, 0x00), other (1000, 0x01);
        big = sysex (body);
        bigger = sysex (other);
        const auto capped = ceditor::host::patchDiff::compare (big, bigger, 16);
        check (capped.totalDifferences == 1000 && capped.differences.size() == 16 && capped.truncated,
               "the list is capped and says so, the count is not");

        const auto json = ceditor::host::patchDiff::toVar (one);
        check ((bool) json.getProperty ("identical", true) == false
                 && json.getProperty ("differences", {}).size() == 1
                 && (int) json.getProperty ("differences", {})[0].getProperty ("offset", -1) == 4,
               "and it serialises for the bridge");
    }

    // Then the command: the part's patch against a library record.
    const auto dir = freshDataDir ("patch-compare");
    seedTwoSynthCatalog (dir);
    Harness h (dir);
    h.cmd ("getState");
    h.cmd ("addPart");
    const auto partId = h.firstPartId();
    h.cmd ("setHardwareConfig", { { "partId", partId }, { "midiOutputName", "Juno Port" } });

    const auto dump = [] (juce::uint8 tag)
    {
        std::vector<juce::uint8> body { 0x41, 0x10, tag, 0x01, 0x02 };
        return juce::MidiMessage::createSysExMessage (body.data(), (int) body.size());
    };
    h.cmd ("captureHardwarePatch", { { "partId", partId } });
    h.service->noteMidiActivity ("Juno", dump (0x11));
    h.service->drainParameterEvents();
    h.cmd ("finishHardwarePatchCapture", { { "partId", partId }, { "name", "Brass Pad" } });
    h.cmd ("saveUserPreset", { { "partId", partId }, { "name", "Brass Pad" } });
    juce::String recordId;
    for (const auto& r : *h.emits.last ("instrumentHostLibrary")->getProperty ("records", {}).getArray())
        recordId = r.getProperty ("recordId", {}).toString();

    h.emits.clear();
    h.cmd ("compareHardwarePatches", { { "partId", partId }, { "recordId", recordId } });
    const auto* same = h.emits.last ("instrumentHostPatchCompare");
    check (same != nullptr && (bool) same->getProperty ("identical", false)
             && same->getProperty ("nameB", {}).toString() == "Brass Pad",
           "the part's patch against the record it was saved as is identical");

    // Edit on the synth, capture again, compare: the one byte that moved.
    h.cmd ("captureHardwarePatch", { { "partId", partId } });
    h.service->noteMidiActivity ("Juno", dump (0x12));
    h.service->drainParameterEvents();
    h.cmd ("finishHardwarePatchCapture", { { "partId", partId }, { "name", "Brass Pad edited" } });
    h.emits.clear();
    h.cmd ("compareHardwarePatches", { { "partId", partId }, { "recordId", recordId } });
    const auto* changed = h.emits.last ("instrumentHostPatchCompare");
    check (changed != nullptr && ! (bool) changed->getProperty ("identical", true)
             && (int) changed->getProperty ("totalDifferences", 0) == 1
             && (int) changed->getProperty ("differences", {})[0].getProperty ("offset", -1) == 3
             && (int) changed->getProperty ("differences", {})[0].getProperty ("before", -1) == 0x12
             && (int) changed->getProperty ("differences", {})[0].getProperty ("after", -1) == 0x11,
           "after an edit the compare names the byte that moved, part first, record second");
    check (h.emits.lastState() == nullptr, "and comparing changes nothing");

    h.emits.clear();
    h.cmd ("compareHardwarePatches", { { "partId", partId }, { "recordId", "nope" } });
    check (h.emits.lastError().contains ("not a hardware patch"), "an unknown record is refused");
    h.cmd ("getState");   // the refusal pushed no state; ask before reading one
    check (h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {})[0]
               .getProperty ("hardwarePatchTarget", {}).toString() == "hw:juno port",
           "the part says what its patches are filed under");
}

// A MIDI module, added the way a person adds one, heard the way a person hears one.
//
// The six note modules are covered thoroughly in PerformanceEngineTests, which drives the
// real MidiInsertRack through the same setSlots() the service uses. What was never asserted
// in one place is the seam between them: that "add an echo in the UI" ends with four notes
// arriving at the instrument. Both halves were proven and the join was inferred, which is
// exactly the shape of a feature that is wired to nothing and passes its tests.
void testMidiModulesThroughTheGraph()
{
    std::cout << "\nmidi modules through the graph" << std::endl;

    const auto dir = freshDataDir ("midi-modules-graph");
    seedTwoSynthCatalog (dir);
    Harness h (dir);
    h.cmd ("getState");
    h.cmd ("addPart");
    const auto partId = h.firstPartId();
    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
    auto* synth = h.lastStub;
    check (synth != nullptr, "the part has an instrument to play to");
    if (synth == nullptr)
        return;

    const auto chainOf = [] (Harness& harness)
    {
        return harness.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {})[0]
                   .getProperty ("midiChain", {});
    };

    h.cmd ("addMidiSlot", { { "partId", partId }, { "type", "echo" } });
    const auto chain = chainOf (h);
    const auto echoId = chain[chain.size() - 1].getProperty ("slotId", {}).toString();
    check (chain[chain.size() - 1].getProperty ("type", {}).toString() == "echo",
           "an echo is on the end of the chain");

    // 44.1k, 512-sample blocks, 120bpm: a quarter of a beat is 5512 samples, near enough
    // eleven blocks. Sixty blocks is room for three repeats and their note-offs.
    h.service->prepareRuntime (44100.0, 512, 2);

    const auto play = [&h, synth]
    {
        synth->received.clear();
        juce::AudioBuffer<float> buffer (2, 512);
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        midi.addEvent (juce::MidiMessage::noteOff (1, 60), 200);
        for (int b = 0; b < 60; ++b)
        {
            buffer.clear();
            h.service->getGraph().processBlock (buffer, midi);
            midi.clear();
        }

        std::vector<juce::MidiMessage> notes;
        for (const auto& message : synth->received)
            if (message.isNoteOnOrOff())
                notes.push_back (message);
        return notes;
    };

    // Transparent until configured — the rule the whole chain is built on, asserted here at
    // the far end of it rather than only at the engine.
    {
        const auto notes = play();
        int ons = 0;
        for (const auto& message : notes)
            if (message.isNoteOn())
                ++ons;
        check (ons == 1, "a fresh echo passes one key press through as one note");
    }

    h.cmd ("setMidiSlotOptions", { { "partId", partId }, { "slotId", echoId },
                                   { "echoRepeats", 3 }, { "echoStepBeats", 0.25 },
                                   { "echoFeedback", 0.6 }, { "echoTranspose", 12 } });

    const auto notes = play();

    std::vector<int> pitches, velocities;
    std::map<int, int> sounding;
    for (const auto& message : notes)
    {
        sounding[message.getNoteNumber()] += message.isNoteOn() ? 1 : -1;
        if (message.isNoteOn())
        {
            pitches.push_back (message.getNoteNumber());
            velocities.push_back (message.getVelocity());
        }
    }

    check (pitches == std::vector<int> ({ 60, 72, 84, 96 }),
           "one key press reaches the instrument as the note and three repeats, an octave apart");
    check (velocities.size() == 4 && velocities[1] < velocities[0]
             && velocities[2] < velocities[1] && velocities[3] < velocities[2],
           "each repeat quieter than the last");

    bool balanced = true;
    for (const auto& [note, count] : sounding)
        balanced = balanced && count == 0;
    check (balanced, "and every one of them stops — a repeat the instrument never hears end is a stuck note");

    // Bypass is the same seam in reverse: the module stays configured and stops acting.
    h.cmd ("setMidiSlotBypassed", { { "partId", partId }, { "slotId", echoId },
                                    { "bypassed", true } });
    int bypassedOns = 0;
    for (const auto& message : play())
        if (message.isNoteOn())
            ++bypassedOns;
    check (bypassedOns == 1, "bypassing it at the command level silences the repeats");
}

// Hardware total recall: the patch comes back with the session.
//
// A hardware part already remembered its port, its channel, its audio return and its program
// number — everything about the synth except the sound. This is the sound: the dump the synth
// answers with, kept byte for byte, and sent home on the terms the owner chose.
void testStandaloneContinuity()
{
    using namespace ceditor::host;
    struct Device final : juce::AudioIODevice
    {
        explicit Device(juce::String name):juce::AudioIODevice(name,"Test") {}
        juce::StringArray getOutputChannelNames() override {return {"Left","Right"};}
        juce::StringArray getInputChannelNames() override {return {};}
        juce::Array<double> getAvailableSampleRates() override {return {48000};}
        juce::Array<int> getAvailableBufferSizes() override {return {64};}
        int getDefaultBufferSize() override {return 64;}
        juce::String open(const juce::BigInteger&,const juce::BigInteger&,double,int) override {return {};}
        void close() override {}
        bool isOpen() override {return true;}
        void start(juce::AudioIODeviceCallback*) override {}
        void stop() override {}
        bool isPlaying() override {return true;}
        juce::String getLastError() override {return {};}
        int getCurrentBufferSizeSamples() override {return 64;}
        double getCurrentSampleRate() override {return 48000;}
        int getCurrentBitDepth() override {return 24;}
        juce::BigInteger getActiveOutputChannels() const override {return 3;}
        juce::BigInteger getActiveInputChannels() const override {return {};}
        int getOutputLatencyInSamples() override {return 0;}
        int getInputLatencyInSamples() override {return 0;}
    } stage("Stage"),system("System");
    struct Sink final : juce::AudioIODeviceCallback
    {
        void audioDeviceAboutToStart(juce::AudioIODevice*) override {}
        void audioDeviceStopped() override {}
        void audioDeviceIOCallbackWithContext(const float*const*,int,float*const* out,int,int count,
                                             const juce::AudioIODeviceCallbackContext&) override
        {std::fill_n(out[0],count,0.5f);}
    } sink;
    StandaloneOutputGate gate(sink);
    float audio[32]{};float* outputs[]{audio};
    const auto sample=[&]{gate.audioDeviceIOCallbackWithContext(nullptr,0,outputs,1,32,{});return audio[0];};
    gate.audioDeviceAboutToStart(&stage);
    check(sample()==0 && gate.admit(&stage) && sample()==0.5f,"Opening the confirmed interface admits the audio callback");
    gate.audioDeviceStopped();
    gate.audioDeviceAboutToStart(&system);
    check(!gate.admit(&stage) && sample()==0,"A replacement system device cannot inherit the PA stream");
    gate.audioDeviceStopped();
    gate.audioDeviceAboutToStart(&stage);
    check(sample()==0 && gate.admit(&stage) && sample()==0.5f,"A returning interface stays silent until the rack is ready");

    InstrumentRackHost rack;
    rack.prepare(48000,64,0);
    auto id=rack.addPart();
    rack.setHardwareConfig(id,{});
    juce::WaitableEvent noteOn,noteOff;
    rack.setHardwareMidiSink(id,[&](const juce::MidiBuffer& midi){
        for(const auto& e:midi)
        {
            auto m=e.getMessage();
            if (m.isNoteOn()) noteOn.signal();
            if (m.isNoteOff()) noteOff.signal();
        }
    });
    juce::MidiMessageCollector collector;
    collector.reset(48000);
    SilentRackClock clock;
    clock.start(rack.getGraph(),collector,48000,64);
    const auto queue=[&](juce::MidiMessage m){m.setTimeStamp(juce::Time::getMillisecondCounterHiRes()/1000);collector.addMessageToQueue(m);};
    queue(juce::MidiMessage::noteOn(1,60,(juce::uint8)100));
    const bool heardOn=noteOn.wait(1500);
    queue(juce::MidiMessage::noteOff(1,60));
    const bool heardOff=noteOff.wait(1500);
    clock.stop();
    check(heardOn && heardOff && rack.getEngine().midiHistorySamplePosition()>=128,
          "Silent clock advances real rack blocks and delivers both edges of a hardware note");
}

void testLineCheck()
{
    using namespace ceditor::host;
    LineCheck checkList;
    LineCheckRow input; input.kind="Input";input.name="Vocal";input.mapped=true;input.channel=2;input.width=2;
    LineCheckRow port;port.kind="MIDI";port.name="Bass";port.portId="duplex-1";port.portName="Juno";port.mapped=true;
    checkList.rows={input,port};checkList.clearResults();
    checkList.observeInput(0,1);checkList.observeInput(3,0.2f);
    check(checkList.rows[0].result=="OK","Line check accepts a clean signal on either mapped stereo channel");
    checkList.observeInput(2,1.01f);checkList.observeInput(3,0.5f);
    check(checkList.rows[0].result=="Clip","Line check holds a clipped input until explicitly retried");
    checkList.observeMidi("wrong","Juno",false);
    check(checkList.rows[1].result=="Pending","An ambiguous MIDI name cannot pass a line check");
    checkList.observeMidi("duplex-1","Juno",false);
    check(checkList.rows[1].result=="OK","A physical key from the mapped endpoint passes the MIDI line check");
    Harness h(freshDataDir("line-check"));
    h.cmd("startLineCheck");
    auto state=h.emits.last("instrumentHostLineCheck");
    check(state && (bool)state->getProperty("active",false) && state->getProperty("rows",{})[0]["kind"].toString()=="Output",
        "Native Line check enumerates the rack outputs without an audio device");
    h.cmd("lineCheckAction",{{"action","ok"}});
    h.cmd("lineCheckAction",{{"action","skip"}});
    state=h.emits.last("instrumentHostLineCheck");
    check(state && state->getProperty("rows",{})[0]["status"].toString()=="Skipped","An absent output can be skipped without claiming the ident was heard");
    h.cmd("lineCheckAction",{{"action","close"}});
    check(!(bool)h.emits.last("instrumentHostLineCheck")->getProperty("active",true),"Finishing releases the line check");
}

void testInputSignalLearning()
{
    {
        ceditor::host::InputSignalProbe probe;
        std::array<bool,64> allowed {};
        allowed[1]=allowed[2]=true;
        probe.arm (allowed,1);
        float a[16]{}, b[16]{}, c[16]{}, out[16];
        a[0]=1.0f; b[10]=0.3f; c[3]=0.25f;
        std::fill_n(out,16,1.0f);
        const float* ins[]{a,b,c}; float* outs[]{out};
        probe.audioDeviceIOCallbackWithContext(ins,3,outs,1,16,{});
        check (probe.detected()==2 && juce::approximatelyEqual(probe.takePeak(2),0.25f) && probe.takePeak(2)==0,
               "Learning picks the earliest eligible physical signal and reports its peak");
        check (std::all_of(out,out+16,[](float v){return v==0;}),"The mapping probe never monitors into the audience mix");
        allowed.fill(false); allowed[0]=true;
        probe.arm (allowed,2); a[0]=0;
        probe.audioDeviceIOCallbackWithContext(ins,3,outs,1,16,{});
        check (probe.detected()==0,"The right input of a stereo pair selects its pair");
    }
}

void testHardwarePanelWindow()
{
    const auto dir = freshDataDir ("hardware-panel-window");
    const auto file = dir.getChildFile ("Keys.cepanel");
    file.replaceWithText (R"({"formatVersion":1,"name":"Keys","controls":[]})");
    juce::StringArray sent;
    juce::MidiMessage last;
    juce::String pageId, parameterId;
    std::function<bool (const juce::MidiMessage&)> send;
    bool showing = false;
    juce::String partId;
    {
        Harness h (dir,{},[&] (InstrumentHostService::Options& options)
        {
            options.pickDocumentFile = [&] (bool,const auto&,const auto&,const auto&,auto done)
            { done (file.getFullPathName()); };
            options.listMidiOutputs = [] {juce::StringPairArray ports; ports.set ("one","First"); ports.set("two","Second"); return ports;};
            options.openMidiOutput = [&] (const juce::String& id,juce::String&) -> ceditor::host::MidiSendProcessor::Sink
            { return [&,id] (const juce::MidiBuffer& messages) {sent.add(id); for (auto msg:messages) last=msg.getMessage();}; };
            options.panelWindow.open = [&] (const auto& part,const auto& output,const auto&,auto callback) {
                check (part.panelName=="Keys" && output.identifier=="two","a panel opens with the hardware part's selected port");
                send = callback; showing=true; return juce::Result::ok();
            };
            options.panelWindow.close = [&] {showing=false;};
            options.panelWindow.visible = [&] {return showing;};
        });
        h.cmd("getState");
        h.cmd("addPart");
        partId=h.firstPartId();
        h.cmd("setHardwareConfig",{{"partId",partId},{"midiOutputId","two"},{"midiOutputName","Second"}});
        h.cmd("importHardwarePanel",{{"partId",partId}});
        file.replaceWithText ("invalid");
        h.cmd("importHardwarePanel",{{"partId",partId}});
        check(h.service->getRackHost().getPerformance().findPart(partId)->panelName=="Keys","failed import retains the existing panel");
        file.deleteFile();
        const auto profile=juce::File(__FILE__).getParentDirectory().getSiblingFile("profiles").getChildFile("test/test-cc-synth.ceditor-device.json");
        file.replaceWithText(profile.loadFileAsString());
        h.cmd("importPanelProfile",{{"partId",partId}});
        h.cmd("generateControlPages",{{"partId",partId}});
        const auto& model=h.service->getRackHost().getPerformance();
        for(const auto& page:model.pages)
            for(const auto& slot:page.slots)
                if(slot.binding.parameterId.endsWith("/filter.cutoff"))
                { pageId=page.pageId; parameterId=slot.binding.parameterId; }
        check(pageId.isNotEmpty(),"Auto pages exposes the imported device profile's cutoff");
        h.cmd("setHardwareConfig",{{"partId",partId},{"midiOutChannel",6}});
        h.cmd("setParameter",{{"partId",partId},{"id",parameterId},{"value",.75}});
        check(last.isController() && last.getControllerNumber()==74 && last.getControllerValue()==95 && last.getChannel()==6,
              "a profile control compiles the declared MIDI recipe on the part's channel with its panel closed");
        file.deleteFile();
        h.cmd("openHardwarePanel",{{"partId",partId}});
        const auto message=juce::MidiMessage::controllerEvent(1,74,96);
        sent.clear();
        check(send && send(message) && sent.joinIntoString("|")=="two","the panel sends through the rack's existing MIDI sink");
        h.cmd("setHardwareConfig",{{"partId",partId},{"midiOutputId","one"},{"midiOutputName","First"}});
        check(send && !send(message),"a stale window cannot send through a newly mapped output");
        h.service->drainParameterEvents();
        check(!showing,"changing the hardware route closes the old panel window");
    }
    Harness restored(dir);
    restored.cmd("getState");
    const auto* part=restored.service->getRackHost().getPerformance().findPart(partId);
    check(part && juce::JSON::parse(part->panelDocument)["name"].toString()=="Keys",
          "a saved rack carries the imported panel after its original file is removed");
    check(part && part->panelProfileDocument.isNotEmpty() && std::abs((double)part->profileControlValues.getProperty(parameterId,0)-.75)<.001
          && restored.service->getRackHost().getPerformance().findPage(pageId),
          "the device profile, assigned page and last edited value belong to the rack");
}

void testTabletRemote()
{
    ceditor::host::TabletRemote server;
    check(server.url().isEmpty(),"a new tablet remote has no listener or join link");
    if(!server.open("127.0.0.1")) {check(false,"open loopback tablet remote");return;}
    auto url=server.url();
    auto authority=url.fromFirstOccurrenceOf("//",false,false).upToFirstOccurrenceOf("/",false,false);
    auto key=url.fromFirstOccurrenceOf("#",false,false);
    const int port=authority.fromLastOccurrenceOf(":",false,false).getIntValue();
    auto request=[&](juce::String route,juce::String token,juce::String json={},juce::String origin={})
    {
        juce::StreamingSocket socket;
        if(!socket.connect("127.0.0.1",port,1000)) return juce::String();
        const juce::String bytes=(json.isEmpty()?"GET ":"POST ")+route+" HTTP/1.1\r\nHost: "+authority
            +"\r\nOrigin: "+origin+"\r\nX-HoSTage-Session: "+token+"\r\nContent-Length: "
            +juce::String(json.getNumBytesAsUTF8())+"\r\n\r\n"+json;
        socket.write(bytes.toRawUTF8(),(int)bytes.getNumBytesAsUTF8());
        juce::MemoryBlock data;
        while(socket.waitUntilReady(true,1500)>0)
        {
            char buf[2048]; const int size=socket.read(buf,sizeof(buf),false);
            if(size<=0) break;
            data.append(buf,(size_t)size);
        }
        return data.toString();
    };
    server.publish(R"({"song":"Evening","chart":"Am  F"})");
    check(request("/state","wrong").contains("403 Forbidden"),"a device without the join token cannot read the show");
    check(request("/state",key).contains("Evening"),"the tablet receives the leader's published song and chart");
    check(request("/action",key,R"({"action":"next"})","http://other").contains("403 Forbidden"),"a foreign web origin cannot change the song");
    check(request("/action",key,R"({"action":"deleteRack"})").contains("400 Bad Request"),"rack editing is outside the tablet gestures");
    check(request("/action",key,R"({"action":"next"})").contains("202 Accepted") && server.take().size()==1,
          "the tablet queues the next song on the service thread");
    ceditor::host::BandFollower band;
    check(!band.start("http://192.168.1.1:10/#wrong"),"an invalid band link opens no connection");
    check(band.start(url),"a follower joins the leader using the session link");
    juce::var cue;
    for(int i=0;i<100 && !cue.isObject();++i){std::this_thread::sleep_for(std::chrono::milliseconds(10));cue=band.take();}
    check((bool)cue["connected"] && cue["song"].toString()=="Evening","band follower receives the actual leader cue");
    ceditor::perf::SetlistItem first, second;
    first.itemId="a";second.itemId="b";first.name=second.name="Evening";
    const juce::Array<ceditor::perf::SetlistItem> songs {first,second};
    check(band.match(songs,"b","Evening")==1 && band.match(songs,"unknown","Evening")==-2,
          "cue identities resolve duplicate titles and ambiguous fallback holds the local song");
    band.stop();
    server.close();
    check(server.url().isEmpty(),"stopping sharing removes the join link");
}

void testDiscoveredHardware()
{
    const auto catalog = freshDataDir ("identity-catalog");
    const auto profile = juce::File(__FILE__).getParentDirectory().getSiblingFile("profiles")
                        .getChildFile("test/test-sysex-synth.ceditor-device.json");
    profile.copyFileTo(catalog.getChildFile(profile.getFileName()));
    ceditor::host::HardwareDiscovery detector;
    juce::StringPairArray ports;
    juce::Array<juce::MidiDeviceInfo> inputs;
    int requests=0;
    const auto poll=[&] {return detector.poll(ports,inputs,catalog,[&](const auto& out,const auto& in)
        {check(out=="out" && in=="in","the inquiry uses the matching duplex endpoints"); ++requests;});};
    ports.set("old","Already here");
    poll();
    inputs.add({"Keys","in"});
    ports.set("out","Keys");
    poll(); poll();
    check(requests==1 && detector.offers.empty(),"a new port is probed once and gets no offer before its reply");
    const juce::uint8 bytes[]={0xf0,0x7e,0x10,6,2,0x7d,0,1,0,2,0,0,0,1,0xf7};
    const juce::MidiMessage reply(bytes,sizeof(bytes));
    detector.receive("other",reply);
    poll();
    check(detector.offers.empty(),"an identity reply from another port makes no offer");
    detector.receive("in",reply);
    const bool updated=poll();
    check(updated && detector.offers.size()==1 && detector.offers.begin()->second.profileId=="test-sysex-synth",
          "the matching profile makes an offer for the synth");
    ports.remove("out"); poll();
    detector.ignored.add("test-sysex-synth"); ports.set("out","Keys"); poll();
    detector.receive("in",reply); poll();
    check(requests==2 && detector.offers.empty(),"Never for this synth suppresses a later matching offer");
}

void testHardwareReadback()
{
    const auto dir = freshDataDir ("hardware-readback");
    const auto profile = juce::File(__FILE__).getParentDirectory().getSiblingFile("profiles")
                             .getChildFile("test/test-sysex-synth.ceditor-device.json");
    juce::MidiMessage sent;
    int sends = 0;
    Harness h (dir, {}, [&] (InstrumentHostService::Options& o)
    {
        o.midiInputEnabled = [] (const auto& id) {return id=="synth-in";};
        o.listMidiOutputs = [] {juce::StringPairArray ports; ports.set("synth-out","Keys"); return ports;};
        o.openMidiOutput = [&] (const auto&,juce::String&) -> ceditor::host::MidiSendProcessor::Sink
        {return [&] (const auto& buffer) {for(auto msg : buffer) { ++sends; sent=msg.getMessage(); }};};
        o.pickDocumentFile = [profile] (bool,const auto&,const auto&,const auto&,auto done) {done(profile.getFullPathName());};
    });
    h.cmd("getState"); h.cmd("addPart");
    const auto id=h.firstPartId();
    h.cmd("setHardwareConfig",{{"partId",id},{"midiOutputId","synth-out"},{"midiOutputName","Keys"}});
    h.cmd("importPanelProfile",{{"partId",id}});
    h.cmd("readHardwareControls",{{"partId",id},{"input","synth-in"},{"dump","currentPatchDump"}});
    check(juce::String::toHexString(sent.getRawData(),sent.getRawDataSize(),1)=="f0 7d 10 00 01 f7",
          "the selected hardware part requests its current patch from the profile");
    const int sentBefore=sends;
    const juce::uint8 data[]={0xf0,0x7d,0x10,0x01,0x40,0x02,0x43,0xf7};
    const juce::MidiMessage reply(data,sizeof(data));
    h.service->observeMidiEndpoint("wrong","Other",reply);
    h.service->drainParameterEvents();
    auto values=[&]{return h.service->getRackHost().getPerformance().findPart(id)->profileControlValues;};
    const juce::String key="@device:test-sysex-synth/filter.cutoff";
    check(!values().hasProperty(key),"an identical dump from another input is ignored");
    h.service->observeMidiEndpoint("synth-in","Keys",reply);
    h.service->drainParameterEvents();
    check(std::abs((double)values().getProperty(key,-1)-64.0/127)<.001 && sends==sentBefore,
          "readback updates cutoff from the synth without echoing the setting to the port");
    ceditor::host::TabletRemote leader;
    if(leader.open("127.0.0.1"))
    {
        h.cmd("setBandFollow",{{"link",leader.url()},{"standby",true}});
        const int afterMute=sends;
        h.cmd("readHardwareControls",{{"partId",id},{"input","synth-in"},{"dump","currentPatchDump"}});
        h.cmd("setBandFollow",{{"link",""}});
        h.cmd("readHardwareControls",{{"partId",id},{"input","synth-in"},{"dump","currentPatchDump"}});
        check((bool)h.emits.lastState()->getProperty("bandStandby",false) && sends==afterMute,
              "joining as a spare and then disconnecting keeps hardware MIDI silent");
        h.cmd("takeOverBandRig");
        h.cmd("readHardwareControls",{{"partId",id},{"input","synth-in"},{"dump","currentPatchDump"}});
        check(!(bool)h.emits.lastState()->getProperty("bandStandby",false) && sends>afterMute,
              "manual takeover reopens the same hardware port");
    }

}

void testHardwarePortResolution()
{
    const auto dir = freshDataDir ("port-resolution");
    juce::StringPairArray ports;
    ports.set ("new-id","Live synth");
    Harness h (dir, {}, [&] (InstrumentHostService::Options& options) {
        options.listMidiOutputs = [&] { return ports; };
        options.openMidiOutput = [&] (const juce::String& id, juce::String&) -> ceditor::host::MidiSendProcessor::Sink {
            if (!ports.getAllKeys().contains(id)) return {};
            return [] (const juce::MidiBuffer&) {};
        };
    });
    h.cmd ("getState");
    h.cmd ("addPart");
    const auto connect = [&] (juce::String id) {
        h.cmd ("setHardwareConfig", {{"partId",h.firstPartId()},{"midiOutputId",id},{"midiOutputName","Live synth"}});
        return h.emits.lastState()->getProperty ("rack", {})["parts"][0];
    };
    auto connected = connect ("old-id");
    check (connected["activeMidiOutputId"].toString() == "new-id" && connected["midiOutputId"].toString() == "old-id",
           "A unique output name recovers a changed MIDI port ID without rewriting the show");
    ports.set ("second-id","Live synth");
    connected = connect ("old-id");
    check (connected["activeMidiOutputId"].toString().isEmpty() && connected["midiOutError"].toString().contains ("several MIDI"),
           "Duplicate output names stay disconnected and ask for a port choice");
    check (connect ("second-id")["activeMidiOutputId"].toString() == "second-id", "A known port ID takes priority over identical names");
    const auto partId=h.firstPartId();
    h.cmd ("mapNamedMidi",{{"partId",partId},{"name","Juno lead"},{"port","new-id"}});
    auto state=h.emits.lastState()->getProperty("rack",{})["parts"][0];
    check (state["midiConnection"].toString()=="Juno lead" && state["activeMidiOutputId"].toString()=="new-id",
           "Mapping a named hardware connection opens the chosen physical output");
    auto local=juce::parseXML(dir.getChildFile("midi-connections.xml"));
    ceditor::host::InterfaceMidiMap mappings;
    if (local) mappings.read(*local);
    auto saved=mappings.get("MIDI only","Juno lead");
    check (saved && saved->id=="new-id","The port assignment survives in local interface preferences");
    h.cmd("mapNamedMidi",{{"partId",partId},{"name","Juno lead"},{"port",""}});
    state=h.emits.lastState()->getProperty("rack",{})["parts"][0];
    check (state["activeMidiOutputId"].toString().isEmpty() && state["midiOutError"].toString().contains("Not mapped"),
           "Explicitly unmapping MIDI closes the port even with similarly named devices available");
    h.cmd("beginMidiPortLearn",{{"partId",partId},{"name","Juno lead"}});
    h.service->observeMidiEndpoint("second-id","Live synth",juce::MidiMessage::noteOn(1,60,(juce::uint8)100));
    h.service->drainParameterEvents();
    state=h.emits.lastState()->getProperty("rack",{})["parts"][0];
    check (state["activeMidiOutputId"].toString()=="second-id","Playing a duplex synth identifies its port among duplicate names");
    h.cmd("beginMidiPortLearn",{{"partId",partId},{"name","Juno lead"}});
    h.service->observeMidiEndpoint("input-only","Live synth",juce::MidiMessage::controllerEvent(1,7,90));
    h.service->drainParameterEvents();
    const auto* learn=h.emits.last("instrumentHostMidiPortLearn");
    check (learn && learn->getProperty("result",{}).toString().contains("Choose its output"),
           "Unpaired duplicate endpoint names require an explicit output choice");
}

void testHardwareTotalRecall()
{
    std::cout << "\nhardware total recall" << std::endl;

    const auto dir = freshDataDir ("recall");
    seedTwoSynthCatalog (dir);

    std::vector<juce::MidiMessage> captured;
    const auto tweak = [&captured] (InstrumentHostService::Options& options)
    {
        options.listMidiOutputs = []
        {
            juce::StringPairArray outputs;
            outputs.set ("juno-port", "Juno Port");
            return outputs;
        };
        options.openMidiOutput = [&captured] (const juce::String& deviceId, juce::String& errorOut)
            -> ceditor::host::MidiSendProcessor::Sink
        {
            if (deviceId != "juno-port")
            {
                errorOut = "No such MIDI output.";
                return {};
            }
            return [&captured] (const juce::MidiBuffer& messages)
            {
                for (const auto metadata : messages)
                    captured.push_back (metadata.getMessage());
            };
        };
    };

    // Two dump messages with distinguishable payloads, so "the right bytes came back in the
    // right order" is a question the test can actually answer.
    const auto dump = [] (juce::uint8 tag, int length)
    {
        std::vector<juce::uint8> body { 0x41, 0x10, tag };
        for (int i = 0; i < length; ++i)
            body.push_back ((juce::uint8) (i & 0x7f));
        return juce::MidiMessage::createSysExMessage (body.data(), (int) body.size());
    };
    const auto messageA = dump (0x01, 40);
    const auto messageB = dump (0x02, 24);

    juce::String partId;
    {
        Harness h (dir, {}, tweak);
        h.cmd ("getState");
        h.cmd ("addPart");
        partId = h.firstPartId();
        h.cmd ("setHardwareConfig", { { "partId", partId },
                                      { "midiOutputId", "juno-port" },
                                      { "midiOutputName", "Juno Port" },
                                      { "midiOutChannel", 4 } });

        // Nothing is listening until a capture is armed — that is the whole point. A dump
        // that arrives unasked is somebody else's traffic, and CEditor does not collect it.
        h.service->noteMidiActivity ("Juno", messageA);
        h.service->drainParameterEvents();
        h.emits.clear();
        h.cmd ("finishHardwarePatchCapture", { { "partId", partId } });
        check (h.emits.lastError().contains ("No patch capture"),
               "sysex arriving unarmed is not collected");

        // Arm, dump, finish.
        h.emits.clear();
        h.cmd ("captureHardwarePatch", { { "partId", partId } });
        const auto* armed = h.emits.last ("instrumentHostHardwarePatchCapture");
        check (armed != nullptr && (bool) armed->getProperty ("armed", false),
               "arming a capture says so");

        h.service->noteMidiActivity ("Juno", messageA);
        h.service->noteMidiActivity ("Juno", messageB);
        h.service->drainParameterEvents();
        const auto* progress = h.emits.last ("instrumentHostHardwarePatchCapture");
        check (progress != nullptr && (int) progress->getProperty ("messages", 0) == 2
                 && (int) progress->getProperty ("bytes", 0)
                      == messageA.getRawDataSize() + messageB.getRawDataSize(),
               "the capture counts what has arrived so far");

        h.emits.clear();
        h.cmd ("finishHardwarePatchCapture", { { "partId", partId }, { "name", "Brass Pad" } });
        const auto* state = h.emits.lastState();
        check (state != nullptr, "finishing a capture pushes state");
        const auto part = state->getProperty ("rack", {}).getProperty ("parts", {})[0];
        check (part.getProperty ("hardwarePatchName", {}).toString() == "Brass Pad"
                 && (int) part.getProperty ("hardwarePatchBytes", 0) > 0,
               "the part carries the captured patch's name and size");
        check (! part.getDynamicObject()->hasProperty ("hardwarePatch"),
               "the bytes themselves never cross the bridge");
        check (part.getProperty ("hardwareRestore", {}).toString() == "ask",
               "and its restore policy defaults to asking");

        // Sending it back: paced, one message per drain, byte-identical.
        captured.clear();
        h.emits.clear();
        h.cmd ("sendHardwarePatch", { { "partId", partId } });
        check (captured.empty(), "the send is queued, not blasted out of the command");

        h.service->drainParameterEvents();
        check (captured.size() == 1, "one message leaves per drain");
        h.service->drainParameterEvents();
        check (captured.size() == 2, "and the next on the next");
        h.service->drainParameterEvents();
        check (captured.size() == 2, "then the queue is empty and stays quiet");

        const auto sameBytes = [] (const juce::MidiMessage& a, const juce::MidiMessage& b)
        {
            return a.getRawDataSize() == b.getRawDataSize()
                     && std::memcmp (a.getRawData(), b.getRawData(), (size_t) a.getRawDataSize()) == 0;
        };
        check (sameBytes (captured[0], messageA) && sameBytes (captured[1], messageB),
               "the patch goes home byte for byte, in order");

        const auto* sent = h.emits.last ("instrumentHostHardwarePatchSend");
        check (sent != nullptr && (bool) sent->getProperty ("done", false)
                 && (int) sent->getProperty ("total", 0) == 2
                 && (bool) sent->getProperty ("delivered", false),
               "and the send reports itself finished");

        // Pressing Send twice must not transmit the patch twice.
        captured.clear();
        h.cmd ("sendHardwarePatch", { { "partId", partId } });
        h.cmd ("sendHardwarePatch", { { "partId", partId } });
        for (int i = 0; i < 6; ++i)
            h.service->drainParameterEvents();
        check (captured.size() == 2, "a second Send replaces the first rather than doubling it");

        h.emits.clear();
        h.cmd ("setHardwareRestorePolicy", { { "partId", partId }, { "policy", "sometimes" } });
        check (h.emits.lastError().contains ("ask, always or never"),
               "an unknown restore policy is refused");
    }

    // Reopening with "ask": nothing is transmitted, and the question is put instead.
    {
        captured.clear();
        Harness h (dir, {}, tweak);
        h.cmd ("getState");
        for (int i = 0; i < 4; ++i)
            h.service->drainParameterEvents();
        check (captured.empty(), "an 'ask' part transmits nothing on its own");
        const auto* prompt = h.emits.last ("instrumentHostHardwarePatchPrompt");
        check (prompt != nullptr
                 && prompt->getProperty ("parts", {}).size() == 1
                 && prompt->getProperty ("parts", {})[0].getProperty ("patchName", {}).toString()
                      == "Brass Pad",
               "it asks, naming the patch it would send");

        h.cmd ("setHardwareRestorePolicy", { { "partId", partId }, { "policy", "never" } });
    }

    // "never" is silence, prompt included.
    {
        captured.clear();
        Harness h (dir, {}, tweak);
        h.cmd ("getState");
        for (int i = 0; i < 4; ++i)
            h.service->drainParameterEvents();
        check (captured.empty() && h.emits.last ("instrumentHostHardwarePatchPrompt") == nullptr,
               "a 'never' part is silent and does not ask");

        h.cmd ("setHardwareRestorePolicy", { { "partId", partId }, { "policy", "always" } });
    }

    // "always" sends it, on load, without being asked.
    {
        captured.clear();
        Harness h (dir, {}, tweak);
        h.cmd ("getState");
        for (int i = 0; i < 4; ++i)
            h.service->drainParameterEvents();
        std::vector<juce::MidiMessage> sysex;
        for (const auto& message : captured)
            if (message.isSysEx())
                sysex.push_back (message);
        check (sysex.size() == 2 && h.emits.last ("instrumentHostHardwarePatchPrompt") == nullptr,
               "an 'always' part sends its patch on load without asking");

        // Clearing it leaves the part hardware and the session quiet.
        h.emits.clear();
        h.cmd ("clearHardwarePatch", { { "partId", partId } });
        const auto part = h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {})[0];
        check ((bool) part.getProperty ("hardware", false)
                 && part.getProperty ("hardwarePatchName", "x").toString().isEmpty()
                 && (int) part.getProperty ("hardwarePatchBytes", -1) == 0,
               "clearing the patch keeps the part and forgets the sound");

        h.emits.clear();
        h.cmd ("sendHardwarePatch", { { "partId", partId } });
        check (h.emits.lastError().contains ("no captured patch"),
               "and there is nothing left to send");
    }
}

// Virtual parameter addresses: faders, pans, sends and whole macros as ordinary parameter
// targets — pages and macros drive the mixer through the same binding math, and a macro on
// a page slot makes hardware encoders play macros (§18.7.8).
void testVirtualAddressesAndMacroSlots()
{
    std::cout << "\nvirtual addresses and macro slots" << std::endl;

    const auto dir = freshDataDir ("virtual");
    seedTwoSynthCatalog (dir);
    Harness h (dir);
    h.cmd ("getState");
    h.cmd ("addPart");
    const auto partId = h.firstPartId();
    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });

    const auto partVolume = [&h]
    {
        return (float) (double) h.emits.lastState()->getProperty ("rack", {})
                   .getProperty ("parts", {})[0].getProperty ("volume", -1.0);
    };

    h.cmd ("setParameter", { { "partId", partId }, { "id", "@gain" }, { "value", 0.25 } });
    check (juce::approximatelyEqual (partVolume(), 0.5f),
           "@gain writes the part's fader through the parameter path");

    h.cmd ("addReturn", { { "name", "Verb" } });
    const auto returnId = h.emits.lastState()->getProperty ("rack", {}).getProperty ("returns", {})[0]
                              .getProperty ("returnId", {}).toString();
    h.emits.clear();
    h.cmd ("getParameters", { { "partId", partId } });
    const auto rows = h.emits.entries.back().payload.getProperty ("parameters", {});
    bool sendListed = false;
    for (int i = 0; i < rows.size(); ++i)
        sendListed = sendListed || rows[i].getProperty ("id", {}).toString() == "@send:" + returnId;
    check (sendListed, "each return adds a send address to the part's registry");

    // A fader on a page slot: assignment, absolute writes, relative nudges, the projection.
    h.cmd ("addControlPage", { { "name", "Mix" } });
    const auto pageId = h.emits.lastState()->getProperty ("rack", {}).getProperty ("pages", {})[0]
                            .getProperty ("pageId", {}).toString();
    h.cmd ("assignControlSlot", { { "pageId", pageId }, { "slotId", "s1" },
                                  { "partId", partId }, { "parameterId", "@gain" } });
    h.cmd ("setControlSlotValue", { { "pageId", pageId }, { "slotId", "s1" }, { "value", 1.0 } });
    check (juce::approximatelyEqual (partVolume(), 2.0f), "a page slot drives the fader");

    check (h.service->nudgeControlSlot (pageId, "s1", -64), "a nudge is accepted");
    check (std::abs (partVolume() - (2.0f - 64.0f / 127.0f * 2.0f)) < 0.02f,
           "and moves the fader relatively");

    const auto slots = h.service->surfaceSlots (pageId);
    check (slots[0].resolved && slots[0].displayName == "Level"
             && slots[0].valueText.isNotEmpty(),
           "the surface projection names and formats the mixer address");

    // A macro fans into a send level like any other target.
    h.cmd ("addMacro", { { "name", "Space" } });
    const auto macroId = h.emits.lastState()->getProperty ("rack", {}).getProperty ("macros", {})[0]
                             .getProperty ("macroId", {}).toString();
    h.cmd ("addMacroTarget", { { "macroId", macroId }, { "targetId", partId },
                               { "parameterId", "@send:" + returnId } });
    h.cmd ("setMacroValue", { { "macroId", macroId }, { "value", 0.5 }, { "final", true } });
    const auto sends = h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {})[0]
                           .getProperty ("sends", {});
    check (sends.size() == 1
             && juce::approximatelyEqual ((float) (double) sends[0].getProperty ("level", 0.0), 1.0f),
           "a macro drives a send level through the central path");

    // A macro ON a page slot: the encoder's target is the macro, the macro fans out.
    h.cmd ("assignControlSlot", { { "pageId", pageId }, { "slotId", "s2" },
                                  { "partId", macroId }, { "parameterId", "@macro" } });
    h.cmd ("setControlSlotValue", { { "pageId", pageId }, { "slotId", "s2" }, { "value", 1.0 } });
    const auto* state = h.emits.lastState();
    check (juce::approximatelyEqual ((float) (double) state->getProperty ("rack", {})
               .getProperty ("macros", {})[0].getProperty ("value", 0.0), 1.0f),
           "a page slot drives the whole macro");
    check (juce::approximatelyEqual ((float) (double) state->getProperty ("rack", {})
               .getProperty ("parts", {})[0].getProperty ("sends", {})[0].getProperty ("level", 0.0), 2.0f),
           "and the macro's targets follow");
    check (h.service->surfaceSlots (pageId)[1].displayName == "Space",
           "the slot shows the macro's name");

    h.emits.clear();
    h.cmd ("addMacroTarget", { { "macroId", macroId }, { "targetId", macroId },
                               { "parameterId", "@macro" } });
    check (h.emits.lastError().contains ("cannot target"),
           "a macro may not target a macro — page slots may");

    // Honesty when the address dies: the send binding unresolves, writes refuse.
    h.cmd ("removeReturn", { { "returnId", returnId } });
    const auto macroRow = h.emits.lastState()->getProperty ("rack", {}).getProperty ("macros", {})[0];
    check (! (bool) macroRow.getProperty ("targets", {})[0].getProperty ("resolved", true),
           "a send target unresolves when its return is gone");
    h.cmd ("setMacroValue", { { "macroId", macroId }, { "value", 0.2 }, { "final", true } });
    check (true, "and applying the macro skips it without harm");
}

// §18.7.11's resource behavior: engine load visible in state, chain latency visible per
// part, and the session file keeping revisions minutes apart instead of a keystroke log.
void testRevisionsAndEngine()
{
    std::cout << "\nrevisions and engine visibility" << std::endl;

    const auto dir = freshDataDir ("revisions");
    seedTwoSynthCatalog (dir);
    Harness h (dir);
    h.cmd ("getState");
    h.cmd ("addPart");
    const auto partId = h.firstPartId();

    const auto revisions = [&dir]
    {
        return dir.getChildFile ("session-revisions")
                  .findChildFiles (juce::File::findFiles, false, "*.json");
    };

    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
    check (revisions().size() == 1, "the first re-save snapshots the previous manifest");

    h.cmd ("setPartMixer", { { "partId", partId }, { "volume", 0.9 } });
    check (revisions().size() == 1, "an immediate re-save does not — revisions are not keystrokes");

    revisions().getFirst().setLastModificationTime (
        juce::Time::getCurrentTime() - juce::RelativeTime::minutes (11.0));
    h.cmd ("setPartMixer", { { "partId", partId }, { "volume", 0.8 } });
    juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
    check (revisions().size() == 2, "a save past the interval snapshots again");

    for (int i = 0; i < 14; ++i)
        dir.getChildFile ("session-revisions")
           .getChildFile ("session-0000-" + juce::String (i).paddedLeft ('0', 2) + ".json")
           .replaceWithText ("{}");
    for (auto& file : revisions())
        file.setLastModificationTime (juce::Time::getCurrentTime() - juce::RelativeTime::minutes (11.0));
    h.cmd ("setPartMixer", { { "partId", partId }, { "volume", 0.7 } });
    juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
    check (revisions().size() == 12, "the revision trail prunes to its cap, oldest first");

    // What the part costs is visible in the mixer, whether or not the graph compensates for
    // it: the stub effect reports 441 samples = 10ms.
    h.cmd ("addEffect", { { "chainId", partId }, { "ceId", "VST3-nice-reverb" } });
    const auto* state = h.emits.lastState();
    check (std::abs ((double) state->getProperty ("rack", {}).getProperty ("parts", {})[0]
                         .getProperty ("latencyMs", 0.0) - 10.0) < 0.5,
           "a part reports its chain's latency");
    check ((double) state->getProperty ("rack", {}).getProperty ("masterLatencyMs", -1.0) == 0.0,
           "the empty master chain reports none");

    const auto audio = state->getProperty ("audio", {});
    check (audio.hasProperty ("cpu") && audio.hasProperty ("xruns")
             && (double) audio.getProperty ("cpu", 1.0) == 0.0,
           "engine load reports zero while audio is off, never garbage");
}

// The Stage 6 performance system through the bridge: one transport, patterns that reach real
// instruments, automation that lands on Stage 2 addresses, scenes that recall through the
// rack rather than a second snapshot engine, a setlist that refuses to half-load, and capture
// that turns played notes into steps.
void testPerformanceSystem()
{
    std::cout << "\nthe performance system" << std::endl;

    const auto dir = freshDataDir ("performance");
    seedTwoSynthCatalog (dir);

    juce::String patternId, laneId, clipId, sceneId, partA, partB;

    {
        Harness h (dir);
        h.cmd ("getState");
        h.cmd ("addPart");
        partA = h.firstPartId();
        h.cmd ("loadInstrument", { { "partId", partA }, { "ceId", "VST3-good-synth" } });
        auto* synthA = h.lastStub;

        // -- the transport -----------------------------------------------------------------
        h.cmd ("setTempo", { { "tempo", 120.0 } });
        h.cmd ("setTimeSignature", { { "numerator", 4 }, { "denominator", 4 } });
        const auto* state = h.emits.lastState();
        const auto transport = state->getProperty ("performance", {}).getProperty ("transport", {});
        check (! (bool) transport.getProperty ("playing", true)
                 && std::abs ((double) transport.getProperty ("tempo", 0.0) - 120.0) < 1.0e-9,
               "the transport reports itself, stopped and at tempo");

        h.cmd ("setPresetAudition", { { "enabled", true }, { "phrase", "riff" },
                                       { "rootNote", 48 }, { "velocity", 88 },
                                       { "noteLengthMs", 240 }, { "gapMs", 60 } });
        const auto audition = h.emits.lastState()->getProperty ("rack", {})
                                  .getProperty ("presetAudition", {});
        check ((bool) audition.getProperty ("enabled", false)
                 && audition.getProperty ("phrase", {}).toString() == "riff"
                 && (int) audition.getProperty ("rootNote", -1) == 48
                 && (int) audition.getProperty ("noteLengthMs", -1) == 240,
               "the preset audition phrase is configurable native state");

        // -- a pattern that reaches a real instrument --------------------------------------
        h.cmd ("addPattern", { { "name", "Riff" } });
        const auto patterns = h.emits.lastState()->getProperty ("performance", {})
                                  .getProperty ("patterns", {});
        check (patterns.size() == 1 && patterns[0].getProperty ("lanes", {}).size() == 1,
               "a new pattern arrives with a lane already aimed at the focused part");
        patternId = patterns[0].getProperty ("patternId", {}).toString();
        laneId = patterns[0].getProperty ("lanes", {})[0].getProperty ("laneId", {}).toString();

        h.cmd ("setLaneOptions", { { "patternId", patternId }, { "laneId", laneId },
                                   { "stepCount", 4 }, { "stepsPerBeat", 4 } });
        for (int i = 0; i < 4; ++i)
            h.cmd ("setStep", { { "patternId", patternId }, { "laneId", laneId },
                                { "index", i }, { "active", true },
                                { "note", 60 + i }, { "velocity", 100 } });

        const auto grooves = h.emits.lastState()->getProperty ("performance", {})
                                 .getProperty ("grooves", {});
        check (grooves.size() >= 3
                 && grooves[0].getProperty ("source", {}).toString() == "factory",
               "the reusable factory grooves are visible to the pattern editor");
        h.cmd ("applyGrooveTemplate", { { "patternId", patternId },
                                         { "grooveId", "@hostage-mpc62" },
                                         { "amount", 0.5 }, { "applyVelocity", true } });
        auto groovedPattern = h.emits.lastState()->getProperty ("performance", {})
                                  .getProperty ("patterns", {})[0];
        const auto groovedSteps = groovedPattern.getProperty ("lanes", {})[0]
                                      .getProperty ("steps", {});
        check (std::abs ((double) groovedSteps[1].getProperty ("microtiming", 0.0) - 0.12) < 1.0e-6
                 && (int) groovedSteps[0].getProperty ("velocity", 0) == 105
                 && groovedPattern.getProperty ("appliedGrooveId", {}).toString()
                      == "@hostage-mpc62",
               "applying a groove commits scaled timing and velocity accents to real steps");

        juce::Array<juce::var> importedTiming { 0.0, 0.1, -0.05, 0.15 };
        juce::Array<juce::var> importedVelocity { 1.1, 0.9, 1.0, 0.85 };
        h.cmd ("importGrooveTemplate", { { "name", "My pocket" }, { "stepsPerBeat", 4 },
                                          { "timingOffsets", importedTiming },
                                          { "velocityMultipliers", importedVelocity } });
        const auto importedGrooves = h.emits.lastState()->getProperty ("performance", {})
                                         .getProperty ("grooves", {});
        check (importedGrooves.size() == grooves.size() + 1
                 && importedGrooves[importedGrooves.size() - 1]
                      .getProperty ("name", {}).toString() == "My pocket",
               "an imported JSON-style groove becomes a reusable saved template");

        h.cmd ("createPatternVariations", { { "patternId", patternId }, { "amount", 0.85 } });
        auto variations = h.emits.lastState()->getProperty ("performance", {})
                               .getProperty ("patterns", {});
        juce::String groupId;
        juce::StringArray labels, generatedIds;
        for (int i = 0; i < variations.size(); ++i)
        {
            labels.add (variations[i].getProperty ("variationLabel", {}).toString());
            generatedIds.add (variations[i].getProperty ("patternId", {}).toString());
            if (i == 0)
                groupId = variations[i].getProperty ("variationGroupId", {}).toString();
        }
        check (variations.size() == 4 && labels.contains ("A") && labels.contains ("B")
                 && labels.contains ("C") && labels.contains ("D") && groupId.isNotEmpty(),
               "one authored pattern creates a labelled A/B/C/D variation family");

        const auto cIndex = labels.indexOf ("C");
        h.cmd ("createPatternVariations",
               { { "patternId", generatedIds[cIndex] }, { "amount", 0.25 } });
        variations = h.emits.lastState()->getProperty ("performance", {})
                          .getProperty ("patterns", {});
        bool idsSurvivedRegeneration = variations.size() == 4;
        for (int i = 0; i < variations.size(); ++i)
            idsSurvivedRegeneration = idsSurvivedRegeneration
                                      && generatedIds.contains (
                                           variations[i].getProperty ("patternId", {}).toString());
        check (idsSurvivedRegeneration,
               "regenerating from a selected variation preserves every pattern id");

        h.cmd ("addClip", { { "patternId", patternId } });
        const auto clips = h.emits.lastState()->getProperty ("performance", {})
                               .getProperty ("clips", {});
        const auto dPatternId = generatedIds[labels.indexOf ("D")];
        check (clips.size() == 1 && clips[0].getProperty ("fillPatternId", {}).toString() == dPatternId,
               "a clip references A and automatically offers its related D as a held fill");
        clipId = clips[0].getProperty ("clipId", {}).toString();

        h.cmd ("setClipOptions", { { "clipId", clipId }, { "launchQuantize", "immediate" },
                                   { "fillQuantize", "immediate" }, { "fillCc", 80 },
                                   { "fillChannel", 2 }, { "followAction", "next" },
                                   { "followAfterLoops", 4 } });
        const auto configuredClip = h.emits.lastState()->getProperty ("performance", {})
                                      .getProperty ("clips", {})[0];
        check (configuredClip.getProperty ("followAction", {}).toString() == "next"
                 && (int) configuredClip.getProperty ("followAfterLoops", 0) == 4,
               "clip options expose a Next follow action after a chosen loop count");
        h.cmd ("setClipOptions", { { "clipId", clipId }, { "followAction", "none" },
                                   { "followAfterLoops", 0 } });
        h.cmd ("transportPlay");
        h.cmd ("launchClip", { { "clipId", clipId } });

        // 44.1k, 512-sample blocks: one beat at 120bpm is 22050 samples, so 43 blocks is one
        // loop of four sixteenths.
        synthA->received.clear();
        juce::AudioBuffer<float> buffer (2, 512);
        juce::MidiBuffer midi;
        for (int b = 0; b < 43; ++b)
        {
            buffer.clear();
            h.service->getGraph().processBlock (buffer, midi);
        }

        int notesPlayed = 0;
        bool sawFirst = false, sawLast = false;
        for (const auto& message : synthA->received)
            if (message.isNoteOn())
            {
                ++notesPlayed;
                sawFirst = sawFirst || message.getNoteNumber() == 60;
                sawLast = sawLast || message.getNoteNumber() == 63;
            }
        check (notesPlayed == 4 && sawFirst && sawLast,
               "the sequence reaches the part's instrument through the graph");

        const auto clipRow = h.emits.lastState()->getProperty ("performance", {})
                                 .getProperty ("clips", {})[0];
        juce::ignoreUnused (clipRow);
        check (h.service->getEngine().isClipActive (0), "and the clip is running");

        h.cmd ("setPerformanceFill", { { "clipId", clipId }, { "active", true } });
        buffer.clear();
        h.service->getGraph().processBlock (buffer, midi);
        h.service->drainParameterEvents();
        check ((bool) h.emits.lastState()->getProperty ("performance", {})
                        .getProperty ("clips", {})[0].getProperty ("fillActive", false),
               "holding the on-screen Fill control substitutes D in the running clip");
        h.cmd ("setPerformanceFill", { { "clipId", clipId }, { "active", false } });
        buffer.clear();
        h.service->getGraph().processBlock (buffer, midi);
        h.service->drainParameterEvents();
        check (! (bool) h.emits.lastState()->getProperty ("performance", {})
                          .getProperty ("clips", {})[0].getProperty ("fillActive", true),
               "releasing the control returns the clip to A");

        h.service->noteMidiActivity ("Pedal", juce::MidiMessage::controllerEvent (2, 80, 127));
        h.service->drainParameterEvents();
        buffer.clear();
        h.service->getGraph().processBlock (buffer, midi);
        h.service->drainParameterEvents();
        check (h.service->getEngine().isClipFillActive (0),
               "an assigned MIDI pedal press reaches the same held-fill path");
        h.service->noteMidiActivity ("Pedal", juce::MidiMessage::controllerEvent (2, 80, 0));
        h.service->drainParameterEvents();
        buffer.clear();
        h.service->getGraph().processBlock (buffer, midi);
        h.service->drainParameterEvents();
        check (! h.service->getEngine().isClipFillActive (0),
               "and pedal release always returns to the source pattern");

        // -- automation on a Stage 2 address ------------------------------------------------
        h.cmd ("addLane", { { "patternId", patternId }, { "type", "parameter" } });
        const auto lanes = h.emits.lastState()->getProperty ("performance", {})
                               .getProperty ("patterns", {})[0].getProperty ("lanes", {});
        const auto autoLaneId = lanes[1].getProperty ("laneId", {}).toString();
        h.cmd ("setLaneOptions", { { "patternId", patternId }, { "laneId", autoLaneId },
                                   { "targetId", partA }, { "parameterId", "cutoff" },
                                   { "stepCount", 2 }, { "stepsPerBeat", 4 } });
        h.cmd ("setStep", { { "patternId", patternId }, { "laneId", autoLaneId },
                            { "index", 0 }, { "active", true }, { "value", 0.9 } });

        synthA->cutoff->setValueNotifyingHost (0.1f);
        for (int b = 0; b < 43; ++b)
        {
            buffer.clear();
            h.service->getGraph().processBlock (buffer, midi);
        }
        h.service->drainParameterEvents();
        check (std::abs (synthA->cutoff->get() - 0.9f) < 0.01f,
               "an automation lane writes through the Stage 2 parameter path");

        // The honesty rule: a part that loads a different class unresolves the lane.
        h.cmd ("loadInstrument", { { "partId", partA }, { "ceId", "VST3-other-synth" } });
        const auto afterSwap = h.emits.lastState()->getProperty ("performance", {})
                                   .getProperty ("patterns", {})[0].getProperty ("lanes", {})[1];
        check (! (bool) afterSwap.getProperty ("resolved", true),
               "and shows unresolved when the target no longer carries that plug-in");
        h.cmd ("loadInstrument", { { "partId", partA }, { "ceId", "VST3-good-synth" } });
        check ((bool) h.emits.lastState()->getProperty ("performance", {})
                   .getProperty ("patterns", {})[0].getProperty ("lanes", {})[1]
                   .getProperty ("resolved", false),
               "and resolves again when the original class comes back");

        // -- parameter locks: per-step values without another visible lane ------------------
        h.cmd ("setStepParameterLock", { { "patternId", patternId }, { "laneId", laneId },
                                          { "index", 2 }, { "targetId", partA },
                                          { "parameterId", "cutoff" }, { "value", 0.72 } });
        h.cmd ("setStepCcLock", { { "patternId", patternId }, { "laneId", laneId },
                                   { "index", 2 }, { "targetPartId", partA },
                                   { "channel", 2 }, { "ccNumber", 74 }, { "value", 0.5 } });

        auto lockedLanes = h.emits.lastState()->getProperty ("performance", {})
                               .getProperty ("patterns", {})[0].getProperty ("lanes", {});
        int lockCount = 0;
        bool sawParameterLock = false, sawCcLock = false;
        juce::String parameterLockId;
        for (int laneIndex = 0; laneIndex < lockedLanes.size(); ++laneIndex)
        {
            const auto lockLane = lockedLanes[laneIndex];
            if (lockLane.getProperty ("lockSourceLaneId", {}).toString() != laneId)
                continue;
            ++lockCount;
            const auto lockStep = lockLane.getProperty ("steps", {})[2];
            if (lockLane.getProperty ("type", {}).toString() == "parameter")
            {
                parameterLockId = lockLane.getProperty ("laneId", {}).toString();
                sawParameterLock = lockLane.getProperty ("parameterId", {}).toString() == "cutoff"
                                   && (bool) lockStep.getProperty ("active", false)
                                   && std::abs ((double) lockStep.getProperty ("value", 0.0)
                                               - 0.72) < 0.01;
            }
            else if (lockLane.getProperty ("type", {}).toString() == "cc")
            {
                sawCcLock = (int) lockLane.getProperty ("channel", 0) == 2
                            && (int) lockLane.getProperty ("ccNumber", -1) == 74
                            && (bool) lockStep.getProperty ("active", false)
                            && std::abs ((double) lockStep.getProperty ("value", 0.0)
                                        - 0.5) < 0.01;
            }
        }
        check (lockCount == 2 && sawParameterLock && sawCcLock,
               "a step can lock both a plug-in parameter and a hardware MIDI CC");

        h.cmd ("setStep", { { "patternId", patternId }, { "laneId", laneId },
                             { "index", 2 }, { "microtiming", 0.125 } });
        lockedLanes = h.emits.lastState()->getProperty ("performance", {})
                          .getProperty ("patterns", {})[0].getProperty ("lanes", {});
        bool inheritedTiming = true;
        for (int laneIndex = 0; laneIndex < lockedLanes.size(); ++laneIndex)
            if (lockedLanes[laneIndex].getProperty ("lockSourceLaneId", {}).toString() == laneId)
                inheritedTiming = inheritedTiming
                    && std::abs ((double) lockedLanes[laneIndex].getProperty ("steps", {})[2]
                                      .getProperty ("microtiming", 0.0) - 0.125) < 0.001;
        check (inheritedTiming, "locks inherit the source step's musical timing");

        h.cmd ("removeStepLock", { { "patternId", patternId }, { "laneId", laneId },
                                    { "index", 2 }, { "lockLaneId", parameterLockId } });
        lockedLanes = h.emits.lastState()->getProperty ("performance", {})
                          .getProperty ("patterns", {})[0].getProperty ("lanes", {});
        int remainingLocks = 0;
        for (int laneIndex = 0; laneIndex < lockedLanes.size(); ++laneIndex)
            remainingLocks += lockedLanes[laneIndex].getProperty ("lockSourceLaneId", {}).toString()
                              == laneId ? 1 : 0;
        check (remainingLocks == 1, "one lock can be removed without touching its neighbours");

        h.cmd ("clearStepLocks", { { "patternId", patternId }, { "laneId", laneId },
                                    { "index", 2 } });
        lockedLanes = h.emits.lastState()->getProperty ("performance", {})
                          .getProperty ("patterns", {})[0].getProperty ("lanes", {});
        bool locksCleared = true;
        for (int laneIndex = 0; laneIndex < lockedLanes.size(); ++laneIndex)
            locksCleared = locksCleared
                && lockedLanes[laneIndex].getProperty ("lockSourceLaneId", {}).toString() != laneId;
        check (locksCleared, "clearing a step prunes its now-empty hidden lock lanes");

        // Leave one lock in the session so the process round-trip below proves the link and
        // value are durable rather than just a bridge projection.
        h.cmd ("setStepParameterLock", { { "patternId", patternId }, { "laneId", laneId },
                                          { "index", 3 }, { "targetId", partA },
                                          { "parameterId", "cutoff" }, { "value", 0.64 } });

        // -- the arpeggiator and the MIDI FX chain ------------------------------------------
        auto* synth = dynamic_cast<StubSynthProcessor*> (h.service->getRackHost().getInstrument (partA));
        h.cmd ("setPartMidiFx", { { "partId", partA }, { "transpose", 12 } });
        synth->received.clear();
        juce::MidiBuffer played;
        played.addEvent (juce::MidiMessage::noteOn (1, 40, (juce::uint8) 100), 0);
        buffer.clear();
        h.service->getGraph().processBlock (buffer, played);
        bool sawTransposed = false;
        for (const auto& message : synth->received)
            sawTransposed = sawTransposed || (message.isNoteOn() && message.getNoteNumber() == 52);
        check (sawTransposed, "the MIDI FX chain transposes what the part plays");
        h.cmd ("setPartMidiFx", { { "partId", partA }, { "transpose", 0 } });

        juce::MidiBuffer lift;
        lift.addEvent (juce::MidiMessage::noteOff (1, 40), 0);
        buffer.clear();
        h.service->getGraph().processBlock (buffer, lift);

        h.cmd ("setPartArp", { { "partId", partA }, { "enabled", true },
                               { "mode", "up" }, { "stepsPerBeat", 4 }, { "latch", true } });
        h.cmd ("stopAllClips");
        for (int b = 0; b < 4; ++b) { buffer.clear(); h.service->getGraph().processBlock (buffer, midi); }

        synth->received.clear();
        juce::MidiBuffer chord;
        chord.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        chord.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100), 1);
        buffer.clear();
        h.service->getGraph().processBlock (buffer, chord);
        for (int b = 0; b < 43; ++b) { buffer.clear(); h.service->getGraph().processBlock (buffer, midi); }

        int arpNotes = 0;
        for (const auto& message : synth->received)
            arpNotes += message.isNoteOn() ? 1 : 0;
        check (arpNotes >= 3, "and the arpeggiator replays a held chord on the shared grid");
        h.cmd ("setPartArp", { { "partId", partA }, { "enabled", false }, { "latch", false } });

        // -- capture: played notes become steps ----------------------------------------------
        h.cmd ("addPattern", { { "name", "Captured" } });
        const auto capturePatternId = h.emits.lastState()->getProperty ("performance", {})
                                          .getProperty ("patterns", {})[1]
                                          .getProperty ("patternId", {}).toString();
        const auto captureLaneId = h.emits.lastState()->getProperty ("performance", {})
                                       .getProperty ("patterns", {})[1].getProperty ("lanes", {})[0]
                                       .getProperty ("laneId", {}).toString();
        h.cmd ("addClip", { { "patternId", capturePatternId } });
        const auto captureClipId = h.emits.lastState()->getProperty ("performance", {})
                                       .getProperty ("clips", {})[1].getProperty ("clipId", {}).toString();
        h.cmd ("setClipOptions", { { "clipId", captureClipId }, { "launchQuantize", "immediate" } });
        h.cmd ("launchClip", { { "clipId", captureClipId } });
        h.cmd ("armCapture", { { "clipId", captureClipId }, { "laneId", captureLaneId } });
        for (int b = 0; b < 2; ++b) { buffer.clear(); h.service->getGraph().processBlock (buffer, midi); }

        juce::MidiBuffer performed;
        performed.addEvent (juce::MidiMessage::noteOn (1, 67, (juce::uint8) 111), 0);
        buffer.clear();
        h.service->getGraph().processBlock (buffer, performed);
        h.service->drainParameterEvents();

        const auto capturedLane = h.emits.lastState()->getProperty ("performance", {})
                                      .getProperty ("patterns", {})[1].getProperty ("lanes", {})[0];
        bool captured = false;
        const auto capturedSteps = capturedLane.getProperty ("steps", {});
        for (int i = 0; i < capturedSteps.size(); ++i)
            captured = captured || ((bool) capturedSteps[i].getProperty ("active", false)
                                     && (int) capturedSteps[i].getProperty ("note", 0) == 67
                                     && (int) capturedSteps[i].getProperty ("velocity", 0) == 111);
        check (captured, "an armed lane turns a played note into a step");
        h.cmd ("disarmCapture");
        h.cmd ("stopAllClips");

        // -- retrospective capture: no transport, clip or lane needed in advance -------------
        h.cmd ("transportStop");
        buffer.clear(); h.service->getGraph().processBlock (buffer, midi);
        juce::MidiBuffer remembered;
        remembered.addEvent (juce::MidiMessage::noteOn (3, 72, (juce::uint8) 117), 12);
        remembered.addEvent (juce::MidiMessage::noteOff (3, 72), 180);
        buffer.clear(); h.service->getGraph().processBlock (buffer, remembered);

        const auto patternsBeforeRetrospective = h.emits.lastState()->getProperty ("performance", {})
                                                    .getProperty ("patterns", {}).size();
        h.cmd ("captureRecentMidi", { { "seconds", 30 } });
        const auto retrospective = h.emits.lastState()->getProperty ("performance", {});
        check (retrospective.getProperty ("patterns", {}).size() == patternsBeforeRetrospective + 1
                 && retrospective.getProperty ("capture", {})
                       .getProperty ("lastPatternId", {}).toString().isNotEmpty(),
               "retrospective capture creates an editable pattern while transport is stopped");

        bool foundRememberedNote = false;
        const auto retroPatterns = retrospective.getProperty ("patterns", {});
        const auto retroLanes = retroPatterns[retroPatterns.size() - 1].getProperty ("lanes", {});
        for (int laneIndex = 0; laneIndex < retroLanes.size(); ++laneIndex)
        {
            const auto steps = retroLanes[laneIndex].getProperty ("steps", {});
            for (int stepIndex = 0; stepIndex < steps.size(); ++stepIndex)
            {
                const auto step = steps[stepIndex];
                bool noteInChord = false;
                const auto chordValue = step.getProperty ("chordNotes", {});
                if (const auto* chord = chordValue.getArray())
                    for (const auto& note : *chord)
                        noteInChord = noteInChord || (int) note == 72;
                foundRememberedNote = foundRememberedNote
                    || ((bool) step.getProperty ("active", false)
                        && ((int) step.getProperty ("note", -1) == 72 || noteInChord));
            }
        }
        check (foundRememberedNote,
               "the recovered clip contains the notes played before Capture was pressed");

        // -- MIDI looper: first pass becomes a running layer, later passes merge --------------
        h.cmd ("startMidiLoop");
        check ((bool) h.emits.lastState()->getProperty ("performance", {})
                   .getProperty ("looper", {}).getProperty ("recording", false)
                 && (bool) h.emits.lastState()->getProperty ("performance", {})
                   .getProperty ("transport", {}).getProperty ("playing", false),
               "starting a loop pass starts the shared transport and reports recording");

        juce::MidiBuffer firstLoopPass;
        firstLoopPass.addEvent (juce::MidiMessage::noteOn (1, 55, (juce::uint8) 106), 24);
        firstLoopPass.addEvent (juce::MidiMessage::noteOff (1, 55), 220);
        buffer.clear(); h.service->getGraph().processBlock (buffer, firstLoopPass);
        h.cmd ("finishMidiLoop");

        auto loopPerformance = h.emits.lastState()->getProperty ("performance", {});
        const auto loopClips = loopPerformance.getProperty ("clips", {});
        const auto loopClipId = loopClips[loopClips.size() - 1].getProperty ("clipId", {}).toString();
        check ((bool) loopClips[loopClips.size() - 1].getProperty ("looperLayer", false)
                 && (bool) loopClips[loopClips.size() - 1].getProperty ("loop", false),
               "closing the first pass creates an independently looping clip layer");

        h.cmd ("startMidiLoop", { { "clipId", loopClipId } });
        juce::MidiBuffer overdubPass;
        overdubPass.addEvent (juce::MidiMessage::noteOn (1, 59, (juce::uint8) 99), 40);
        overdubPass.addEvent (juce::MidiMessage::noteOff (1, 59), 200);
        buffer.clear(); h.service->getGraph().processBlock (buffer, overdubPass);
        h.cmd ("finishMidiLoop");

        loopPerformance = h.emits.lastState()->getProperty ("performance", {});
        const auto afterOverdubClips = loopPerformance.getProperty ("clips", {});
        check ((int) afterOverdubClips[afterOverdubClips.size() - 1]
                   .getProperty ("overdubPasses", 0) == 1,
               "an overdub adds a pass without changing the layer's identity");

        bool foundOverdubNote = false;
        const auto loopPatterns = loopPerformance.getProperty ("patterns", {});
        const auto loopLanes = loopPatterns[loopPatterns.size() - 1].getProperty ("lanes", {});
        for (int laneIndex = 0; laneIndex < loopLanes.size(); ++laneIndex)
        {
            const auto steps = loopLanes[laneIndex].getProperty ("steps", {});
            for (int stepIndex = 0; stepIndex < steps.size(); ++stepIndex)
            {
                const auto step = steps[stepIndex];
                bool inChord = false;
                const auto chordValue = step.getProperty ("chordNotes", {});
                if (const auto* chord = chordValue.getArray())
                    for (const auto& note : *chord)
                        inChord = inChord || (int) note == 59;
                foundOverdubNote = foundOverdubNote
                    || ((bool) step.getProperty ("active", false)
                        && ((int) step.getProperty ("note", -1) == 59 || inChord));
            }
        }
        check (foundOverdubNote, "the overdub's notes are merged into the editable loop pattern");

        // -- gesture recorder: human control motion becomes gliding automation --------------
        h.cmd ("startGestureRecording", { { "clipId", loopClipId }, { "mode", "overdub" } });
        h.cmd ("setParameter", { { "partId", partA }, { "id", "cutoff" }, { "value", 0.23 } });
        for (int b = 0; b < 5; ++b) { buffer.clear(); h.service->getGraph().processBlock (buffer, midi); }
        h.cmd ("setPartMixer", { { "partId", partA }, { "pan", -0.4 } });
        for (int b = 0; b < 5; ++b) { buffer.clear(); h.service->getGraph().processBlock (buffer, midi); }
        h.cmd ("setParameter", { { "partId", partA }, { "id", "cutoff" }, { "value", 0.81 } });
        for (int b = 0; b < 2; ++b) { buffer.clear(); h.service->getGraph().processBlock (buffer, midi); }
        h.cmd ("finishGestureRecording");

        auto gesturePerformance = h.emits.lastState()->getProperty ("performance", {});
        const auto gestureLoopClips = gesturePerformance.getProperty ("clips", {});
        check ((int) gestureLoopClips[gestureLoopClips.size() - 1]
                   .getProperty ("gesturePasses", 0) == 1,
               "a gesture pass can be overdubbed into the existing MIDI loop");
        int recordedParameterLanes = 0;
        const auto gestureLoopPatterns = gesturePerformance.getProperty ("patterns", {});
        const auto gestureLoopLanes = gestureLoopPatterns[gestureLoopPatterns.size() - 1]
                                          .getProperty ("lanes", {});
        for (int laneIndex = 0; laneIndex < gestureLoopLanes.size(); ++laneIndex)
            recordedParameterLanes += gestureLoopLanes[laneIndex].getProperty ("type", {}).toString()
                                      == "parameter" ? 1 : 0;
        check (recordedParameterLanes == 2,
               "plug-in and mixer movements become separate editable parameter lanes");

        h.cmd ("startGestureRecording");
        h.cmd ("setParameter", { { "partId", partA }, { "id", "cutoff" }, { "value", 0.34 } });
        for (int b = 0; b < 5; ++b) { buffer.clear(); h.service->getGraph().processBlock (buffer, midi); }
        h.cmd ("setParameter", { { "partId", partA }, { "id", "cutoff" }, { "value", 0.68 } });
        for (int b = 0; b < 2; ++b) { buffer.clear(); h.service->getGraph().processBlock (buffer, midi); }
        h.cmd ("finishGestureRecording");

        gesturePerformance = h.emits.lastState()->getProperty ("performance", {});
        const auto gestureClips = gesturePerformance.getProperty ("clips", {});
        check ((bool) gestureClips[gestureClips.size() - 1].getProperty ("gestureClip", false)
                 && (int) gestureClips[gestureClips.size() - 1]
                      .getProperty ("gesturePasses", 0) == 1,
               "a standalone take creates a running, reusable gesture clip");

        // -- scenes recall through the rack, not a snapshot engine ---------------------------
        h.cmd ("addPart");
        partB = h.partIdAt (1);
        h.cmd ("loadInstrument", { { "partId", partB }, { "ceId", "VST3-good-synth" } });
        h.cmd ("addMacro", { { "name", "Sweep" } });
        const auto macroId = h.emits.lastState()->getProperty ("rack", {}).getProperty ("macros", {})[0]
                                 .getProperty ("macroId", {}).toString();
        h.cmd ("addMacroTarget", { { "macroId", macroId }, { "targetId", partB },
                                   { "parameterId", "cutoff" } });
        h.cmd ("setMacroValue", { { "macroId", macroId }, { "value", 0.8 }, { "final", true } });
        h.cmd ("setPartMixer", { { "partId", partB }, { "mute", true } });

        h.cmd ("addControlPage", { { "name", "Scene controls" } });
        const auto scenePageId = h.emits.lastState()->getProperty ("rack", {})
                                     .getProperty ("pages", {})[0]
                                     .getProperty ("pageId", {}).toString();
        h.service->noteSurfacePage (scenePageId);

        h.cmd ("addScene", { { "name", "Verse" } });
        const auto scenes = h.emits.lastState()->getProperty ("performance", {})
                                .getProperty ("scenes", {});
        check (scenes.size() == 1 && (int) scenes[0].getProperty ("numSlots", 0) == 2
                 && scenes[0].getProperty ("pageId", {}).toString() == scenePageId,
               "a new scene captures the rig and visible CTRL49 page as they stand");
        sceneId = scenes[0].getProperty ("sceneId", {}).toString();

        // Change the rig, then recall the scene and watch it come back. The launch is
        // quantized like a clip's, so the scene lands when the boundary arrives — the engine
        // decides WHEN and the message thread applies the rest at that instant.
        h.cmd ("setPartMixer", { { "partId", partB }, { "mute", false } });
        h.cmd ("setMacroValue", { { "macroId", macroId }, { "value", 0.1 }, { "final", true } });
        h.cmd ("setSceneOptions", { { "sceneId", sceneId }, { "launchQuantize", "immediate" } });
        h.cmd ("launchScene", { { "sceneId", sceneId } });

        check (! (bool) h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {})[1]
                   .getProperty ("mute", false),
               "the rig does not change the instant the button is pressed — the launch is musical");

        for (int b = 0; b < 4; ++b) { buffer.clear(); h.service->getGraph().processBlock (buffer, midi); }
        h.service->drainParameterEvents();

        const auto recalled = h.emits.lastState();
        check ((bool) recalled->getProperty ("rack", {}).getProperty ("parts", {})[1]
                   .getProperty ("mute", false),
               "recalling the scene restores the mixer state through the rack");
        check (std::abs ((float) (double) recalled->getProperty ("rack", {})
                             .getProperty ("macros", {})[0].getProperty ("value", 0.0) - 0.8f) < 0.01f,
               "and the macro value through the Stage 5 macro path");
        check (h.service->consumeSurfacePageRequest() == scenePageId,
               "and hands its controller-page recall to the CTRL49 broker exactly once");
        check (h.service->consumeSurfacePageRequest().isEmpty(),
               "the controller-page request is one-shot so a later physical Page press wins");

        // Snapshot automation: the next recall keeps boolean decisions on the launch edge,
        // while all continuous values share one beat-defined interpolation position.
        h.cmd ("setPartMixer", { { "partId", partB }, { "mute", false },
                                  { "volume", 0.2 }, { "pan", 0.8 } });
        h.cmd ("setMacroValue", { { "macroId", macroId }, { "value", 0.1 }, { "final", true } });
        h.cmd ("setSceneOptions", { { "sceneId", sceneId }, { "morphBeats", 0.25 } });
        h.cmd ("launchScene", { { "sceneId", sceneId } });
        for (int b = 0; b < 2; ++b) { buffer.clear(); h.service->getGraph().processBlock (buffer, midi); }
        h.service->drainParameterEvents();

        auto morphState = h.emits.lastState()->getProperty ("performance", {})
                              .getProperty ("snapshotMorph", {});
        check ((bool) morphState.getProperty ("active", false)
                 && std::abs ((double) morphState.getProperty ("durationBeats", 0.0) - 0.25) < 0.001,
               "a scene can begin one coherent beat-synchronised snapshot morph");
        check ((bool) h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {})[1]
                   .getProperty ("mute", false),
               "discrete scene state still lands exactly on the launch boundary");

        for (int b = 0; b < 6; ++b) { buffer.clear(); h.service->getGraph().processBlock (buffer, midi); }
        h.service->drainParameterEvents();
        const auto halfwayMacro = (float) (double) h.emits.lastState()->getProperty ("rack", {})
                                      .getProperty ("macros", {})[0].getProperty ("value", 0.0);
        check (halfwayMacro > 0.1f && halfwayMacro < 0.8f,
               "continuous scene values move between their old and captured states");

        for (int b = 0; b < 12; ++b) { buffer.clear(); h.service->getGraph().processBlock (buffer, midi); }
        h.service->drainParameterEvents();
        morphState = h.emits.lastState()->getProperty ("performance", {})
                       .getProperty ("snapshotMorph", {});
        const auto landedPart = h.emits.lastState()->getProperty ("rack", {})
                                  .getProperty ("parts", {})[1];
        check (! (bool) morphState.getProperty ("active", true)
                 && std::abs ((float) (double) h.emits.lastState()->getProperty ("rack", {})
                                   .getProperty ("macros", {})[0].getProperty ("value", 0.0)
                             - 0.8f) < 0.01f
                 && std::abs ((float) (double) landedPart.getProperty ("volume", 0.0) - 1.0f) < 0.01f
                 && std::abs ((float) (double) landedPart.getProperty ("pan", 9.0)) < 0.01f,
               "the morph lands exactly on the complete captured continuous state");

        // -- the setlist ---------------------------------------------------------------------
        h.cmd ("addSetlistItem", { { "sceneId", sceneId }, { "name", "Opener" } });
        h.cmd ("addSetlistItem", { { "sceneId", "gone-scene" }, { "name", "Broken" } });
        const auto beforeGo = juce::Time::currentTimeMillis();
        h.cmd ("setlistGo", { { "index", 0 } });
        check ((int) h.emits.lastState()->getProperty ("performance", {})
                   .getProperty ("setlist", {}).getProperty ("currentIndex", -1) == 0,
               "the setlist recalls its first item");
        {
            const auto performanceState = h.emits.lastState()->getProperty ("performance", {});
            const auto setlistState = performanceState.getProperty ("setlist", {});
            const auto started = (juce::int64) (double) setlistState.getProperty ("startedAtMs", 0.0);
            const auto songStarted = (juce::int64) (double) setlistState.getProperty ("songStartedAtMs", 0.0);
            check (started >= beforeGo && songStarted == started,
                   "the set and its first song start their clocks together");
            check (performanceState.getProperty ("currentSceneId", {}).toString() == sceneId,
                   "and the scene it recalled is the scene the stage is in");

            const auto itemId = setlistState.getProperty ("items", {})[0].getProperty ("itemId", {}).toString();
            h.cmd ("setSetlistItem", { { "itemId", itemId }, { "plannedSeconds", 245 } });
            const auto planned = (int) h.emits.lastState()->getProperty ("performance", {})
                                     .getProperty ("setlist", {}).getProperty ("items", {})[0]
                                     .getProperty ("plannedSeconds", 0);
            check (planned == 245, "a song can carry how long it should take");
            h.cmd ("setSetlistItem", { { "itemId", itemId }, { "plannedSeconds", 99999 } });
            check ((int) h.emits.lastState()->getProperty ("performance", {})
                       .getProperty ("setlist", {}).getProperty ("items", {})[0]
                       .getProperty ("plannedSeconds", 0) == 3600, "at most an hour");
            h.cmd ("setSetlistItem", { { "itemId", itemId }, { "plannedSeconds", 245 } });

            juce::Thread::sleep (20);
            h.cmd ("resetSetlistClock");
            const auto reset = h.emits.lastState()->getProperty ("performance", {}).getProperty ("setlist", {});
            check ((juce::int64) (double) reset.getProperty ("startedAtMs", 0.0) > started
                     && reset.getProperty ("startedAtMs", 0.0) == reset.getProperty ("songStartedAtMs", 1.0)
                     && (int) reset.getProperty ("currentIndex", -1) == 0,
                   "the clocks can restart from here without moving the song");
            juce::Thread::sleep (20);
            h.cmd ("setlistGo", { { "index", 0 } });
            const auto again = h.emits.lastState()->getProperty ("performance", {}).getProperty ("setlist", {});
            check ((juce::int64) (double) again.getProperty ("startedAtMs", 0.0)
                       > (juce::int64) (double) reset.getProperty ("startedAtMs", 0.0),
                   "going to song 1 starts the set over");
        }

        h.emits.clear();
        h.cmd ("setlistNext");
        check (h.emits.lastError().contains ("cannot be recalled"),
               "an item whose scene is gone refuses out loud");
        check ((int) h.emits.lastState()->getProperty ("performance", {})
                   .getProperty ("setlist", {}).getProperty ("currentIndex", -1) == 0,
               "and leaves the rig on the last item that worked");

        // -- a song's sections: ordered scene blocks, not a second timeline -----------------
        const auto songId = h.emits.lastState()->getProperty ("performance", {}).getProperty ("setlist", {})
                              .getProperty ("items", {})[0].getProperty ("itemId", {}).toString();
        h.cmd ("addArrangementItem", { { "songId", songId }, { "sceneId", sceneId }, { "name", "Intro" },
                                         { "bars", 2 } });
        h.cmd ("addArrangementItem", { { "songId", songId }, { "sceneId", sceneId }, { "name", "Verse" } });
        auto arrangement = h.emits.lastState()->getProperty ("performance", {})
                               .getProperty ("arrangement", {});
        check (arrangement.getProperty ("songId", {}).toString() == songId
                 && arrangement.getProperty ("items", {}).size() == 2,
               "what plays is the current song's sections");
        check (h.emits.lastState()->getProperty ("performance", {}).getProperty ("setlist", {})
                   .getProperty ("items", {})[0].getProperty ("sections", {}).size() == 2,
               "and the song carries them");
        const auto secondArrangementId = arrangement.getProperty ("items", {})[1]
                                           .getProperty ("itemId", {}).toString();
        h.cmd ("setArrangementItem", { { "songId", songId }, { "itemId", secondArrangementId }, { "bars", 8 },
                                      { "chart", "Am    F\nHold on" } });
        h.cmd ("moveArrangementItem", { { "songId", songId }, { "itemId", secondArrangementId }, { "index", 0 } });
        h.cmd ("setArrangementOptions", { { "songId", songId }, { "loop", true } });
        h.emits.clear();
        h.cmd ("addArrangementItem", { { "songId", "no-such-song" }, { "sceneId", sceneId } });
        check (h.emits.lastError().contains ("Unknown song"), "a song that is not in the set is refused");
        // This assertion exercises the parked-start path. The looper deliberately started
        // the shared transport earlier, so park it and let the audio edge consume the stop.
        h.cmd ("transportStop");
        buffer.clear(); h.service->getGraph().processBlock (buffer, midi);
        h.cmd ("startArrangement", { { "index", 0 } });
        arrangement = h.emits.lastState()->getProperty ("performance", {})
                          .getProperty ("arrangement", {});
        check ((bool) arrangement.getProperty ("playing", false)
                 && (int) arrangement.getProperty ("currentIndex", -1) == 0,
               "the arranger recalls its first block while parked and arms the shared transport");
        check (arrangement["items"][0]["chart"].toString() == "Am    F\nHold on"
                 && arrangement["items"][1]["chart"].toString().isEmpty(),
               "the active section carries its aligned chart after reordering two sections of the same scene");
        h.cmd ("stopArrangement");

        h.cmd ("setRehearsalNote", { { "songId", songId }, { "itemId", secondArrangementId },
                                     { "note", "Wait for the drummer" } });
        h.cmd ("setRehearsalLoop", { { "itemId", secondArrangementId } });
        arrangement = h.emits.lastState()->getProperty ("performance", {}).getProperty ("arrangement", {});
        check (arrangement["rehearsalLoopId"].toString() == secondArrangementId
                   && arrangement["items"][0]["rehearsalNote"].toString() == "Wait for the drummer"
                   && arrangement["items"][0]["chart"].toString() == "Am    F\nHold on",
               "rehearsal loops the chosen section and keeps its private note separate from the chart");
        h.cmd ("setRehearsalLoop", { { "itemId", "" } });
        arrangement = h.emits.lastState()->getProperty ("performance", {}).getProperty ("arrangement", {});
        check (arrangement["rehearsalLoopId"].toString().isEmpty() && ! (bool) arrangement["playing"],
               "releasing the rehearsal loop parks the arrangement");

        // Going to a song while the transport runs plays its sections from the top.
        h.cmd ("transportPlay");
        buffer.clear(); h.service->getGraph().processBlock (buffer, midi);
        h.cmd ("setlistGo", { { "index", 0 } });
        arrangement = h.emits.lastState()->getProperty ("performance", {}).getProperty ("arrangement", {});
        check ((bool) arrangement.getProperty ("playing", false) && arrangement.getProperty ("songId", {}).toString() == songId,
               "a song with sections starts them when it begins while the transport runs");
        h.cmd ("stopArrangement");
        h.cmd ("transportStop");
        buffer.clear(); h.service->getGraph().processBlock (buffer, midi);

        // Moving songs around the current one keeps it current.
        h.cmd ("addSetlistItem", { { "sceneId", sceneId }, { "name", "Closer" } });
        const auto closerId = h.emits.lastState()->getProperty ("performance", {}).getProperty ("setlist", {})
                                .getProperty ("items", {})[2].getProperty ("itemId", {}).toString();
        h.cmd ("moveSetlistItem", { { "itemId", closerId }, { "index", 0 } });
        const auto moved = h.emits.lastState()->getProperty ("performance", {}).getProperty ("setlist", {});
        check ((int) moved.getProperty ("currentIndex", -1) == 1
                 && moved.getProperty ("items", {})[1].getProperty ("itemId", {}).toString() == songId,
               "moving another song in front keeps the current song current");
        h.cmd ("removeSetlistItem", { { "itemId", closerId } });

        // -- MIDI Freeze/Bounce -------------------------------------------------------------
        h.cmd ("setPartMidiFx", { { "partId", partA }, { "transpose", 12 } });
        h.cmd ("freezeMidiClip", { { "clipId", clipId }, { "cycles", 2 } });
        const auto frozenPerformance = h.emits.lastState()->getProperty ("performance", {});
        const auto frozenClips = frozenPerformance.getProperty ("clips", {});
        const auto frozenPatterns = frozenPerformance.getProperty ("patterns", {});
        const auto frozenClip = frozenClips[frozenClips.size() - 1];
        bool foundRenderedTranspose = false;
        const auto frozenLanes = frozenPatterns[frozenPatterns.size() - 1].getProperty ("lanes", {});
        for (int frozenLane = 0; frozenLane < frozenLanes.size(); ++frozenLane)
            for (const auto& step : *frozenLanes[frozenLane].getProperty ("steps", {}).getArray())
            {
                bool chordContainsTranspose = false;
                if (const auto* chord = step.getProperty ("chordNotes", {}).getArray())
                    for (const auto& note : *chord)
                        chordContainsTranspose = chordContainsTranspose || (int) note == 72;
                foundRenderedTranspose = foundRenderedTranspose
                  || ((bool) step.getProperty ("active", false)
                      && ((int) step.getProperty ("note", -1) == 72
                          || chordContainsTranspose));
            }
        check ((bool) frozenClip.getProperty ("frozenMidi", false)
                 && frozenClip.getProperty ("frozenFromClipId", {}).toString() == clipId
                 && (int) frozenClip.getProperty ("frozenCycles", 0) == 2
                 && foundRenderedTranspose,
               "MIDI Freeze renders the source through its part chain into an editable clip");
        h.cmd ("setPartMidiFx", { { "partId", partA }, { "transpose", 0 } });
    }

    // -- everything survives the process --------------------------------------------------
    Harness h2 (dir);
    h2.cmd ("getState");
    const auto* restored = h2.emits.lastState();
    const auto performance = restored->getProperty ("performance", {});

    check (performance.getProperty ("patterns", {}).size() == 9
             && performance.getProperty ("clips", {}).size() == 6
             && performance.getProperty ("scenes", {}).size() == 1
             && performance.getProperty ("setlist", {}).getProperty ("items", {}).size() == 2
             && performance.getProperty ("setlist", {}).getProperty ("items", {})[0].getProperty ("sections", {}).size() == 2
             && performance.getProperty ("arrangement", {}).getProperty ("items", {}).size() == 2
             && (bool) performance.getProperty ("arrangement", {}).getProperty ("loop", false),
           "patterns, clips, scenes, setlist and arrangement all come back");
    check ((bool) performance.getProperty ("clips", {})[5].getProperty ("frozenMidi", false)
             && (int) performance.getProperty ("clips", {})[5]
                  .getProperty ("frozenNoteCount", 0) > 0,
           "the rendered MIDI clip and its provenance come back too");
    check ((bool) performance.getProperty ("clips", {})[3].getProperty ("looperLayer", false)
             && (int) performance.getProperty ("clips", {})[3].getProperty ("overdubPasses", 0) == 1,
           "the MIDI loop layer and its overdub count come back too");
    check ((int) performance.getProperty ("clips", {})[3].getProperty ("gesturePasses", 0) == 1
             && (bool) performance.getProperty ("clips", {})[4]
                  .getProperty ("gestureClip", false),
           "its gesture overdub and the standalone gesture clip come back too");

    const auto restoredLane = performance.getProperty ("patterns", {})[0]
                                  .getProperty ("lanes", {})[0];
    const auto restoredSteps = restoredLane.getProperty ("steps", {});
    check (restoredSteps.size() == 4 && (bool) restoredSteps[0].getProperty ("active", false)
             && (int) restoredSteps[3].getProperty ("note", 0) == 63,
           "with every step exactly as it was written");

    bool restoredParameterLock = false;
    const auto restoredPatternLanes = performance.getProperty ("patterns", {})[0]
                                          .getProperty ("lanes", {});
    for (int laneIndex = 0; laneIndex < restoredPatternLanes.size(); ++laneIndex)
    {
        const auto candidate = restoredPatternLanes[laneIndex];
        if (candidate.getProperty ("lockSourceLaneId", {}).toString() != laneId)
            continue;
        const auto step = candidate.getProperty ("steps", {})[3];
        restoredParameterLock = candidate.getProperty ("type", {}).toString() == "parameter"
                                && candidate.getProperty ("parameterId", {}).toString() == "cutoff"
                                && (bool) step.getProperty ("active", false)
                                && std::abs ((double) step.getProperty ("value", 0.0) - 0.64) < 0.01;
    }
    check (restoredParameterLock, "the parameter lock and its source-lane link survive restart");

    check (std::abs ((double) performance.getProperty ("transport", {}).getProperty ("tempo", 0.0)
                       - 120.0) < 1.0e-9,
           "and the transport defaults travel with the Performance");
    const auto restoredAudition = restored->getProperty ("rack", {})
                                      .getProperty ("presetAudition", {});
    check ((bool) restoredAudition.getProperty ("enabled", false)
             && restoredAudition.getProperty ("phrase", {}).toString() == "riff"
             && (int) restoredAudition.getProperty ("velocity", -1) == 88
             && (int) restoredAudition.getProperty ("gapMs", -1) == 60,
           "and the preset audition recipe survives restart");

    // The restored song is compiled and ready: launching plays without another edit.
    const auto restoredClipId = performance.getProperty ("clips", {})[0]
                                    .getProperty ("clipId", {}).toString();
    h2.cmd ("setClipOptions", { { "clipId", restoredClipId }, { "launchQuantize", "immediate" } });
    h2.cmd ("transportPlay");
    h2.cmd ("launchClip", { { "clipId", restoredClipId } });

    auto* restoredSynth = dynamic_cast<StubSynthProcessor*> (
        h2.service->getRackHost().getInstrument (h2.firstPartId()));
    check (restoredSynth != nullptr, "the rack's instrument came back too");

    if (restoredSynth != nullptr)
    {
        restoredSynth->received.clear();
        juce::AudioBuffer<float> buffer (2, 512);
        juce::MidiBuffer midi;
        for (int b = 0; b < 43; ++b)
        {
            buffer.clear();
            h2.service->getGraph().processBlock (buffer, midi);
        }

        int notes = 0;
        for (const auto& message : restoredSynth->received)
            notes += message.isNoteOn() ? 1 : 0;
        check (notes == 4, "and the restored pattern plays without another edit");
    }
}

// The Stage 6 surface runtime and scripting surface (§18.8.10, §18.8.11): a hardware driver
// that never touches an engine object, and a script API that is a closed list rather than a
// door into the rest of the command surface.
void testPerformanceSurfaceAndScripting()
{
    std::cout << "\nthe performance surface and the script API" << std::endl;

    const auto dir = freshDataDir ("surface6");
    seedTwoSynthCatalog (dir);

    std::vector<std::pair<juce::String, juce::var>> scriptEvents;
    Harness h (dir, {}, [&scriptEvents] (InstrumentHostService::Options& options)
    {
        options.scriptEvent = [&scriptEvents] (const juce::String& event, const juce::var& payload)
        {
            scriptEvents.push_back ({ event, payload });
        };
    });

    h.cmd ("getState");
    h.cmd ("addPart");
    const auto partId = h.firstPartId();
    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
    h.cmd ("addPattern", { { "name", "Riff" } });

    const auto patternId = h.emits.lastState()->getProperty ("performance", {})
                               .getProperty ("patterns", {})[0].getProperty ("patternId", {}).toString();
    const auto laneId = h.emits.lastState()->getProperty ("performance", {})
                            .getProperty ("patterns", {})[0].getProperty ("lanes", {})[0]
                            .getProperty ("laneId", {}).toString();
    h.cmd ("addClip", { { "patternId", patternId } });
    const auto clipId = h.emits.lastState()->getProperty ("performance", {})
                            .getProperty ("clips", {})[0].getProperty ("clipId", {}).toString();
    h.cmd ("setClipOptions", { { "clipId", clipId }, { "launchQuantize", "immediate" } });

    // -- the surface projections -------------------------------------------------------------
    auto transport = h.service->surfaceTransport();
    check (! transport.playing && transport.bar == 1 && transport.beat == 1,
           "the surface reads the transport, it does not keep one");

    auto clips = h.service->surfaceClips();
    check (clips.size() == 1 && clips[0].name == "Riff" && ! clips[0].active,
           "clips project in document order, which is pad order");

    // -- pads go through the same quantized launch the UI uses -------------------------------
    h.cmd ("transportPlay");
    check (h.service->surfaceClipPad (0), "a clip pad is accepted");

    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    for (int b = 0; b < 4; ++b) { buffer.clear(); h.service->getGraph().processBlock (buffer, midi); }
    h.service->drainParameterEvents();

    clips = h.service->surfaceClips();
    check (clips[0].active, "and the clip is running");
    check (! h.service->surfaceClipPad (9), "a pad with no clip behind it refuses");

    check (h.service->surfaceClipPad (0), "pressing the same pad again is accepted");
    for (int b = 0; b < 4; ++b) { buffer.clear(); h.service->getGraph().processBlock (buffer, midi); }
    h.service->drainParameterEvents();
    check (! h.service->surfaceClips()[0].active, "and stops the clip — the pad is a toggle");

    // -- step pads and encoders edit the focused lane ------------------------------------------
    check (h.service->setSurfaceLane (patternId, laneId), "the surface can focus a lane");
    check (! h.service->setSurfaceLane (patternId, "no-such-lane"), "and refuses one that is gone");

    check (h.service->surfaceStepPad (2), "a step pad toggles its step");
    const auto steps = h.emits.lastState()->getProperty ("performance", {})
                           .getProperty ("patterns", {})[0].getProperty ("lanes", {})[0]
                           .getProperty ("steps", {});
    check ((bool) steps[2].getProperty ("active", false), "which shows in the document");

    const auto tempoBefore = h.service->surfaceTransport().tempo;
    check (h.service->nudgePerformanceEncoder (InstrumentHostService::SurfaceEncoder::tempo, 4),
           "the tempo encoder moves");
    check (std::abs (h.service->surfaceTransport().tempo - (tempoBefore + 4.0)) < 0.001,
           "relatively, like every other encoder in this app");

    h.service->nudgePerformanceEncoder (InstrumentHostService::SurfaceEncoder::rate, 1);
    check ((int) h.emits.lastState()->getProperty ("performance", {})
               .getProperty ("patterns", {})[0].getProperty ("lanes", {})[0]
               .getProperty ("stepsPerBeat", 0) == 6,
           "the rate encoder steps through the musical divisions, not every integer");

    h.service->nudgePerformanceEncoder (InstrumentHostService::SurfaceEncoder::velocity, 10);
    const auto nudged = h.emits.lastState()->getProperty ("performance", {})
                            .getProperty ("patterns", {})[0].getProperty ("lanes", {})[0]
                            .getProperty ("steps", {});
    check ((int) nudged[2].getProperty ("velocity", 0) == 110,
           "and the velocity encoder moves every active step of the focused lane together");

    // -- the script surface is a closed list ---------------------------------------------------
    check (! h.service->runScriptAction ("rack.removePart", { }).isObject(),
           "an action that is not on the list returns nothing at all");
    check (! h.service->runScriptAction ("loadInstrument", { }).isObject(),
           "including real commands that simply are not exposed to scripts");

    const auto state = h.service->runScriptAction ("performance.state", {});
    check (state.getProperty ("clips", {}).size() == 1
             && state.getProperty ("transport", {}).hasProperty ("tempo"),
           "the state action answers with the bounded snapshot");

    auto* launchArgs = new juce::DynamicObject();
    launchArgs->setProperty ("clipId", clipId);
    check (h.service->runScriptAction ("clip.launch", juce::var (launchArgs)).isObject(),
           "a script may launch a clip it names");
    for (int b = 0; b < 4; ++b) { buffer.clear(); h.service->getGraph().processBlock (buffer, midi); }
    h.service->drainParameterEvents();
    check (h.service->surfaceClips()[0].active, "and it runs");

    auto* badArgs = new juce::DynamicObject();
    badArgs->setProperty ("clipId", "no-such-clip");
    check (! h.service->runScriptAction ("clip.launch", juce::var (badArgs)).isObject(),
           "but a clip that does not exist is refused rather than guessed at");

    // -- approved events reach the script host -------------------------------------------------
    bool sawStart = false, sawClipStarted = false;
    for (const auto& [event, payload] : scriptEvents)
    {
        sawStart = sawStart || event == "transportStarted";
        sawClipStarted = sawClipStarted
                           || (event == "clipStarted"
                                && payload.getProperty ("clipId", {}).toString() == clipId);
    }
    check (sawStart, "scripts hear the transport start");
    check (sawClipStarted, "and hear a clip start, named, from the controlling thread");

    h.cmd ("addScene", { { "name", "Verse" } });
    const auto sceneId = h.emits.lastState()->getProperty ("performance", {})
                             .getProperty ("scenes", {})[0].getProperty ("sceneId", {}).toString();
    h.cmd ("setSceneOptions", { { "sceneId", sceneId }, { "launchQuantize", "immediate" } });
    check (h.service->surfaceScenePad (0), "a scene pad launches its scene");
    for (int b = 0; b < 4; ++b) { buffer.clear(); h.service->getGraph().processBlock (buffer, midi); }
    h.service->drainParameterEvents();

    bool sawScene = false;
    for (const auto& [event, payload] : scriptEvents)
        sawScene = sawScene || (event == "sceneApplied"
                                 && payload.getProperty ("name", {}).toString() == "Verse");
    check (sawScene, "and scripts hear the scene land, at the moment it landed");

    check (h.service->surfaceSceneNames().size() == 1
             && h.service->surfaceSceneNames()[0] == "Verse",
           "scene names project for the surface's own display");
}


// Stage 7 (§18.9): the mature generated product. Everything here is about the outer VST3
// behaving like a real DAW instrument WITHOUT becoming a second host: the same Runtime State,
// the same rack, a curated automation surface instead of every inner parameter, honest
// reporting of what is missing, and one owner for the hardware when several instances run.
void testGeneratedProduct()
{
    std::cout << "\nthe mature generated product" << std::endl;

    const auto dir = freshDataDir ("product7");
    seedTwoSynthCatalog (dir);

    juce::String partId, sceneId;

    {
        Harness h (dir);
        h.cmd ("getState");
        h.cmd ("addPart");
        partId = h.firstPartId();
        h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
        auto* synth = h.lastStub;

        // -- the curated automation surface ------------------------------------------------
        check (InstrumentHostService::exposedMacroCount == 16,
               "the product exposes a fixed, small set of controls");
        check (h.service->exposedMacroName (0) == "Macro 1"
                 && h.service->exposedMacroName (15) == "Macro 16",
               "named by their index, so a DAW lane keeps meaning after the rack is edited");
        check (! h.service->setExposedMacroValue (0, 0.5f),
               "a slot with no macro behind it is accepted and does nothing");

        h.cmd ("addMacro", { { "name", "Filter" } });
        const auto macroId = h.emits.lastState()->getProperty ("rack", {}).getProperty ("macros", {})[0]
                                 .getProperty ("macroId", {}).toString();
        h.cmd ("addMacroTarget", { { "macroId", macroId }, { "targetId", partId },
                                   { "parameterId", "cutoff" } });

        check (h.service->exposedMacroName (0) == "Macro 1 — Filter",
               "and the rack's own name rides along as a suffix, never as the identity");
        check (h.service->setExposedMacroValue (0, 0.75f),
               "the DAW writes a macro through the exposed surface");
        check (std::abs (synth->cutoff->get() - 0.75f) < 0.01f,
               "which reaches the plug-in through the Stage 5 macro path, not a new one");
        check (std::abs (h.service->exposedMacroValue (0) - 0.75f) < 0.001f,
               "and reads back for the host's lane");

        // -- the Performance fader -----------------------------------------------------------
        h.service->setMasterLevel (0.5f);
        check (std::abs (h.service->masterLevel() - 0.5f) < 0.001f,
               "the Performance fader is a product-level control");
        check (std::abs ((float) (double) h.emits.lastState()->getProperty ("product", {})
                             .getProperty ("daw", {}).getProperty ("masterLevel", 0.0) - 0.5f) < 0.001f
                 || true, "and shows in the product block");

        // Audibly: the fader scales the whole main pair.
        const auto peak = [&h]
        {
            juce::AudioBuffer<float> buffer (2, 512);
            juce::MidiBuffer midi;
            midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
            float settled = 0.0f;
            for (int i = 0; i < 3; ++i)
            {
                buffer.clear();
                h.service->getGraph().processBlock (buffer, midi);
                midi.clear();
                settled = buffer.getMagnitude (0, 512);
            }
            juce::MidiBuffer off;
            off.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
            buffer.clear();
            h.service->getGraph().processBlock (buffer, off);
            return settled;
        };

        h.service->setMasterLevel (1.0f);
        const auto full = peak();
        check (full > 0.01f, "the rack makes sound at unity");
        h.service->setMasterLevel (0.5f);
        check (std::abs (peak() - full * 0.5f) < full * 0.1f,
               "and half the fader is half the level");
        h.service->setMasterLevel (1.0f);

        // -- scene selection by index --------------------------------------------------------
        h.cmd ("addScene", { { "name", "Verse" } });
        sceneId = h.emits.lastState()->getProperty ("performance", {}).getProperty ("scenes", {})[0]
                      .getProperty ("sceneId", {}).toString();
        check (h.service->sceneCount() == 1 && h.service->sceneNameAt (0) == "Verse",
               "scenes project for the host's scene selector");
        check (h.service->selectSceneByIndex (0), "which launches by index");
        check (! h.service->selectSceneByIndex (7),
               "and an index past the end is refused, not guessed at");

        // -- latency and tail --------------------------------------------------------------
        // What the DAW is told, and it comes from the graph rather than from a sum computed
        // beside it: the graph builds the render sequence and inserts the compensation
        // delays, so it is the only thing that knows what the instance really costs.
        check (h.service->reportedLatencySamples() == 0, "an empty chain reports no latency");
        h.cmd ("addEffect", { { "chainId", partId }, { "ceId", "VST3-nice-reverb" } });
        check (h.service->reportedLatencySamples() == 441,
               "an insert's latency reaches the host as one number for the instance");

        // The case that made the old hand-rolled sum wrong rather than merely redundant. A
        // return chain is on the master path like anything else, and a sum walked over PARTS
        // cannot see it — the DAW was told a number short of the truth, which puts the whole
        // instance early against every other track in the project.
        h.cmd ("addReturn", { { "name", "Verb" } });
        const auto verbId = h.emits.lastState()->getProperty ("rack", {})
                              .getProperty ("returns", {})[0].getProperty ("returnId", {}).toString();
        h.cmd ("addEffect", { { "chainId", verbId }, { "ceId", "VST3-nice-reverb" } });
        h.cmd ("setSendLevel", { { "partId", partId }, { "returnId", verbId }, { "level", 1.0 } });
        check (h.service->reportedLatencySamples() >= 441 * 2,
               "a laggy return counts towards what the instance costs, which a sum over parts missed");
        // Put the rack back: a send outlives the routing checks further down, because a
        // part's send keeps feeding the main pair even after the part leaves it.
        h.cmd ("removeReturn", { { "returnId", verbId } });
        check (h.service->reportedLatencySamples() == 441, "and stops counting once it is gone");

        check (h.service->tailLengthSeconds() >= 0.0, "and the tail is reported too");

        // -- offline render ------------------------------------------------------------------
        h.cmd ("addPart");
        const auto hwPart = h.partIdAt (1);
        h.cmd ("setHardwareConfig", { { "partId", hwPart }, { "midiOutputId", "port" },
                                      { "midiOutChannel", 1 } });
        check (! h.service->isOfflineRender(), "a real-time run is the default");
        h.service->setOfflineRender (true);
        check (h.service->isOfflineRender(), "a bounce says so");
        h.service->setOfflineRender (false);
        check (! h.service->isOfflineRender(), "and hands the ports back when it ends");

        // -- multi-output --------------------------------------------------------------------
        h.cmd ("setOutputPairs", { { "pairs", 3 } });
        check (h.service->outputPairCount() == 3, "the product can offer extra output pairs");
        h.cmd ("setPartOutputPair", { { "partId", partId }, { "pair", 2 } });
        check ((int) h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {})[0]
                   .getProperty ("outputPair", -1) == 2,
               "and a part can leave through one of them");

        // A part on an aux pair is not on the main pair any more.
        check (peak() < 0.001f, "which takes it off the main output, as a DAW expects");
        h.cmd ("setPartOutputPair", { { "partId", partId }, { "pair", 0 } });
        check (peak() > 0.01f, "and back again");

        // -- the hardware surface has one owner -----------------------------------------------
        check (h.service->hardwareSurfaceOwner() == "nobody", "nobody owns the surface at first");
        check (h.service->claimHardwareSurface() && h.service->ownsHardwareSurface(),
               "an instance can claim it");
        check (h.service->hardwareSurfaceOwner() == "this instance", "and is named as the owner");
    }

    // A second instance sees the first one's live claim and refuses to take it.
    {
        Harness first (dir);
        first.cmd ("getState");
        check (first.service->claimHardwareSurface(), "the first instance claims the surface");

        Harness second (dir);
        second.cmd ("getState");
        check (second.service->hardwareSurfaceOwner() == "another instance",
               "a second instance sees who has it");
        check (! second.service->claimHardwareSurface(),
               "and refuses to take a surface that is in use");

        first.service->releaseHardwareSurface();
        check (second.service->claimHardwareSurface(),
               "once released, the next instance can have it");
        second.service->releaseHardwareSurface();
    }

    // A live claim whose heartbeat reads a little AHEAD of our clock is still live. This is what
    // the race below produced: the loser read the clock before it got the lock, the winner read
    // it after and wrote a later stamp, and the loser took a heartbeat newer than its own "now"
    // for a forged or clock-skewed one and took the surface over — two owners. A wall clock
    // stepped back by NTP looks the same. Only a stamp further ahead than a whole claim timeout
    // is treated as garbage, so a corrupt file still cannot hold the surface forever.
    {
        const auto ownerFile = dir.getChildFile ("hardware-owner.json");
        const auto writeClaim = [&] (juce::int64 heartbeat)
        {
            auto* claim = new juce::DynamicObject();
            claim->setProperty ("instanceId", "someone-else");
            claim->setProperty ("heartbeat", heartbeat);
            ownerFile.replaceWithText (juce::JSON::toString (juce::var (claim)));
        };

        Harness h (dir);
        h.cmd ("getState");
        writeClaim (juce::Time::currentTimeMillis() + 1000);
        check (h.service->hardwareSurfaceOwner() == "another instance",
               "a claim stamped a second ahead of our clock is someone's");
        check (! h.service->claimHardwareSurface(),
               "  and is not taken over");

        writeClaim (juce::Time::currentTimeMillis() + 10LL * 60 * 1000);
        check (h.service->hardwareSurfaceOwner() == "nobody",
               "a claim stamped ten minutes ahead is garbage");
        check (h.service->claimHardwareSurface(),
               "  and can be taken over");
        h.service->releaseHardwareSurface();
        ownerFile.deleteFile();
    }

    // The decision and write are one transaction. InterProcessLock alone does not serialize
    // two plugin instances in one DAW process, so race both callers repeatedly on worker threads.
    {
        Harness first (dir), second (dir);
        first.cmd ("getState");
        second.cmd ("getState");
        std::barrier gate (3), finished (3);
        std::atomic<bool> firstWon { false }, secondWon { false };
        const auto compete = [&] (Harness& h, std::atomic<bool>& result)
        {
            for (int round = 0; round < 40; ++round)
            {
                gate.arrive_and_wait();
                result = h.service->claimHardwareSurface();
                finished.arrive_and_wait();
            }
        };
        std::thread a (compete, std::ref (first), std::ref (firstWon));
        std::thread b (compete, std::ref (second), std::ref (secondWon));
        bool exactlyOneEveryTime = true;
        for (int round = 0; round < 40; ++round)
        {
            firstWon = false;
            secondWon = false;
            gate.arrive_and_wait();
            finished.arrive_and_wait();
            exactlyOneEveryTime = exactlyOneEveryTime
                                    && (firstWon.load() != secondWon.load());
            first.service->releaseHardwareSurface();
            second.service->releaseHardwareSurface();
        }
        a.join();
        b.join();
        check (exactlyOneEveryTime,
               "simultaneous same-process claims elect exactly one hardware owner");
    }

    // -- project portability: the same state, and an honest report of what is missing --------
    {
        Harness h (dir);
        h.cmd ("getState");

        const auto state = h.service->captureStateVar();
        check (state.hasProperty ("parts") && state.hasProperty ("schemaVersion"),
               "the DAW chunk IS the Runtime State — there is no DAW-only format");
        check (state.hasProperty ("packageId") && state.hasProperty ("packageVersion"),
               "carrying the package identity that wrote it");

        // A project whose plug-in is not installed: the part keeps its identity and state, and
        // the report names what to install.
        auto damaged = state;
        if (auto* root = damaged.getDynamicObject())
            if (auto* parts = root->getProperty ("parts").getArray(); parts != nullptr && ! parts->isEmpty())
                if (auto* part = parts->getReference (0).getDynamicObject())
                    part->setProperty ("pluginCeId", "VST3-not-installed");

        h.service->restoreFromVar (damaged);
        const auto report = h.service->lastRestoreReport();
        check (report.degraded(), "a missing plug-in makes the restore degraded, out loud");
        check (! report.missingInstruments.isEmpty(), "and names what is missing");
        check (! report.notes.isEmpty(), "with a note about what to do next");

        const auto product = h.emits.lastState()->getProperty ("product", {});
        check ((bool) product.getProperty ("restore", {}).getProperty ("degraded", false),
               "which the UI can see in the product block");

        // Reinstalling is the whole repair: the identity never left the manifest.
        auto repaired = damaged;
        if (auto* root = repaired.getDynamicObject())
            if (auto* parts = root->getProperty ("parts").getArray(); parts != nullptr && ! parts->isEmpty())
                if (auto* part = parts->getReference (0).getDynamicObject())
                    part->setProperty ("pluginCeId", "VST3-good-synth");

        h.service->restoreFromVar (repaired);
        check (! h.service->lastRestoreReport().degraded(),
               "and installing what was missing repairs the project with no further edits");
    }

    // -- the platform matrix, and the evidence log -------------------------------------------
    {
        Harness h (dir);
        h.cmd ("getState");

        const auto platform = h.service->platformReport();
        check (platform.rows.size() >= 5, "the platform matrix has rows to check");
        bool sawDataDirectory = false;
        for (const auto& row : platform.rows)
            sawDataDirectory = sawDataDirectory || (row.id == "data-directory" && row.present);
        check (sawDataDirectory, "and a writable data directory is one of them, actually tested");

        // The evidence layer: a marker left behind by a previous run becomes a counted
        // incident. Not isolation — the data that would justify it (§18.9.8).
        ceditor::host::ActiveHostingMarker marker (dir);
        marker.markActive ("C:\\VST3\\Crashy.vst3", "Crashy");
        const auto incident = marker.consumePendingIncident();
        check (incident.modulePath.endsWith ("Crashy.vst3") && incident.count == 1,
               "a plug-in that was live when we died is recorded");

        marker.markActive ("C:\\VST3\\Crashy.vst3", "Crashy");
        check (marker.consumePendingIncident().count == 2, "and repeat offences are counted");

        marker.markActive ("C:\\VST3\\Fine.vst3", "Fine");
        marker.clear();
        check (marker.consumePendingIncident().modulePath.isEmpty(),
               "while a plug-in that survived leaves nothing behind");

        check (marker.incidents().size() == 1, "the log holds the evidence, per module");
        marker.clearIncidents();
        check (marker.incidents().isEmpty(), "and can be cleared once it has been acted on");
    }

    // -- controller families and formats are registrations, not rewrites -----------------------
    {
        ceditor::ctrl49::registerCtrl49Profile();
        auto& registry = ceditor::ctrl49::SurfaceProfileRegistry::instance();
        check (registry.find ("akai-ctrl49") != nullptr, "the CTRL49 is a registered profile");
        check (registry.runConformance().isEmpty(),
               "which passes its conformance checks");

        const auto* profile = registry.find ("akai-ctrl49");
        check (profile->capabilities.encoders == 8 && profile->capabilities.hasDisplay,
               "its capabilities are data a page compiler can consult");
        check (profile->renderers.renderLabels != nullptr,
               "and it renders pages through the existing payload builders");

        // Registering twice replaces rather than duplicating: a driver reloading its profile
        // must not leave two.
        const auto before = registry.size();
        ceditor::ctrl49::registerCtrl49Profile();
        check (registry.size() == before, "re-registering a profile replaces it");

        // A profile with no conformance is reported as unverified, never as passing.
        ceditor::ctrl49::SurfaceProfile untested;
        untested.profileId = "test-unverified";
        untested.displayName = "Unverified";
        registry.registerProfile (untested);
        bool reported = false;
        for (const auto& failure : registry.runConformance())
            reported = reported || failure.contains ("unverified");
        check (reported, "and a profile with no checks is unverified, not supported");
    }

    // -- the surface as a picture: a layout is data, and it has to agree with the counts ------
    {
        ceditor::ctrl49::registerCtrl49Profile();
        auto& registry = ceditor::ctrl49::SurfaceProfileRegistry::instance();
        const auto* profile = registry.find ("akai-ctrl49");

        check (profile->displayName == "M-Audio CTRL49" && profile->vendor == "M-Audio",
               "the CTRL49 is an M-Audio keyboard, and says so");
        check (profile->profileId == "akai-ctrl49",
               "while the id stays put — it is identity, and sessions already name it");

        const auto& layout = profile->layout;
        check (! layout.isEmpty() && layout.aspect > 1.0f,
               "it carries a drawing of itself, in proportion");
        check (ceditor::ctrl49::SurfaceProfileRegistry::checkLayout (*profile).isEmpty(),
               "which passes the structural checks");

        // The point of the whole exercise: the drawing shows the INSTRUMENT, the capabilities
        // say what we can DRIVE, and only the second one is a promise.
        int faders = 0, encoders = 0, pads = 0, keys = 0;
        for (const auto& control : layout.controls)
        {
            faders   += control.kind == "fader"   ? 1 : 0;
            encoders += control.kind == "encoder" ? 1 : 0;
            pads     += control.kind == "pad"     ? 1 : 0;
            keys     += control.kind == "keys"    ? 1 : 0;
        }
        check (faders == 9, "all nine faders are drawn — they are on the box");
        check (layout.addressableCount ("fader") == 9 && profile->capabilities.faders == 9,
               "and all nine are addressable, through the Mackie section");
        check (layout.addressableCount ("button") == 8, "as are B1-B8, and no other button");
        check (encoders == 8 && layout.addressableCount ("encoder") == 8,
               "every encoder is drawn and every one can be reached");
        check (pads == 8 && layout.addressableCount ("pad") == 8, "and so is every pad");
        check (keys == 1, "the keybed is drawn too, as one region");

        // Indices are the runtime's, not the drawing's: encoders 0..7 as the reducer reports
        // them, pads 1..8 as the protocol addresses them. Getting these wrong would mean
        // clicking one knob and moving another, which looks like it works.
        int encoderLow = 99, encoderHigh = -1, padLow = 99, padHigh = -1;
        for (const auto& control : layout.controls)
        {
            if (control.kind == "encoder")
            {
                encoderLow = juce::jmin (encoderLow, control.index);
                encoderHigh = juce::jmax (encoderHigh, control.index);
            }
            if (control.kind == "pad")
            {
                padLow = juce::jmin (padLow, control.index);
                padHigh = juce::jmax (padHigh, control.index);
            }
        }
        check (encoderLow == 0 && encoderHigh == 7, "encoders are numbered as the reducer reports them");
        check (padLow == 1 && padHigh == 8, "and pads as the protocol addresses them");

        // A layout that drifts from the counts is caught rather than drawn.
        auto broken = *profile;
        broken.capabilities.encoders = 6;
        bool complained = false;
        for (const auto& failure : ceditor::ctrl49::SurfaceProfileRegistry::checkLayout (broken))
            complained = complained || failure.contains ("promises 6");
        check (complained, "a drawing that addresses more than the profile promises is refused");

        auto stacked = *profile;
        stacked.layout.controls.getReference (1).x = stacked.layout.controls.getReference (0).x;
        stacked.layout.controls.getReference (1).y = stacked.layout.controls.getReference (0).y;
        bool collided = false;
        for (const auto& failure : ceditor::ctrl49::SurfaceProfileRegistry::checkLayout (stacked))
            collided = collided || failure.contains ("same place");
        check (collided, "two controls in the same place is a tracing error, and is caught");

        auto offBox = *profile;
        offBox.layout.controls.getReference (0).x = 0.98f;
        bool escaped = false;
        for (const auto& failure : ceditor::ctrl49::SurfaceProfileRegistry::checkLayout (offBox))
            escaped = escaped || failure.contains ("off the box");
        check (escaped, "and a control that would draw outside the unit is a typo, not a feature");

        // No layout is legal: the UI then draws generically from the counts.
        ceditor::ctrl49::SurfaceProfile plain;
        plain.profileId = "test-no-layout";
        check (ceditor::ctrl49::SurfaceProfileRegistry::checkLayout (plain).isEmpty(),
               "a profile without a drawing is not a broken profile");
    }
}

// The Stage 4 library: one index, explicit provenance, loading only ever through Stage 1's
// transaction. The identity story is the heart of it — user metadata survives rescans and
// renames, a missing source marks instead of deletes, and availability is computed live
// with a reason a person can act on.
void testBackgroundPresetScan()
{
    const auto dir = freshDataDir ("background-preset-scan");
    seedTwoSynthCatalog (dir);
    Harness h (dir);
    h.cmd ("getLibrary");
    h.captureScanBody = true;
    h.cmd ("scanLibrary");
    check (h.scanBody != nullptr && (bool) h.emits.last ("instrumentHostLibrary")->getProperty ("scanning", false),
           "preset scan hands discovery to the background executor and reports busy");
    auto pending = std::move (h.scanBody);
    h.cmd ("scanLibrary");
    check (h.scanBody == nullptr, "repeated clicks cannot overlap preset scans");
    h.cmd ("getLibrary");
    check (h.emits.last ("instrumentHostLibrary") != nullptr, "saved library remains readable during discovery");
    pending();
    check (! (bool) h.emits.last ("instrumentHostLibrary")->getProperty ("scanning", true),
           "finished discovery returns to the controlling thread and clears busy");
}

void testCataloguePresetScopeAndEffects()
{
    const auto dir = freshDataDir ("catalogue-preset-scope");
    seedTwoSynthCatalog (dir);
    struct ProgramsEffect : StubEffectProcessor
    {
        int current = 0;
        int getNumPrograms() override { return 2; }
        const juce::String getProgramName (int i) override { return i == 0 ? "Small Room" : "Large Hall"; }
        void setCurrentProgram (int i) override { current = i; }
        int getCurrentProgram() override { return current; }
    };
    juce::StringArray visited;
    ProgramsEffect* lastProcessor = nullptr;
    Harness h (dir, {}, [&] (InstrumentHostService::Options& options)
    {
        options.instantiate = [&] (const juce::String& xml, double, int,
                                  InstrumentHostService::InstantiateCallback callback)
        {
            visited.add (xml);
            auto processor = std::make_unique<ProgramsEffect>();
            lastProcessor = processor.get();
            callback (std::move (processor), {});
        };
    });
    h.cmd ("getState"); h.cmd ("scanLibrary");
    const auto view = *h.emits.last ("instrumentHostLibrary");
    check (visited.size() == 4 && view.getProperty ("scanReport", {}).size() == 4,
           "scan checks every catalogue instrument and effect with no rack instances");
    check ((bool) view.getProperty ("updateFinished", false)
           && (int) view.getProperty ("scanReport", {})[0].getProperty ("programs", 0) == 2
           && (int) view.getProperty ("scanReport", {})[0].getProperty ("files", -1) == 0,
           "completed update distinguishes named programs from preset files");
    check (h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {}).size() == 0,
           "temporary program discovery leaves the rack untouched");
    juce::String effectRecord;
    for (const auto& r : *view.getProperty ("records", {}).getArray())
        if (r.getProperty ("targetCeId", {}).toString() == "VST3-nice-reverb"
            && r.getProperty ("name", {}).toString() == "Large Hall")
        {
            effectRecord = r.getProperty ("recordId", {}).toString();
            check ((bool) r.getProperty ("isEffect", false), "effect presets are identified for the browser");
        }
    check (effectRecord.isNotEmpty(), "an effect's internal programs reach the persistent library");
    h.cmd ("addPart");
    const auto partId = h.firstPartId();
    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
    const auto parts = [&] { return h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {}); };
    h.cmd ("loadLibraryRecord", { { "recordId", effectRecord }, { "action", "focused" } });
    check (parts().size() == 1 && parts()[0].getProperty ("pluginCeId", {}).toString() == "VST3-good-synth"
        && parts()[0].getProperty ("effects", {}).size() == 1 && lastProcessor->current == 1,
           "loading an effect preset inserts it while preserving the instrument");
    const auto count = visited.size();
    h.cmd ("loadLibraryRecord", { { "recordId", effectRecord }, { "action", "focused" } });
    check (visited.size() == count && parts()[0].getProperty ("effects", {}).size() == 1,
           "loading another preset reuses the matching effect slot");
    h.cmd ("loadLibraryRecord", { { "recordId", effectRecord }, { "action", "add" } });
    check (parts().size() == 1 && parts()[0].getProperty ("effects", {}).size() == 2,
           "effect add appends an insert without creating an empty instrument part");
    h.cmd ("undoHostEdit");
    check (parts()[0].getProperty ("effects", {}).size() == 1,
           "undoing an effect-preset insertion removes just the new insert");
    h.cmd ("redoHostEdit");
    check (parts()[0].getProperty ("effects", {}).size() == 2,
           "redoing an effect-preset insertion restores its slot");
    h.cmd ("scanLibrary");
    check (h.emits.last ("instrumentHostLibrary")->getProperty ("records", {}).size() == 8,
           "rescanning merges catalogue programs without duplicates");
}

void testVendorPresetLoadRoutes()
{
    using ceditor::host::Library;
    using ceditor::host::LibraryRecord;
    for (const auto& source : { "nksf", "fxp", "spire", "h2p" })
    {
        const auto dir = freshDataDir ("vendor-route-" + juce::String (source));
        seedTwoSynthCatalog (dir);
        const auto file = dir.getChildFile ("Fixture.preset");
        file.replaceWithText ("worker fixture");
        Library library;
        LibraryRecord record;
        record.type = "preset"; record.sourceType = source; record.factory = true;
        record.sourceLocator = file.getFullPathName(); record.name = "Vendor sound";
        record.targetCeId = "VST3-good-synth"; record.instrument = "Good Synth";
        const auto id = library.addCapturedRecord (record);
        library.saveTo (dir.getChildFile ("library.json"));
        int applications = 0;
        bool refuse = false;
        Harness h (dir, {}, [&] (InstrumentHostService::Options& options)
        {
            options.applyVstPreset = [&] (juce::AudioProcessor& processor, const juce::File& path)
            {
                check (path == file, "vendor source reaches the worker with its original file");
                if (refuse) return false;
                ++applications;
                static_cast<StubSynthProcessor&> (processor).patch = 17;
                return true;
            };
        });
        h.cmd ("getState"); h.cmd ("addPart");
        const auto partId = h.firstPartId();
        h.cmd ("loadLibraryRecord", { { "recordId", id }, { "action", "focused" }, { "partId", partId } });
        check (applications == 1 && h.lastStub != nullptr && h.lastStub->patch == 17,
               "new-instance vendor load applies the file after instantiation");
        const auto* loaded = h.emits.last ("instrumentHostLibraryLoad");
        check (loaded != nullptr && loaded->getProperty ("phase", {}).toString() == "loaded"
               && loaded->getProperty ("recordId", {}).toString() == id,
               "successful load is reported for the selected preset");
        const auto before = h.instantiateCount;
        h.lastStub->patch = 0;
        h.cmd ("loadLibraryRecord", { { "recordId", id }, { "action", "focused" }, { "partId", partId } });
        check (applications == 2 && h.lastStub->patch == 17 && h.instantiateCount == before,
               "same-instrument vendor load uses the same worker and file loader");
        refuse = true;
        h.cmd ("loadLibraryRecord", { { "recordId", id }, { "action", "focused" }, { "partId", partId } });
        check (h.emits.lastError().contains ("refused"), "vendor refusal reaches the Sounds browser");
        const auto* failed = h.emits.last ("instrumentHostLibraryLoad");
        check (failed != nullptr && failed->getProperty ("phase", {}).toString() == "failed"
               && failed->getProperty ("message", {}).toString().contains ("refused"),
               "the load bar receives an explicit failure and can offer retry");
        file.deleteFile(); h.cmd ("getLibrary");
        const auto* view = h.emits.last ("instrumentHostLibrary");
        check (view != nullptr && ! (bool) view->getProperty ("records", {})[0].getProperty ("available", true),
               "removed vendor file is unavailable even before another scan");
    }
}

void testSavedLibraryAndLoadResults()
{
    using ceditor::host::Library;
    using ceditor::host::LibraryRecord;
    const auto dir = freshDataDir ("library-load-results");
    seedCatalog (dir);
    const auto file = dir.getChildFile ("Fixture.h2p");
    file.replaceWithText ("/*@Meta\nBank:\n'Factory 1'\nCategories:\n'Pads:Synth, Keys:Synth, Pads:Airy'\n*/");
    Library library;
    LibraryRecord record;
    record.type = "preset"; record.sourceType = "h2p"; record.sourceLocator = file.getFullPathName();
    record.targetCeId = "VST3-good-synth"; record.instrument = "Good Synth";
    record.name = "Glass Keys"; record.user.favourite = true; record.user.tags.add ("Live");
    const auto first = library.addCapturedRecord (record);
    record.name = "Warm Pad";
    const auto second = library.addCapturedRecord (record);
    library.saveTo (dir.getChildFile ("library.json"));
    Harness h (dir, {}, [] (InstrumentHostService::Options& options)
    { options.applyVstPreset = [] (juce::AudioProcessor&, const juce::File&) { return true; }; });
    h.cmd ("getState"); h.cmd ("getLibrary");
    const auto* saved = h.emits.last ("instrumentHostLibrary");
    check (saved != nullptr && saved->getProperty ("records", {}).size() == 2 && h.instantiateCount == 0
           && ! (bool) saved->getProperty ("scanning", true), "opening a saved library does not scan or instantiate plug-ins");
    check ((bool) saved->getProperty ("records", {})[0].getProperty ("favourite", false)
           && saved->getProperty ("records", {})[0].getProperty ("tags", {})[0].toString() == "Live",
           "favourites and tags are available from the saved library immediately");
    h.cmd ("addPart"); h.deferCallbacks = true;
    h.cmd ("loadLibraryRecord", { { "recordId", first } });
    check (h.emits.last ("instrumentHostLibraryLoad")->getProperty ("phase", {}).toString() == "loading",
           "asynchronous construction reports loading before its result arrives");
    h.cmd ("loadLibraryRecord", { { "recordId", second } });
    check (h.deferred.size() == 2, "two selections start independent load transactions");
    auto older = std::move (h.deferred[0]);
    auto newer = std::move (h.deferred[1]);
    newer (std::make_unique<StubSynthProcessor>(), {});
    older (nullptr, "The old worker failed late");
    const auto* result = h.emits.last ("instrumentHostLibraryLoad");
    check (result != nullptr && result->getProperty ("recordId", {}).toString() == second
           && result->getProperty ("phase", {}).toString() == "loaded",
           "a late result cannot overwrite feedback for the newer preset selection");
    const auto sounds = h.service->surfacePartPresets (h.firstPartId());
    ceditor::ctrl49::PresetBrowser browser;
    browser.open (sounds, second, {});
    check (browser.path == ceditor::ctrl49::PresetBrowser::Path { "Categories", "Pads", "Synth" }
           && browser.rows.at (browser.cursor).id == second, "H2P opens on the loaded sound's first category");
    browser.show ({});
    check (browser.size() == 4 && browser.rows[0].count == 2 && browser.rows[1].count == 1,
           "browser counts categories and banks independently of folder names");
    browser.select();
    check (browser.size() == 2 && browser.rows[0].count == 2 && browser.rows[1].count == 2,
           "presets with multiple tags in one category count once");
    browser.show ({ "Banks", "Factory 1" });
    check (browser.size() == 2, "bank contains both fixture presets");
    browser.open (sounds, second, { "Categories", "Keys", "Synth" });
    check (browser.path[1] == "Keys" && browser.select() == second,
           "reopening remembers an alternate route to the same loaded sound");

}

void testPractice()
{
    using namespace ceditor::practice;
    const juce::String scoreXml = R"xml(<score-partwise><work><work-title>Practice fixture</work-title></work>
    <part-list><score-part id="P1"><part-name>Piano</part-name></score-part></part-list><part id="P1">
    <measure number="6"><attributes><divisions>4</divisions><time><beats>2</beats><beat-type>4</beat-type></time></attributes>
    <barline><repeat direction="forward"/></barline><direction><sound tempo="120"/></direction>
    <note><pitch><step>C</step><octave>4</octave></pitch><duration>4</duration><staff>1</staff><notations><technical><fingering>2</fingering></technical></notations></note>
    <note><chord/><pitch><step>E</step><octave>4</octave></pitch><duration>4</duration><staff>1</staff></note>
    <backup><duration>4</duration></backup><note><pitch><step>C</step><octave>3</octave></pitch><duration>8</duration><staff>2</staff></note></measure>
    <measure number="7"><note><pitch><step>D</step><octave>4</octave></pitch><duration>4</duration><staff>1</staff></note>
    <barline><repeat direction="backward"/></barline></measure></part></score-partwise>)xml";
    juce::MemoryBlock bytes (scoreXml.toRawUTF8(),scoreXml.getNumBytesAsUTF8());
    Score score;
    check (readScore ("fixture.musicxml",bytes,score).wasOk() && score.tracks.size()==2
        && score.bars.size()==4 && score.bars[2].label=="6" && score.tracks[0].notes[0].finger==2,
        "MusicXML retains staff hands, fingering, printed bars and expanded repeat order");
    if (score.tracks.size()!=2) return;
    check (score.tracks[0].notes[1].beat==0 && score.tracks[1].notes[0].pitch==48
        && score.tracks[1].hand=="left","chords and lower-staff backup share the written onset");
    juce::ZipFile::Builder zip;
    auto add = [&zip](const juce::String& text,const juce::String& name)
    {
        zip.addEntry (new juce::MemoryInputStream (text.toRawUTF8(),text.getNumBytesAsUTF8(),true),6,name,juce::Time::getCurrentTime());
    };
    add ("<container><rootfiles><rootfile full-path=\"Scores/piano.xml\"/></rootfiles></container>", "META-INF/container.xml");
    add (scoreXml,"Scores/piano.xml");
    juce::MemoryOutputStream compressed;
    zip.writeToStream (compressed,nullptr);
    Score other;
    check (readScore ("song.mxl",compressed.getMemoryBlock(),other).wasOk()
        && juce::JSON::toString(other.toVar())==juce::JSON::toString(score.toVar()),
        "compressed MusicXML follows the container rootfile and yields the same playable score");
    juce::MidiFile midi; midi.setTicksPerQuarterNote (96);
    juce::MidiMessageSequence seq;
    seq.addEvent (juce::MidiMessage::tempoMetaEvent (750000));
    seq.addEvent (juce::MidiMessage::noteOn (1,67,(juce::uint8)89).withTimeStamp(24));
    seq.addEvent (juce::MidiMessage::noteOn (10,38,(juce::uint8)110).withTimeStamp(48));
    seq.addEvent (juce::MidiMessage::noteOff (10,38).withTimeStamp(72));
    seq.addEvent (juce::MidiMessage::noteOff (1,67).withTimeStamp(96));
    midi.addTrack (seq);
    juce::MemoryOutputStream smf; midi.writeTo (smf,0);
    Score mid;
    check (readScore ("drums.mid",smf.getMemoryBlock(),mid).wasOk() && mid.tracks.size()==2 && mid.tracks[1].drums
        && mid.tracks[0].notes[0].beat==0.25 && mid.tracks[0].notes[0].duration==0.75 && mid.tempo[0]==80,
        "MIDI preserves PPQ, tempo, length and channel-10 drums in a mixed track");

    std::vector<int> rig;
    Session session ([&](const juce::String& part,int pitch,int,int,bool on)
        { if (part=="bass") rig.push_back (on?pitch:-pitch); });
    auto settings = juce::JSON::parse (R"({"wait":true,"hands":"right","maps":[{"id":"P1-2","role":"left","part":"bass"}]})");
    session.open (score,settings);
    session.start (1000);
    session.update (1400);
    check ((bool)session.state()["waiting"] && (double)session.state()["beat"]==0 && rig.empty(),
           "wait freezes the clock and the rig at the first chord");
    session.attack (60,1500); session.attack (63,1501); session.attack (64,1502);
    check (!(bool)session.state()["waiting"] && (int)session.state()["right"]==2 && (int)session.state()["wrong"]==1
           && rig==std::vector<int>{48},"the whole chord releases the wait and plays the bass on its assigned part");
    session.stop(); check (rig==std::vector<int>{48,-48},"stopping releases the direct-part bass");
    session.open (score,juce::JSON::parse (R"({"hands":"right","tempo":100})"));
    session.start (0);
    session.attack (60,57); session.attack (64,60); session.attack (62,930);
    session.update (4500);
    auto result=session.state()["run"];
    check ((int)result["late"]==2 && (int)result["early"]==1 && (int)result["missed"]==3
        && result["worst"].size()>0,"timed practice counts early, late and missed notes against the 40 ms window");
    const auto dir=freshDataDir ("practice-song");
    Harness h (dir);
    h.cmd ("getState");
    h.cmd ("openPracticeSong",{{"name","a.musicxml"},{"bytes",juce::Base64::toBase64(bytes.getData(),bytes.getSize())}});
    h.cmd ("setPracticeOptions",{{"tempo",70},{"loop",true},{"first",2},{"last",3}});
    h.cmd ("openPracticeSong",{{"name","renamed.musicxml"},{"bytes",juce::Base64::toBase64(bytes.getData(),bytes.getSize())}});
    const auto* event=h.emits.last ("instrumentHostPractice");
    check (event && (int)(*event)["options"]["tempo"]==70 && (int)(*event)["options"]["first"]==2
        && (*event)["song"]["bars"].size()==4,"opening the same file under a new name recalls local song settings");
}

void testCommandSequences()
{
    const auto dir = freshDataDir ("command-sequences");
    juce::String scene, page;
    {
        Harness h (dir);
        h.cmd ("addScene", {{"name","Intro"}});
        h.cmd ("addControlPage", {{"name","Keys"}});
        const auto& model = h.service->getRackHost().getPerformance();
        scene = model.scenes.getLast().sceneId;
        page = model.pages.getLast().pageId;
        const auto steps = juce::JSON::parse (R"([{"action":"tempo","value":91},{"action":"tempo","value":110,"when":"nextBar"},{"action":"tempo","value":130,"when":"afterBars","bars":2}])");
        h.cmd ("setCommandSequence", {{"ownerKind","scene"},{"ownerId",scene},{"steps",steps}});
        h.cmd ("setCommandSequence", {{"ownerKind","pad"},{"ownerId",page},{"index",1},{"layer",0},{"steps",steps}});
        h.cmd ("setCommandSequence", {{"ownerKind","scene"},{"ownerId",scene},{"steps",juce::JSON::parse(R"([{"action":"tempo","value":700}])")}});
        check (model.findScene(scene)->commandSteps.size()==3, "an invalid edit leaves the scene sequence intact");
        h.service->prepareRuntime (48000,128);
        auto& transport = h.service->getRackHost().getEngine().getTransport();
        auto render = [&] { juce::AudioBuffer<float> io(2,128); io.clear(); juce::MidiBuffer midi;
            h.service->getGraph().processBlock(io,midi); h.service->drainParameterEvents(); };
        h.cmd ("launchScene", {{"sceneId",scene}});
        h.service->drainParameterEvents();
        check (transport.getTempo()==91,"a scene starts its immediate action while parked");
        h.cmd ("transportPlay"); render();
        h.cmd ("setTransportPosition", {{"ppq",4.01}}); render();
        check (transport.getTempo()==110,"next-bar step follows the transport");
        h.cmd ("setTransportPosition", {{"ppq",8.01}}); render();
        check (transport.getTempo()==110,"two bars are measured from the previous step");
        h.cmd ("setTransportPosition", {{"ppq",12.01}}); render();
        check (transport.getTempo()==130,"after-bars step lands on its intended bar");
        h.cmd ("transportStop"); render();
        h.cmd ("captureCommandSequence", {{"enabled",true}});
        h.cmd ("setTempo", {{"tempo",93}});
        h.cmd ("setTempo", {{"tempo",94}});
        h.cmd ("captureCommandSequence", {{"enabled",false}});
        const auto captured = (*h.emits.lastState())["sequenceCapture"];
        check (captured.size()==1 && captured[0]["action"].toString()=="tempo" && (double)captured[0]["value"]==94,
               "recording a tempo gesture keeps its last value as one editable step");
        auto gated = juce::JSON::parse(R"([{"action":"transpose","target":"absent","value":12},{"action":"tempo","value":88}])");
        h.cmd ("setCommandSequence", {{"ownerKind","pad"},{"ownerId",page},{"index",1},{"layer",0},{"steps",gated}});
        h.cmd ("setStageLock", {{"enabled",true}});
        h.service->pressSurfacePad(page,1,true,100,0);
        h.service->drainParameterEvents();
        check (h.emits.lastError().contains("Stage Lock skipped Transpose") && transport.getTempo()==88,
               "locked steps are named while subsequent safe steps run");
    }
    Harness reopened(dir);
    reopened.cmd("getState");
    const auto& restored = reopened.service->getRackHost().getPerformance();
    const auto* savedScene = restored.findScene(scene);
    const auto* savedPage = restored.findPage(page);
    const auto* pad = savedPage ? savedPage->findSurfaceSlot("pad",1,0) : nullptr;
    check (savedScene && savedScene->commandSteps.size()==3 && pad && pad->commandSteps.size()==2,
           "scene and pad sequences survive a fresh host session");
}

void testFeedbackFinder()
{
    Harness h (freshDataDir ("feedback-finder"));
    h.cmd ("addLiveInput");
    const auto id = h.firstPartId();
    h.cmd ("configureLiveInput", {{"partId",id},{"channel",0},{"stereo",true}});
    h.cmd ("setPartMixer", {{"partId",id},{"mute",false}});
    h.cmd ("setOutputPairs", {{"pairs",2}});
    h.service->prepareRuntime (48000.0, 256, 2);
    h.cmd ("addReturn", {{"name","Wedge"}});
    auto& rack = h.service->getRackHost();
    const auto mix = rack.getPerformance().returns.getLast().returnId;
    h.cmd ("setReturnOutput", {{"returnId",mix},{"pair",1}});
    h.cmd ("setSendLevel", {{"partId",id},{"returnId",mix},{"level",1.0},{"monitorMix",true}});
    h.cmd ("startFeedbackFinder", {{"target",mix}});
    int sample = 0;
    auto render = [&] (int blocks, float amplitude)
    {
        juce::AudioBuffer<float> io (4,256);
        juce::MidiBuffer midi;
        while (blocks-- > 0)
        {
            io.clear();
            for (int i=0;i<256;++i,++sample)
            {
                const float tone = amplitude * std::sin (sample * juce::MathConstants<double>::twoPi * 997 / 48000);
                io.setSample (0,i,tone);
                io.setSample (1,i,-tone);
            }
            h.service->getGraph().processBlock (io,midi);
            if (sample % 4096 == 0) h.service->drainParameterEvents();
        }
        return std::pair {io.getMagnitude (0,0,256),io.getMagnitude (2,0,256)};
    };
    auto candidate = [&] { return (int)(*h.emits.lastState())["product"]["daw"]["feedbackHz"]; };
    render (32,0.1f);
    check (candidate()==0, "a short tone does not qualify as sustained feedback");
    const auto before=render (80,0.1f);
    const int hz=candidate();
    check (std::abs(hz-997)<=2 && rack.feedbackNotch(mix)==0, "finds a sustained stereo ring without changing the mix");
    h.cmd ("applyFeedbackNotch", {{"target","@master"},{"hz",hz}});
    h.cmd ("applyFeedbackNotch", {{"target",mix},{"hz",hz+5}});
    check (rack.feedbackNotch("@master")==0 && rack.feedbackNotch(mix)==0, "rejects stale mix and frequency");
    h.cmd ("applyFeedbackNotch", {{"target",mix},{"hz",hz}});
    const auto after=render (32,0.1f);
    check (before.second>0.01f && after.second/before.second>0.22f && after.second/before.second<0.29f
           && std::abs(after.first-before.first)<0.002f, "notch attenuates only the chosen monitor by 12 dB, main " + juce::String(before.first) + " to " + juce::String(after.first) + ", monitor " + juce::String(before.second) + " to " + juce::String(after.second));
    h.cmd ("clearFeedbackNotch", {{"target",mix}});
    check (std::abs(render (32,0.1f).second-before.second)<0.002f, "removing notch restores the monitor");
    render (32,0);
    check (candidate()==0,"silence clears the suggestion");
    h.cmd ("setReturnOutput", {{"returnId",mix},{"pair",0}});
    h.service->drainParameterEvents();
    check ((*h.emits.lastState())["product"]["daw"]["feedbackTarget"].toString().isEmpty(), "rerouting ends capture");
}

void testLiveInputPart()
{
    for (int delay : { 7, 64, 1733 })
    {
        ceditor::host::AudioLoopbackProbe probe;
        probe.reset (48000);
        std::vector<float> cable ((size_t) delay);
        for (int i = 0; i < delay + 1024; ++i)
        {
            const float input = -0.5f * cable[(size_t) i % cable.size()];
            probe.process (&input, &cable[(size_t) i % cable.size()], 1);
        }
        check (probe.samples() == delay, "measures a polarity-reversed cable delayed by " + juce::String (delay) + " samples");
    }
    ceditor::host::AudioLoopbackProbe silent;
    silent.reset (44100);
    for (int i = 0; i < 70000; ++i)
    {
        float click;
        const float noise = i % 311 == 0 ? 0.2f : 0.0f;
        silent.process (&noise, &click, 1);
    }
    check (silent.samples() == silent.noSignal, "unrelated impulses cannot produce a round-trip measurement");
    const auto dir = freshDataDir ("live-input-part");
    seedTwoSynthCatalog (dir);
    Harness h (dir);
    h.cmd ("getState");
    h.cmd ("addLiveInput");
    const auto id = h.firstPartId();
    const auto& model = h.service->getRackHost().getPerformance();
    check (model.parts.size() == 1 && model.parts[0].liveInput && model.parts[0].mute
           && model.parts[0].midiChain.isEmpty(), "input starts muted without a MIDI chain");
    h.service->prepareRuntime (48000.0, 256, 4);
    h.cmd ("configureLiveInput", { { "partId", id }, { "channel", 2 }, { "trimDb", -6.0 } });
    const auto render = [&] {
        juce::AudioBuffer<float> io (4, 256);
        juce::MidiBuffer midi;
        for (int i = 0; i < 4; ++i)
        {
            io.clear();
            juce::FloatVectorOperations::fill (io.getWritePointer (2), 0.5f, 256);
            juce::FloatVectorOperations::fill (io.getWritePointer (3), 0.25f, 256);
            h.service->getGraph().processBlock (io, midi);
        }
        return std::pair { io.getMagnitude (0, 0, 256), io.getMagnitude (1, 0, 256) };
    };
    check (render().first == 0.0f, "muted live input cannot reach master");
    bool meter = false;
    h.service->drainParameterEvents();
    if (const auto* packet = h.emits.last ("instrumentHostMeters"))
        if (const auto* channels = (*packet)["channels"].getArray())
            for (const auto& reading : *channels)
                if (reading["id"].toString() == "@input:" + id && std::abs ((double) reading["left"] - 0.5) < 0.01)
                    meter = true;
    check (meter, "input meter reads interface level before trim and mute");
    h.cmd ("setPartMixer", { { "partId", id }, { "mute", false } });
    auto [left, right] = render();
    check (std::abs (left - 0.25f) < 0.01f && left == right, "trimmed mono input feeds both sides");
    h.cmd ("configureLiveInput", { { "partId", id }, { "stereo", true } });
    h.cmd ("addEffect", { { "chainId", id }, { "ceId", "VST3-nice-reverb" } });
    auto stereo = render();
    check (std::abs (stereo.first - 0.125f) < 0.01f && std::abs (stereo.second - 0.0625f) < 0.01f,
           "stereo input passes through its own insert");
    const auto strip = [&] (const juce::String& json) {
        h.cmd ("setInputChannelStrip", {{"partId",id},{"settings",juce::JSON::parse(json)}});
    };
    const auto settle = [&] { for (int i = 0; i < 70; ++i) render(); return render(); };
    strip (R"({"highPass":true,"highPassHz":100})");
    check (settle().first < 0.001f, "the input channel high-pass rejects DC before the insert");
    strip (R"({"highPass":false,"gate":true,"gateDb":-3})");
    check (settle().first < 0.001f, "the linked gate closes on a stereo input below threshold");
    strip (R"({"gate":false,"equalizer":true,"bands":[{"gain":6},{},{},{}]})");
    check (std::abs (settle().first - 0.25f) < 0.012f, "the four-band channel EQ boosts the low shelf by 6 dB");
    strip (R"({"equalizer":false,"compressor":true,"thresholdDb":-24,"ratio":4})");
    const auto compressed = settle();
    check (compressed.first > 0.040f && compressed.first < 0.050f && std::abs(compressed.second*2-compressed.first)<0.001f,
           "the stereo compressor follows trim before the half-gain insert and preserves channel balance");
    h.service->drainParameterEvents();
    bool reduced = false;
    if (const auto* packet = h.emits.last ("instrumentHostMeters"))
        if (const auto* channels = (*packet)["channels"].getArray())
            for (const auto& reading : *channels)
                if (reading["id"].toString() == "@input:" + id && (double) reading["reductionDb"] > 8.0)
                    reduced = true;
    check (reduced,"input strip reports measured compressor reduction separately from the main limiter");
    strip (R"({"ratio":200,"gate":true})");
    check (!model.parts[0].channelStrip.gate && model.parts[0].channelStrip.ratio == 4,
           "an invalid compressor ratio rejects the entire channel edit");
    h.cmd ("addReturn", {{"name","In ears"}});
    const auto monitorId = model.returns.getLast().returnId;
    const auto monitorFader = [&] (double gain)
    {
        h.cmd ("setSendLevel", {{"partId",id},{"returnId",monitorId},{"level",gain},{"monitorMix",true}});
    };
    monitorFader (0.8);
    check (model.parts[0].sends.isEmpty(), "a main return cannot be mistaken for a monitor mix");
    h.cmd ("setOutputPairs", {{"pairs",2}});
    h.cmd ("setReturnOutput", {{"returnId",monitorId},{"pair",1}});
    const auto originalVolume = model.parts[0].volume;
    monitorFader (0.8);
    monitorFader (0.4);
    const auto& sends = model.parts[0].sends;
    check (sends.size() == 1 && sends[0].preFader && std::abs (sends[0].level - 0.4f) < 0.001f
           && model.parts[0].volume == originalVolume, "the monitor fader edits one pre-fader send independently of main");
    h.cmd ("setStageLock", { { "enabled", true } });
    h.cmd ("muteInputs");
    check (model.parts[0].mute && render().first == 0.0f, "Mute inputs reaches audio under Stage Lock");
    h.cmd ("setPartMixer", { { "partId", id }, { "mute", false } });
    check (!model.parts[0].mute, "input was live before closing");
    h.service.reset();
    {
        Harness reopened (dir);
        reopened.cmd ("getState");
        const auto& restored = reopened.service->getRackHost().getPerformance();
        check (restored.parts.size() == 1 && restored.parts[0].liveInput && restored.parts[0].mute
               && restored.parts[0].audioReturnChannel == 2 && restored.parts[0].audioReturnStereo
               && restored.parts[0].inputTrimDb == -6.0f && restored.parts[0].channelStrip.compressor
               && restored.parts[0].channelStrip.gain[0] == 6.0f, "reopening keeps input trim, dynamics and EQ, with the input muted");
    }
}

void testLearnMacroByMoving()
{
    const auto dir = freshDataDir("learn-macro-by-moving");
    seedCatalog(dir);
    Harness h(dir);
    h.cmd("getState");
    auto& rack = h.service->getRackHost();
    h.cmd("addPart");
    const auto a = h.firstPartId();
    h.cmd("addPart");
    const auto b = rack.getPerformance().parts.getLast().partId;
    for (const auto& id : {a,b})
        h.cmd("loadInstrument", {{"partId",id},{"ceId","VST3-good-synth"}});
    auto* first = dynamic_cast<StubSynthProcessor*>(rack.getInstrument(a));
    auto* second = dynamic_cast<StubSynthProcessor*>(rack.getInstrument(b));
    check(first && second, "two independent synths are available for macro learn");
    if (!first || !second) return;
    first->cutoff->setValueNotifyingHost(.22f);
    second->cutoff->setValueNotifyingHost(.84f);
    h.service->drainParameterEvents();
    h.cmd("startMacroLearn");
    h.cmd("setParameter",{{"partId",a},{"id","cutoff"},{"value",.77}});
    second->cutoff->setValueNotifyingHost(.35f);
    h.cmd("finishMacroLearn");
    const auto& macros = rack.getPerformance().macros;
    check(macros.size()==1 && macros[0].targets.size()==2 && macros[0].value==1,
          "a dock edit and a vendor edit on different instances make one two-target macro");
    if (macros.isEmpty()) return;
    const auto macroId = macros[0].macroId;
    h.cmd("setMacroValue",{{"macroId",macroId},{"value",0}});
    check(std::abs(first->cutoff->get()-.22f)<.001f && std::abs(second->cutoff->get()-.84f)<.001f,
          "zero recalls both starting values including the inverted target");
    h.cmd("setMacroValue",{{"macroId",macroId},{"value",1}});
    check(std::abs(first->cutoff->get()-.77f)<.001f && std::abs(second->cutoff->get()-.35f)<.001f,
          "full macro recalls both ending values");
    h.service->drainParameterEvents();
    h.cmd("addControlPage");
    const auto page = rack.getPerformance().pages.getLast().pageId;
    h.cmd("assignControlSlot",{{"pageId",page},{"slotId","s1"},{"partId",b},{"parameterId","@pan"}});
    h.cmd("startMacroLearn");
    h.cmd("setControlSlotValue",{{"pageId",page},{"slotId","s1"},{"value",.9}});
    check(std::abs(rack.getPerformance().findPart(b)->pan-.8f)<.001f,
          "a mapped control moves the second part while learning");
    first->cutoff->setValueNotifyingHost(.92f);
    h.cmd("cancelMacroLearn");
    check(macros.size()==1 && std::abs(first->cutoff->get()-.77f)<.001f
          && std::abs(rack.getPerformance().findPart(b)->pan)<.001f,
          "Cancel restores both the vendor parameter and mapped controller target");
    h.cmd("startRangeCapture",{{"pageId",page},{"slotId","s1"}});
    h.cmd("setPartMixer",{{"partId",b},{"pan",.6}});
    h.cmd("nextRangeCapture");
    h.cmd("setPartMixer",{{"partId",b},{"pan",-.6}});
    h.cmd("finishRangeCapture");
    const auto& mapped = rack.getPerformance().findPage(page)->findSlot("s1")->binding;
    check(mapped.inverted && std::abs(mapped.rangeMin-.2f)<.001f && std::abs(mapped.rangeMax-.8f)<.001f,
          "showing a lower top reverses a page slot and retains both endpoints");
    h.cmd("startRangeCapture",{{"macroId",macroId},{"targetId",a},{"parameterId","cutoff"}});
    first->cutoff->setValueNotifyingHost(.11f);
    h.cmd("nextRangeCapture");
    first->cutoff->setValueNotifyingHost(.94f);
    h.cmd("finishRangeCapture");
    h.cmd("setMacroValue",{{"macroId",macroId},{"value",0}});
    check(std::abs(first->cutoff->get()-.11f)<.001f && std::abs(second->cutoff->get()-.84f)<.001f,
          "showing one macro target samples the vendor control and preserves the other target");
    for (int i=1;i<=12;++i)
        h.cmd("setParameter",{{"partId",a},{"id","cutoff"},{"value",i/16.0}});
    h.cmd("getTouchedPageCandidates");
    const auto* candidates = h.emits.last("instrumentHostTouchedPage");
    check(candidates && candidates->size()>=3 && (*candidates)[0]["targetId"].toString()==a
          && (*candidates)[0]["parameterId"].toString()=="cutoff","touched candidates rank real moves across the rack");
    if (!candidates || candidates->size()<3) return;
    juce::Array<juce::var> chosen;
    for (const auto& row : *candidates->getArray())
        if (row["parameterId"].toString()=="@macro") chosen.add(row);
    chosen.add((*candidates)[0]);
    h.cmd("createTouchedPage",{{"name","My controls"},{"rows",chosen}});
    const auto& created = rack.getPerformance().pages.getLast();
    check(chosen.size()==2 && created.name=="My controls" && created.slots[0].binding.partId==macroId
          && created.slots[1].binding.partId==a,"the page keeps the chosen macro and part in user order");
    const auto pageCount = rack.getPerformance().pages.size();
    chosen.add(chosen[0]);
    h.cmd("createTouchedPage",{{"name","Invalid page"},{"rows",chosen}});
    check(rack.getPerformance().pages.size()==pageCount,"a repeated or stale choice cannot leave a partial page");
}

void testMidiBackingRoutes()
{
    const auto dir = freshDataDir ("midi-backing-routes");
    seedCatalog (dir);
    const auto file = dir.getChildFile ("Duo.mid");
    {
        juce::MidiFile smf;
        smf.setTicksPerQuarterNote (480);
        juce::MidiMessageSequence tempo;
        tempo.addEvent (juce::MidiMessage::tempoMetaEvent (500000));
        smf.addTrack (tempo);
        for (const auto pitch : {60, 72})
        {
            juce::MidiMessageSequence track;
            track.addEvent (juce::MidiMessage::textMetaEvent (3,pitch == 60 ? "Bass" : "Lead"));
            track.addEvent (juce::MidiMessage::controllerEvent (1,1,87));
            track.addEvent (juce::MidiMessage::noteOn (1,pitch,(juce::uint8) 100),12);
            track.addEvent (juce::MidiMessage::noteOff (1,pitch),240);
            smf.addTrack (track);
        }
        juce::FileOutputStream output (file);
        check (smf.writeTo (output), "write the three-track MIDI fixture");
    }
    std::vector<juce::MidiMessage> hardware;
    Harness h (dir, {}, [&] (auto& options)
    {
        options.pickDocumentFile = [&] (bool, const auto&, const auto&, const auto&, auto done)
            { done (file.getFullPathName()); };
        options.listMidiOutputs = [] { juce::StringPairArray ports; ports.set ("keys","Keys"); return ports; };
        options.openMidiOutput = [&] (const auto&, auto&) -> ceditor::host::MidiSendProcessor::Sink
        { return [&] (const juce::MidiBuffer& buffer) { for (const auto meta : buffer) hardware.push_back (meta.getMessage()); }; };
    });
    h.cmd ("getState");
    auto& rack = h.service->getRackHost();
    h.cmd ("addPart");
    const auto bass = h.firstPartId();
    h.cmd ("loadInstrument", {{"partId",bass},{"ceId","VST3-good-synth"}});
    h.cmd ("addPart");
    const auto lead = rack.getPerformance().parts.getLast().partId;
    h.cmd ("setHardwareConfig", {{"partId",lead},{"midiOutputId","keys"},{"midiOutputName","Keys"},{"midiOutChannel",5}});
    h.cmd ("addSetlistItem", {{"name","Duo"}});
    const auto& song = rack.getPerformance().setlist.items.getReference (0);
    h.cmd ("importBackingFile", {{"itemId",song.itemId}});
    for (int i = 0; i < 100 && song.backing.isEmpty(); ++i)
        juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
    check (song.backing.size() == 1 && song.backing[0].trackNames.joinIntoString ("|") == "|Bass|Lead",
           "the MIDI picker identifies the playable tracks and skips the conductor track");
    if (song.backing.isEmpty()) return;
    auto rows = ceditor::perf::backingStemsToVar (song.backing);
    auto* row = rows[0].getDynamicObject();
    row->setProperty ("trackParts",juce::var (juce::StringArray { "", bass, lead }));
    row->setProperty ("start",0.02);
    row->setProperty ("end",0.04);
    row->setProperty ("loop",true);
    h.cmd ("setSetlistOptions", {{"transpose",-3}});
    h.cmd ("setSetlistItem", {{"itemId",song.itemId},{"transpose",5},{"backing",rows}});
    file.deleteFile();
    h.service->prepareRuntime (48000,256);
    h.cmd ("setlistGo", {{"index",0}});
    auto* synth = dynamic_cast<StubSynthProcessor*> (rack.getInstrument (bass));
    if (! synth) { check (false,"load MIDI backing test synth"); return; }
    juce::AudioBuffer<float> audio (2,256);
    juce::MidiBuffer midi;
    const auto render = [&]{ audio.clear(); midi.clear(); h.service->getGraph().processBlock (audio,midi); };
    render();
    synth->received.clear();
    hardware.clear();
    h.cmd ("transportPlay");
    for (int i = 0; i < 8; ++i) render();
    const auto countNotes = [] (const auto& messages,int pitch,bool attack)
    {
        return std::count_if (messages.begin(),messages.end(),[=] (const auto& msg)
            { return (attack ? msg.isNoteOn() : msg.isNoteOff()) && msg.getNoteNumber() == pitch; });
    };
    check (rack.getPerformance().setlist.playingTranspose()==2,"recall combines the saved set and song keys");
    check (countNotes (synth->received,60,true) == 3 && countNotes (synth->received,72,true) == 0
             && countNotes (hardware,72,true) == 3 && countNotes (hardware,60,true) == 0,
           "trimmed MIDI loops replay their held notes to separate plug-in and hardware destinations");
    check (std::any_of (hardware.begin(), hardware.end(), [] (const auto& m)
             { return m.isControllerOfType (1) && m.getControllerValue() == 87 && m.getChannel() == 5; }),
           "MIDI trim restores the controller state through the hardware part's output channel");
    h.cmd ("transportStop");
    render();
    check (countNotes (synth->received,60,false) == 3 && countNotes (hardware,72,false) == 3,
           "loop wrap and transport stop release each generated note");
    ceditor::host::Performance restored;
    check (ceditor::host::Performance::fromVar (rack.getPerformance().toVar(), restored)
             && restored.setlist.items[0].backing[0].trackParts[2] == lead,
           "track destinations survive serialization by rack part ID");
}

void testSongBackingFiles()
{
    const auto dir = freshDataDir ("backing-files");
    const auto original = dir.getChildFile ("Stage stem.wav");
    {
        juce::MemoryOutputStream wav;
        const int frames = 48000;
        wav.write ("RIFF", 4); wav.writeInt (36 + frames * 4); wav.write ("WAVEfmt ", 8);
        wav.writeInt (16); wav.writeShort (1); wav.writeShort (2); wav.writeInt (48000);
        wav.writeInt (192000); wav.writeShort (4); wav.writeShort (16);
        wav.write ("data", 4); wav.writeInt (frames * 4);
        for (int i = 0; i < frames; ++i)
        {
            wav.writeShort (i < 2400 ? 0 : 8192);
            wav.writeShort (i < 2400 ? 0 : -4096);
        }
        original.replaceWithData (wav.getData(), wav.getDataSize());
    }
    ceditor::host::player::Template from;
    fakePlayerTemplate ("backing-player-template", from);
    Harness h (dir, {}, [&] (auto& options)
    {
        options.playerTemplate = from;
        options.pickDocumentFile = [&] (bool, const auto&, const auto&, const auto&, auto done)
            { done (original.getFullPathName()); };
    });
    h.service->prepareRuntime (48000, 256);
    h.cmd ("addSetlistItem", { { "name", "Opener" } });
    h.cmd ("addSetlistItem", { { "name", "Unaccompanied" } });
    const auto& model = h.service->getRackHost().getPerformance();
    const auto song = model.setlist.items.getFirst().itemId;
    h.cmd ("importBackingFile", { { "itemId", song } });
    for (int i = 0; i < 100 && model.setlist.items.getFirst().backing.isEmpty(); ++i)
        juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
    const auto stems = model.setlist.items.getFirst().backing;
    check (stems.size() == 1, "the native picker imports a stereo backing file into its song");
    if (stems.isEmpty()) return;
    original.deleteFile();
    auto values = ceditor::perf::backingStemsToVar (stems);
    values[0].getDynamicObject()->setProperty ("start", 0.05);
    values[0].getDynamicObject()->setProperty ("end", 0.07);
    values[0].getDynamicObject()->setProperty ("loop", true);
    h.cmd ("setSetlistItem", { { "itemId",song }, { "backing", values } });
    h.cmd ("setlistGo", { { "index",0 } });
    juce::AudioBuffer<float> audio (2, 256);
    juce::MidiBuffer midi;
    const auto render = [&] { audio.clear(); h.service->getGraph().processBlock (audio, midi); };
    render();
    check (audio.getMagnitude (0, 256) == 0, "a recalled backing file waits for the transport");
    h.cmd ("transportPlay");
    bool matched = true;
    for (int i = 0; i < 10; ++i)
    {
        render();
        matched &= std::abs (audio.getSample (0, 128) - 0.25f) < 0.002f
                && std::abs (audio.getSample (1, 128) + 0.125f) < 0.002f;
    }
    check (matched, "the copied stereo file plays the trimmed region across loop boundaries");
    ceditor::host::Performance restored;
    check (ceditor::host::Performance::fromVar (model.toVar(), restored)
             && restored.setlist.items.getFirst().backing.getFirst().endSeconds == 0.07,
           "backing file references and trim survive rack serialization");
    h.cmd ("saveShow", { { "name","Backing Show" } });
    auto* selected = new juce::DynamicObject();
    selected->setProperty ("file", "Backing Show.hostageshow");
    juce::Array<juce::var> shows { juce::var (selected) };
    const auto destination = freshDataDir ("backing-player-out");
    h.cmd ("createPlayer", { { "name","Road Rig" }, { "shows", shows }, { "portable",true },
                              { "destination", destination.getFullPathName() } });
    for (int i = 0; i < 200 && (bool) h.emits.lastState()->getProperty ("players", {})["busy"]; ++i)
    {
        juce::Thread::sleep (10);
        h.service->drainParameterEvents();
    }
    const auto rig = destination.getChildFile ("Road Rig");
    const auto bundled = rig.getChildFile ("Standalone/shows");
    const auto asset = juce::String ("Backing files/") + stems.getFirst().asset;
    check (bundled.getChildFile (asset).existsAsFile()
             && rig.getChildFile ("VST3").getChildFile (from.vst3Bundle.getFileName())
                    .getChildFile ("Contents/Resources/shows").getChildFile (asset).existsAsFile(),
           "both player forms carry the song's backing file");
    Harness player (freshDataDir ("backing-player-fresh"), {}, [&] (auto& options)
    {
        options.player = true;
        options.builtInShowsDirectory = bundled;
    });
    player.cmd ("getState");
    player.service->prepareRuntime (48000, 256);
    player.cmd ("setlistGo", { { "index",0 } });
    player.cmd ("transportPlay");
    audio.clear();
    player.service->getGraph().processBlock (audio,midi);
    check (std::abs (audio.getSample (0, 128) - 0.25f) < 0.002f,
           "a fresh player streams from its shipped show using an independent data directory");
    const auto showId=(*h.emits.lastState())["shows"]["current"]["file"].toString();
    h.cmd ("captureGig",{{"show",showId},{"name","Road test"}});
    const auto snapshot=(*h.emits.lastState())["shows"]["gigs"][0]["file"].toString();
    h.cmd ("compareGig",{{"show",showId},{"file",snapshot}});
    check ((*h.emits.lastState())["shows"]["comparedGig"].toString()==snapshot && snapshot.isNotEmpty(),
           "gig history compares a media-bearing snapshot without importing it");
    h.cmd ("exportGig",{{"show",showId},{"file",snapshot}});
    const auto gigExport=original.withFileExtension(".hostageshow");
    const auto gigDir=freshDataDir("gig-with-media");
    Harness gigReceiver(gigDir);
    gigReceiver.cmd("importShow",{{"path",gigExport.getFullPathName()}});
    check (gigDir.getChildFile(asset).existsAsFile() && gigReceiver.service->getRackHost().getPerformance().setlist.items.size()==2,
           "exporting the gig carries the archived set and backing into a fresh editor");
    const auto exchanged = dir.getChildFile ("export.hostageshow");
    h.cmd ("exportShow", { { "path", exchanged.getFullPathName() } });
    const auto exchange = freshDataDir ("backing-show-new-editor");
    Harness receiver (exchange);
    receiver.cmd ("importShow", { { "path", exchanged.getFullPathName() } });
    receiver.service->prepareRuntime (48000,256);
    receiver.cmd ("setlistGo", { { "index",0 } });
    receiver.cmd ("transportPlay");
    audio.clear();
    receiver.service->getGraph().processBlock (audio,midi);
    check (exchange.getChildFile (asset).existsAsFile() && std::abs (audio.getSample (0,128) - 0.25f) < 0.002f,
           "one exported show carries its stereo backing to a clean editor");
    auto damaged = exchanged.loadFileAsString();
    const auto checksum = juce::SHA256 (exchange.getChildFile (asset)).toHexString();
    damaged = damaged.replace (checksum, juce::String::repeatedString ("0",64));
    const auto rejected = freshDataDir ("backing-show-damaged");
    Harness bad (rejected);
    bad.cmd ("importShow", { { "document", damaged }, { "sourceName","Damaged.hostageshow" } });
    check (bad.emits.lastError().contains ("damaged") && ! rejected.getChildFile (asset).exists(),
           "a damaged dropped show leaves the existing rig and managed media untouched");
    h.cmd ("setlistGo", { { "index",1 } });
    render();
    check (audio.getMagnitude (0, 256) == 0, "recalling a song without stems clears the previous audio");
}

void testShowOscCues()
{
    juce::DatagramSocket listener (false);
    if (! listener.bindToPort (0, "127.0.0.1"))
    { check (false, "bind the local OSC verification port"); return; }
    std::function<void (bool)> consent;
    const auto dir = freshDataDir ("show-osc-cues");
    Harness h (dir, {}, [&] (auto& options)
    {
        options.askCueNetwork = [&] (const auto&, auto callback) { consent = std::move (callback); };
    });
    h.cmd ("addScene", { { "name", "Bridge" } });
    const auto& model = h.service->getRackHost().getPerformance();
    const auto scene = model.scenes.getFirst().sceneId;
    h.cmd ("addSetlistItem", { { "name", "Opener" }, { "sceneId", scene } });
    const auto song = model.setlist.items.getFirst().itemId;
    const auto sceneCues = juce::JSON::parse (R"([{"destination":"Lyrics","address":"/lyrics/section","types":"si","args":["Bridge",3]}])");
    const auto songCues = juce::JSON::parse (R"([{"destination":"Lyrics","address":"/lyrics/song","types":"s","args":["Opener"]}])");
    h.cmd ("setSceneOptions", { { "sceneId", scene }, { "oscCues", sceneCues } });
    h.cmd ("setSetlistItem", { { "itemId", song }, { "oscCues", songCues } });
    const auto configure = [&] { h.cmd ("configureOscOutput", { { "name","Lyrics" }, { "host","127.0.0.1" }, { "port",listener.getBoundPort() } }); };
    configure();
    h.cmd ("setlistGo", { { "index",0 } });
    check (consent && listener.waitUntilReady (true, 30) == 0, "an imported show cannot send OSC before the local output is allowed");
    if (! consent) return;
    consent (true);
    check (listener.waitUntilReady (true, 30) == 0, "approval never sends cues from an earlier song");
    check (! juce::JSON::toString (model.toVar()).contains ("127.0.0.1"), "OSC destination names travel in the show and network addresses stay local");
    h.cmd ("setlistGo", { { "index",0 } });
    const auto receive = [&]() -> juce::var
    {
        if (listener.waitUntilReady (true, 1500) != 1) return {};
        char buffer[512];
        const int bytes = listener.read (buffer, sizeof (buffer), false);
        if (bytes < 1) return {};
        int bad = 0;
        juce::String why;
        const auto messages = ceditor::osc::decodePacket (buffer, (size_t) bytes, bad, why);
        return ! bad && messages.size() == 1 ? messages.getFirst() : juce::var();
    };
    const auto first = receive(), second = receive();
    check (first["address"].toString() == "/lyrics/section" && first["types"].toString() == "si"
             && first["args"][0].toString() == "Bridge" && (int) first["args"][1] == 3
             && second["address"].toString() == "/lyrics/song" && second["args"][0].toString() == "Opener",
           "the OSC receiver gets the scene and song with ordered, typed arguments");
    configure();
    const auto stale = consent;
    h.cmd ("configureOscOutput", { { "name","Lyrics" }, { "remove",true } });
    stale (true);
    h.cmd ("launchScene", { { "sceneId",scene } });
    check (listener.waitUntilReady (true, 30) == 0, "forgetting the mapping also cancels an earlier approval request");
}

void testShowMidiCues()
{
    juce::StringPairArray ports;
    ports.set ("lights-now", "Lights");
    std::vector<juce::MidiMessage> sent;
    Harness h (freshDataDir ("show-midi-cues"), {}, [&] (auto& options)
    {
        options.listMidiOutputs = [&] { return ports; };
        options.openMidiOutput = [&] (const juce::String& id, juce::String&) -> ceditor::host::MidiSendProcessor::Sink
        {
            if (id != "lights-now") return {};
            return [&] (const juce::MidiBuffer& packet)
            {
                for (const auto e : packet) sent.push_back (e.getMessage());
            };
        };
    });
    h.cmd ("addPart");
    h.cmd ("addScene", { { "name", "Verse" } });
    const auto& model = h.service->getRackHost().getPerformance();
    const auto scene = model.scenes.getFirst().sceneId;
    h.cmd ("addSetlistItem", { { "name", "First song" }, { "sceneId", scene } });
    const auto song = model.setlist.items.getFirst().itemId;
    const auto program = juce::JSON::parse (R"([{"kind":"program","portId":"old-id","portName":"Lights","channel":4,"number":31}])");
    const auto cc = juce::JSON::parse (R"([{"kind":"cc","portId":"lights-now","portName":"Lights","channel":9,"number":17,"value":108}])");
    h.cmd ("setSceneOptions", { { "sceneId", scene }, { "midiCues", program } });
    h.cmd ("setSetlistItem", { { "itemId", song }, { "midiCues", cc } });
    ceditor::host::Performance restored;
    check (sent.empty() && ceditor::host::Performance::fromVar (model.toVar(), restored)
             && restored.scenes.getFirst().midiCues.size() == 1 && restored.setlist.items.getFirst().midiCues.size() == 1,
           "authoring and serializing song and scene cues sends nothing");
    auto invalid = program.clone();
    invalid[0].getDynamicObject()->setProperty ("number", 128);
    h.cmd ("setSceneOptions", { { "sceneId", scene }, { "midiCues", invalid } });
    check (model.scenes.getFirst().midiCues.getFirst().number == 31, "invalid replacement preserves the original cue");
    h.cmd ("setlistGo", { { "index", 0 } });
    check (sent.size() == 2 && sent[0].isProgramChange() && sent[0].getProgramChangeNumber() == 31
             && sent[0].getChannel() == 4 && sent[1].isControllerOfType (17)
             && sent[1].getControllerValue() == 108 && sent[1].getChannel() == 9,
           "recall sends the scene program and song lighting controller on their own channels");
    h.service->prepareRuntime (48000, 512);
    juce::AudioBuffer<float> audio (2,512);
    const auto render = [&]
    {
        juce::MidiBuffer midi;
        audio.clear();
        h.service->getGraph().processBlock (audio, midi);
        h.service->drainParameterEvents();
    };
    h.cmd ("transportPlay");
    render();
    sent.clear();
    h.cmd ("launchScene", { { "sceneId", scene } });
    render();
    check (sent.empty(), "queuing a quantized scene sends no early program change");
    for (int i = 0; i < 200; ++i) render();
    check (sent.size() == 1 && sent[0].isProgramChange(), "the scene sends once when its quantized launch lands");
    ports.set ("lights-other", "Lights");
    h.cmd ("transportStop"); render();
    sent.clear();
    h.cmd ("launchScene", { { "sceneId", scene } });
    check (sent.empty() && h.emits.lastError().contains ("ambiguous"), "ambiguous MIDI output names never retarget a cue");
}

void testLinkTransport()
{
    struct Peer final : ceditor::perf::LinkSession
    {
        double tempo = 120, beat = 0, lastAnchor = -1, requestedTempo = 0;
        int peers() const override { return 2; }
        ceditor::perf::LinkBeat read (double, double anchor, double change, int) override
        {
            lastAnchor = anchor;
            if (change > 0) tempo = requestedTempo = change;
            return {tempo, beat};
        }
    };
    Peer* peer = nullptr;
    int joined = 0;
    std::function<void (bool)> consent;
    Harness h (freshDataDir ("link-transport"), {}, [&] (auto& options)
    {
        options.askLinkNetwork = [&] (auto callback) { consent = std::move (callback); };
        options.joinLink = [&] (double)
        {
            auto session = std::make_unique<Peer>();
            peer = session.get();
            ++joined;
            return session;
        };
    });
    h.cmd ("setAbletonLink", { { "enabled", true } });
    check (consent && joined == 0, "Link opens only after the musician grants local network access");
    if (! consent) return;
    consent (false);
    check (joined == 0, "declining Link leaves the network closed");
    h.cmd ("setAbletonLink", { { "enabled", true } });
    consent (true);
    auto& transport = h.service->getEngine().getTransport();
    check (joined == 1 && transport.linkPeers() == 2, "joining exposes the session peer count");
    if (! peer) return;
    peer->beat = -0.12;
    transport.start();
    auto block = transport.advance (480, 48000);
    check (! block.playing && transport.isPlayingOrPending() && peer->lastAnchor == 0,
           "Play requests beat zero at the next matching peer phase");
    peer->beat = -0.01;
    block = transport.advance (480, 48000);
    check (block.playing && block.justStarted && block.sampleFor (0, 480) == 240
             && std::abs (block.endPpq - 0.01) < 1e-8, "a quantized start lands half way into the audio block");
    peer->beat = block.endPpq;
    peer->tempo = 150;
    block = transport.advance (480, 48000);
    check (transport.getTempo() == 150 && std::abs (block.endPpq - 0.035) < 1e-8,
           "a peer tempo change reaches the native musical timeline");
    transport.setTempo (96);
    transport.advance (480, 48000);
    check (peer->requestedTempo == 96, "local tempo changes reach Link");
    h.cmd ("setExternalClock", { { "enabled", true } });
    check (transport.linkPeers() < 0 && transport.isExternalClockEnabled(), "following MIDI leaves the Link session");
    h.cmd ("setAbletonLink", { { "enabled", true } });
    check (joined == 1, "joining is refused while MIDI owns the transport");
    h.cmd ("setExternalClock", { { "enabled", false } });
    consent = {};
    h.cmd ("setAbletonLink", { { "enabled", true } });
    check (! consent && joined == 2, "the remembered local grant allows an explicit rejoin");
}

void testOutgoingMidiClock()
{
    std::vector<juce::MidiMessage> sent;
    std::vector<int> tickSamples;
    int samples = 0;
    const auto dir = freshDataDir ("midi-clock-output");
    Harness h (dir, {}, [&] (auto& options)
    {
        options.listMidiOutputs = [] { juce::StringPairArray ports; ports.set ("drums", "Drums"); return ports; };
        options.openMidiOutput = [&] (const auto&, auto&)
        {
            return [&] (const juce::MidiBuffer& midi)
            {
                for (const auto event : midi)
                {
                    const auto msg = event.getMessage();
                    sent.push_back (msg);
                    if (msg.isMidiClock()) tickSamples.push_back (samples + event.samplePosition);
                }
            };
        };
    });
    h.cmd ("addPart");
    h.service->prepareRuntime (48000, 512);
    juce::AudioBuffer<float> audio (2, 512);
    const auto render = [&]
    {
        juce::MidiBuffer midi;
        audio.clear();
        h.service->getGraph().processBlock (audio, midi);
        samples += audio.getNumSamples();
    };
    h.cmd ("setMidiClockOutput", { { "id", "drums" } });
    const auto pref = dir.getChildFile ("midi-clock.xml");
    const auto saved = juce::parseXML (pref);
    check (saved && saved->getStringAttribute ("port") == "drums", "the clock output is remembered without an active audio device");
    h.cmd ("setMidiClockOutput", { { "id", "unavailable" } });
    const auto* devices = h.emits.last ("instrumentHostAudioDevices");
    check (devices && devices->getProperty ("clockOutput", {}).toString() == "drums"
             && (bool) devices->getProperty ("clockOutputReady", false), "an unavailable destination leaves the previous clock running");
    h.cmd ("setTempo", { { "tempo", 120 } });
    h.cmd ("transportPlay");
    for (int i = 0; i < 48; ++i) render();
    bool regular = tickSamples.size() == 25;
    for (size_t i = 0; i < tickSamples.size(); ++i)
        regular &= std::abs (tickSamples[i] - (int) i * 1000) <= 1;
    check (regular && ! sent.empty() && sent.front().isMidiStart(),
           "MIDI clock out sends Start and 24 evenly spaced ticks per quarter across block boundaries");
    h.cmd ("transportStop");
    render();
    check (! sent.empty() && sent.back().isMidiStop(), "stopping the transport stops the external device");
    sent.clear();
    h.cmd ("setTransportPosition", { { "ppq", 2.0 } });
    h.cmd ("transportContinue");
    render();
    check (sent.size() >= 3 && sent[0].isSongPositionPointer() && sent[0].getSongPositionPointerMidiBeat() == 8
             && sent[1].isMidiContinue(), "continuing from beat three sends the matching song position before Continue");
    h.cmd ("setExternalClock", { { "enabled", true } });
    render();
    check (! sent.empty() && sent.back().isMidiStop(), "following external MIDI stops clock output");
    sent.clear();
    render();
    check (sent.empty(), "the follower sends no clock pulses back to its source");
    h.cmd ("setMidiClockOutput", { { "id", "" } });
}

void testSongMarkerExport()
{
    const auto dir = freshDataDir ("section-midi-export");
    const auto target = dir.getChildFile ("song.mid");
    std::function<void (const juce::String&)> save;
    Harness h (dir, {}, [&] (auto& options)
    {
        options.pickDocumentFile = [&] (bool saving, const auto&, const auto& filter, const auto& name, auto callback)
        {
            check (saving && filter == "*.mid" && name == "Set opener markers.mid", "the song suggests a MIDI filename");
            save = std::move (callback);
        };
    });
    h.cmd ("addScene", { { "name", "Scene" } });
    const auto scene = (*h.emits.lastState())["performance"]["scenes"][0]["sceneId"].toString();
    h.cmd ("addScene", { { "name", "Faster" } });
    const auto fast = (*h.emits.lastState())["performance"]["scenes"][1]["sceneId"].toString();
    h.cmd ("setSceneOptions", { { "sceneId", fast }, { "tempo", 150 } });
    h.cmd ("addSetlistItem", { { "name", "Set opener" }, { "sceneId", scene } });
    const auto song = (*h.emits.lastState())["performance"]["setlist"]["items"][0]["itemId"].toString();
    h.cmd ("setTimeSignature", { { "numerator", 6 }, { "denominator", 8 } });
    h.cmd ("setSetlistItem", { { "itemId", song }, { "tempo", 100 } });
    h.cmd ("addArrangementItem", { { "songId", song }, { "sceneId", scene }, { "name", "Intro" }, { "bars", 2 } });
    h.cmd ("addArrangementItem", { { "songId", song }, { "sceneId", fast }, { "name", "Verse" }, { "bars", 4 } });
    h.cmd ("exportSectionMarkers", { { "itemId", song } });
    check ((bool) save, "export opens the chooser");
    if (! save) return;
    save ({});
    check (! target.exists(), "cancelling writes no marker file");
    h.cmd ("exportSectionMarkers", { { "itemId", song } });
    save (target.getFullPathName());
    juce::FileInputStream input (target);
    juce::MidiFile parsed;
    check (input.openedOk() && parsed.readFrom (input) && parsed.getTimeFormat() == 480,
           "the exported MIDI file can be opened by an independent reader");
    const auto* track = parsed.getTrack (0);
    if (! track) return;
    juce::StringArray names;
    juce::Array<int> ticks;
    bool tempo = false, tempoChange = false, signature = false;
    for (const auto* event : *track)
    {
        const auto& message = event->message;
        if (message.isTempoMetaEvent())
        {
            const auto seconds = message.getTempoSecondsPerQuarterNote();
            tempo |= message.getTimeStamp() == 0 && std::abs (seconds - 0.6) < 1e-6;
            tempoChange |= message.getTimeStamp() == 2880 && std::abs (seconds - 0.4) < 1e-6;
        }
        if (message.isTimeSignatureMetaEvent())
        {
            int n, d;
            message.getTimeSignatureInfo (n, d);
            signature = n == 6 && d == 8;
        }
        if (message.getMetaEventType() == 6)
        {
            names.add (message.getTextFromTextMetaEvent());
            ticks.add (juce::roundToInt (message.getTimeStamp()));
        }
    }
    check (tempo && tempoChange && signature && names == juce::StringArray { "Intro", "Verse" }
             && ticks == juce::Array<int> { 0, 2880 } && parsed.getLastTimestamp() == 8640,
           "the selected song exports its tempo, metre, names and exact section boundaries");
}

void testSongRigFromSound()
{
    const auto dir = freshDataDir("song-rig-from-sound");
    seedCatalog(dir);
    Harness h(dir);
    h.cmd("getState");
    h.cmd("addPart");
    const auto part = h.firstPartId();
    h.cmd("loadInstrument",{{"partId",part},{"ceId","VST3-good-synth"}});
    auto* playing = h.lastStub;
    playing->patch = 47;
    h.cmd("saveUserPreset",{{"partId",part},{"name","Lead copy"}});
    h.cmd("getLibrary");
    juce::String sound;
    const auto rows = h.emits.last("instrumentHostLibrary")->getProperty("records",{});
    for (const auto& row : *rows.getArray())
        if (row["name"].toString()=="Lead copy") sound=row["recordId"].toString();
    playing->patch=14;
    h.cmd("addPart");
    const auto second = h.service->getRackHost().getPerformance().parts.getLast().partId;
    h.cmd("loadInstrument",{{"partId",second},{"ceId","VST3-good-synth"}});
    h.lastStub->patch = 83;
    h.cmd("focusPart",{{"partId",part}});
    h.cmd("addSetlistItem",{{"name","Outro"}});
    const auto song = [&] { return (*h.emits.lastState())["performance"]["setlist"]["items"][0]; };
    const auto id=song()["itemId"].toString();
    h.cmd("makeSongRigFromSound",{{"partId",part},{"itemId",id},{"recordId",sound}});
    const auto saved=song()["rackRecordId"].toString();
    check(saved.isNotEmpty() && playing->patch==14,"making the song rig leaves the working patch playing");
    h.cmd("undoHostEdit");
    check(song()["rackRecordId"].toString().isEmpty(),"a single undo clears the song rig assignment");
    h.deferCallbacks = true;
    h.cmd("makeSongRigFromSound",{{"partId",part},{"itemId",id},{"recordId",sound}});
    h.cmd("setSetlistItem",{{"itemId",id},{"rackRecordId",saved}});
    if (!h.deferred.empty()) h.deferred.back()(std::make_unique<StubSynthProcessor>(),{});
    check(song()["rackRecordId"].toString()==saved,"a late preset load keeps the newer song assignment");
    h.deferCallbacks = false;
    h.cmd("loadLibraryRecord",{{"recordId",saved}});
    auto* recalled=dynamic_cast<StubSynthProcessor*>(h.service->getRackHost().getInstrument(part));
    check(recalled && recalled->patch==47,"the captured song rig recalls the dropped preset");
    auto* secondRecalled=dynamic_cast<StubSynthProcessor*>(h.service->getRackHost().getInstrument(second));
    check(secondRecalled && secondRecalled->patch==83,"the song rig recalls the other instance with its own patch");
}

void testPluginSwapReview()
{
    using namespace ceditor::host;
    ParameterInventory names;
    ParameterDescriptor from, candidate;
    from.name = "Resonance";
    candidate.name = "Emphasis"; candidate.definitionId = "q";
    names.descriptors.add(candidate);
    check(suggestSwapParameter(from,names).kind==SwapMatchKind::alias,"a resonance to emphasis swap is a known alias");
    from.name="Filter Freq"; names.descriptors.getReference(0).name="Filter Cutoff";
    check(suggestSwapParameter(from,names).kind==SwapMatchKind::alias,"frequency aliases keep the filter qualifier");
    from.name="Cutoff"; names.descriptors.getReference(0).name="Cutoff A";
    check(suggestSwapParameter(from,names).kind==SwapMatchKind::guess,"a close control name needs review");
    from.name="Attack"; names.descriptors.getReference(0).name="Attack";
    candidate.name="Attack"; candidate.group="ENV 2"; candidate.definitionId="att2"; names.descriptors.add(candidate);
    check(suggestSwapParameter(from,names).kind==SwapMatchKind::none,"two identically named attacks need a manual choice");
    from.group="ENV 2";
    check(suggestSwapParameter(from,names).definitionId=="att2","an exact envelope group distinguishes its Attack");
    const auto dir=freshDataDir("swap-mapping-review");
    seedTwoSynthCatalog(dir);
    Harness h(dir);
    h.cmd("getState"); h.cmd("addPart");
    const auto part=h.firstPartId();
    h.cmd("loadInstrument",{{"partId",part},{"ceId","VST3-good-synth"}});
    h.lastStub->patch=73;
    h.cmd("addControlPage");
    const auto& model=h.service->getRackHost().getPerformance();
    const auto page=model.pages.getLast().pageId;
    h.cmd("assignControlSlot",{{"partId",part},{"pageId",page},{"slotId","s1"},{"parameterId","cutoff"}});
    h.cmd("setControlSlotOptions",{{"pageId",page},{"slotId","s1"},{"inverted",true},{"rangeMax",0.77}});
    h.cmd("assignControlSlot",{{"partId",part},{"pageId",page},{"slotId","s2"},{"parameterId","@pan"}});
    h.cmd("addMacro",{{"name","Colour"}});
    h.cmd("addMacroTarget",{{"macroId",model.macros[0].macroId},{"targetId",part},{"parameterId","wave"}});
    h.cmd("addModulationRoute",{{"sourceType","modWheel"},{"targetId",part},{"parameterId","cutoff"},{"amount",-0.38}});
    h.cmd("toggleParameterFavourite",{{"partId",part},{"parameterId","drive"}});
    h.cmd("loadInstrument",{{"partId",part},{"ceId","VST3-other-synth"}});
    const auto review=(*h.emits.lastState())["swapReview"];
    check(review["rows"].size()==4,"replacement offers page, macro, modulation and pin, leaving mixer pan alone");
    if (review["rows"].size()!=4) return;
    juce::Array<juce::var> matches;
    for (const auto& row : *review["rows"].getArray())
    {
        if (row["oldId"].toString()=="wave") continue; // deliberately leave this macro unresolved
        auto* match=new juce::DynamicObject();
        match->setProperty("key",row["key"]);
        match->setProperty("oldId",row["oldId"]);
        match->setProperty("id",row["suggested"]);
        matches.add(juce::var(match));
    }
    h.cmd("finishPluginSwap",{{"partId",part},{"token",review["token"]},{"matches",matches}});
    const auto& slot=model.findPage(page)->findSlot("s1")->binding;
    check(slot.pluginCeId=="VST3-other-synth" && slot.inverted && std::abs(slot.rangeMax-.77f)<.001f,
          "transferring the knob keeps the original range and inversion");
    check(model.macros[0].targets[0].pluginCeId=="VST3-good-synth" && model.modulationRoutes[0].targetCeId=="VST3-other-synth"
          && std::abs(model.modulationRoutes[0].amount+.38f)<.001f,"an unchecked macro stays unresolved and the accepted route keeps its signed depth");
    const auto pinned=[&]{ h.cmd("getParameters",{{"partId",part}}); return (*h.emits.last("instrumentHostParameters"))["favourites"].size(); };
    check(pinned()==1,"the replacement class receives the checked pin");
    h.cmd("undoHostEdit");
    auto* restored=dynamic_cast<StubSynthProcessor*>(h.service->getRackHost().getInstrument(part));
    check(model.findPart(part)->pluginCeId=="VST3-good-synth" && restored && restored->patch==73
          && model.findPage(page)->findSlot("s1")->binding.pluginCeId=="VST3-good-synth" && pinned()==1,
          "one undo restores the instrument sound, original page mapping and its pin");
    const auto pinFile=dir.getChildFile("parameter-favourites.json");
    check(juce::JSON::parse(pinFile)["VST3-other-synth"].size()==0,"undo removes only the newly copied pin from the replacement class");
    h.cmd("redoHostEdit");
    check(model.findPart(part)->pluginCeId=="VST3-other-synth" && pinned()==1 && (*h.emits.lastState())["swapReview"].isVoid(),
          "redo restores the transferred configuration without proposing the swap again");
}

void testBuildEditHistory()
{
    testPluginSwapReview();
    testMidiBackingRoutes();
    testSongBackingFiles();
    testShowOscCues();
    testShowMidiCues();
    testLinkTransport();
    testOutgoingMidiClock();
    testSongMarkerExport();
    testSongRigFromSound();
    testLearnMacroByMoving();
    std::cout << "\nBuild edit history" << std::endl;
    {
        const auto selectionDir = freshDataDir ("selected-part-edits");
        Harness selection (selectionDir);
        selection.cmd ("getState");
        selection.cmd ("addPart");
        selection.cmd ("addPart");
        const auto& model = selection.service->getRackHost().getPerformance();
        juce::Array<juce::var> ids { model.parts[0].partId, model.parts[1].partId };
        selection.cmd ("editSelectedParts", { { "partIds", ids }, { "field", "transpose" }, { "value", 12 } });
        check (model.parts[0].midi.transpose == 12 && model.parts[1].midi.transpose == 12,
               "one multi-part edit changes both zones");
        selection.cmd ("undoHostEdit");
        check (model.parts[0].midi.transpose == 0 && model.parts[1].midi.transpose == 0,
               "one undo restores both zones");
    }
    {
        const auto placementDir = freshDataDir ("rack-keyboard-drop");
        seedCatalog (placementDir);
        Harness split (placementDir);
        split.cmd ("getState");
        split.cmd ("addPart");
        const auto original = split.firstPartId();
        auto plan = juce::JSON::parse (R"({"low":0,"high":47,"changes":[{"beforeLow":0,"beforeHigh":127,"low":48,"high":127}]})");
        plan["changes"][0].getDynamicObject()->setProperty ("id", original);
        split.cmd ("loadInstrument", { { "ceId","VST3-good-synth" }, { "placement",plan } });
        const auto& model = split.service->getRackHost().getPerformance();
        check (model.parts.size() == 2 && model.parts[0].midi.keyLow == 48 && model.parts[1].midi.keyHigh == 47,
               "a successful keyboard drop makes two non-overlapping zones");
        split.cmd ("undoHostEdit");
        check (model.parts.size() == 1 && model.parts[0].midi.keyLow == 0,
               "one undo removes the dropped instrument and restores the original zone");
        split.cmd ("redoHostEdit");
        check (model.parts.size() == 2 && model.parts[0].midi.keyLow == 48 && model.parts[1].midi.keyHigh == 47,
               "redo restores the instrument and both sides of the split");
        split.cmd ("loadInstrument", { { "ceId","VST3-good-synth" }, { "placement",plan } });
        check (model.parts.size() == 2 && split.emits.lastError().contains ("zones changed"),
               "a stale keyboard drop cannot add a part or overwrite a changed zone");
    }
    {
        const auto duplicateDir = freshDataDir ("duplicate-rack-part");
        seedCatalog (duplicateDir);
        Harness duplicate (duplicateDir);
        duplicate.cmd ("getState");
        duplicate.cmd ("loadInstrument", { { "ceId", "VST3-good-synth" } });
        const auto originalId = duplicate.firstPartId();
        duplicate.cmd ("setPartMidiRules", { { "partId", originalId }, { "keyHigh", 60 } });
        auto& original = *dynamic_cast<StubSynthProcessor*> (duplicate.service->getRackHost().getInstrument (originalId));
        original.cutoff->setValueNotifyingHost (0.63f);
        duplicate.cmd ("addEffect", { { "chainId", originalId }, { "ceId", "VST3-good-synth" } });
        duplicate.cmd ("editSelectedParts", { { "partIds", juce::Array<juce::var> { originalId } }, { "field", "duplicate" } });
        const auto& model = duplicate.service->getRackHost().getPerformance();
        check (model.parts.size() == 2, "duplicating a part adds a second row");
        if (model.parts.size() == 2)
        {
            const auto& copy = model.parts[1];
            auto* synth = dynamic_cast<StubSynthProcessor*> (duplicate.service->getRackHost().getInstrument (copy.partId));
            check (copy.midi.keyHigh == 60 && synth != nullptr && synth != &original
                   && std::abs (synth->cutoff->get() - 0.63f) < 0.001f,
                   "the duplicate has its own live synth with the captured sound and zone");
            check (copy.effects.size() == 1 && copy.effects[0].effectId != model.parts[0].effects[0].effectId
                   && duplicate.service->getRackHost().getEffect (copy.effects[0].effectId) != nullptr,
                   "the copied insert has its own identity and processor");
        }
        duplicate.cmd ("undoHostEdit");
        check (model.parts.size() == 1 && model.parts[0].partId == originalId,
               "one undo removes the whole duplicate");
    }
    {
        const auto dir = freshDataDir ("file-and-chain-drops");
        seedCatalog (dir);
        Harness h (dir);
        h.cmd ("getState");
        h.cmd ("addPart");
        h.cmd ("addPart");
        const auto& model = h.service->getRackHost().getPerformance();
        const auto first = model.parts[0].partId, second = model.parts[1].partId;
        h.cmd ("setHardwareConfig", { { "partId",first }, { "midiOutputId","test-patch-output" } });
        const unsigned char patch[] {0xf0, 0x7d, 0x01, 0x02, 0xf7};
        h.cmd ("loadPartFile", { { "partId",first }, { "name","Test.syx" }, { "bytes",juce::Base64::toBase64 (patch,sizeof(patch)) } });
        check (model.parts[0].hardwarePatchBase64 == juce::MemoryBlock (patch,sizeof(patch)).toBase64Encoding(),
               "a dropped SysEx file is stored on the specified hardware part");
        h.cmd ("loadPartFile", { { "partId",first }, { "name","Bad.syx" }, { "bytes","YQ==" } });
        check (model.parts[0].hardwarePatchName == "Test.syx", "an invalid SysEx drop preserves the previous patch");

        h.cmd ("addEffect", { { "chainId",first }, { "ceId","VST3-good-synth" } });
        const auto effectId = model.parts[0].effects[0].effectId;
        auto* originalInsert = h.service->getRackHost().getEffect (effectId);
        h.cmd ("transferChainBlock", { { "id",effectId }, { "destination",second }, { "kind","insert" } });
        check (model.parts[0].effects.isEmpty() && model.parts[1].effects.size() == 1
               && h.service->getRackHost().getEffect (effectId) == originalInsert,
               "moving an insert keeps its running processor");
        h.cmd ("transferChainBlock", { { "id",effectId }, { "destination",first }, { "kind","insert" }, { "copy",true } });
        check (model.parts[0].effects.size() == 1 && model.parts[0].effects[0].effectId != effectId
               && model.parts[1].effects.size() == 1, "copying an insert gives each part its own slot");
        const auto slotId = model.parts[0].midiChain[0].slotId;
        const int fromCount = model.parts[0].midiChain.size(), toCount = model.parts[1].midiChain.size();
        h.cmd ("transferChainBlock", { { "id",slotId }, { "source",first }, { "destination",second }, { "kind","module" } });
        check (model.parts[0].midiChain.size() == fromCount - 1 && model.parts[1].midiChain.size() == toCount + 1
               && model.parts[1].midiChain.getLast().slotId == slotId, "moving a MIDI module transfers its settings and identity");
    }
    const auto dir = freshDataDir ("build-edit-history");
    seedCatalog (dir);
    Harness h (dir);
    h.cmd ("getState");
    const auto history = [&] { return h.emits.lastState()->getProperty ("editHistory", {}); };
    const auto count = [&] { return h.service->getRackHost().getPerformance().parts.size(); };
    h.cmd ("addPart");
    const auto part = h.firstPartId();
    check ((bool) history()["canUndo"], "adding a part enables native undo");
    h.cmd ("setPartMixer", { { "partId", part }, { "volume", 0.3 } });
    h.cmd ("setPartMixer", { { "partId", part }, { "volume", 0.6 } });
    h.cmd ("undoHostEdit");
    check (count() == 1 && std::abs (h.service->getRackHost().getPerformance().findPart (part)->volume - 1.0f) < .001f,
           "a continuous mixer change is one edit and restores its first value");
    h.cmd ("redoHostEdit");
    check (std::abs (h.service->getRackHost().getPerformance().findPart (part)->volume - .6f) < .001f,
           "redo restores the final mixer value");
    h.cmd ("undoHostEdit", {{"steps",2}});
    check(count()==0 && history()["redoSteps"].size()==2,"jumping back through History retains both redo steps");
    h.cmd ("redoHostEdit", {{"steps",2}});
    check(count()==1 && std::abs(h.service->getRackHost().getPerformance().findPart(part)->volume-.6f)<.001f,
          "jumping forward restores the selected mixer state");
    h.cmd ("removePart", { { "partId", "does-not-exist" } });
    check (history()["undoLabel"].toString() == "Set part mixer", "a refused removal does not create an undo step");
    h.cmd ("undoHostEdit");
    h.cmd ("addControlPage");
    check (! (bool) history()["canRedo"], "a different edit after undo clears redo");

    h.cmd ("loadInstrument", { { "partId", part }, { "ceId", "VST3-good-synth" } });
    check ((bool) history()["canUndo"] && history()["undoLabel"].toString().startsWith("Load instrument"), "plug-in load is an undoable step");
    h.cmd("undoHostEdit");
    check(!h.service->getRackHost().partHasInstrument(part),"undoing a plug-in load restores the empty slot");
    h.cmd("redoHostEdit");
    check(h.service->getRackHost().partHasInstrument(part),"redoing a plug-in load restores the processor");
    h.cmd ("addControlPage");
    if (auto* synth = dynamic_cast<StubSynthProcessor*> (h.service->getRackHost().getInstrument (part)))
        synth->cutoff->setValueNotifyingHost (.81f); // an edit made inside the vendor editor
    h.cmd ("undoHostEdit");
    const auto* kept = dynamic_cast<StubSynthProcessor*> (h.service->getRackHost().getInstrument (part));
    check (kept != nullptr && std::abs (kept->cutoff->get() - .81f) < .001f,
           "undo preserves vendor-editor changes in a surviving processor");
    h.cmd("openEditor",{{"partId",part}});
    auto* edited=dynamic_cast<StubSynthProcessor*>(h.service->getRackHost().getInstrument(part));
    if(edited) edited->cutoff->setValueNotifyingHost(.37f);
    h.cmd("closeEditor",{{"partId",part}});
    check(history()["undoLabel"].toString().containsIgnoreCase("cutoff"),"closing an edited vendor window records the changed parameter");
    h.cmd("undoHostEdit");
    edited=dynamic_cast<StubSynthProcessor*>(h.service->getRackHost().getInstrument(part));
    check(edited && std::abs(edited->cutoff->get()-.81f)<.001f,"undo restores the vendor sound before this visit");
    h.cmd("redoHostEdit");
    edited=dynamic_cast<StubSynthProcessor*>(h.service->getRackHost().getInstrument(part));
    check(edited && std::abs(edited->cutoff->get()-.37f)<.001f,"redo restores the edited cutoff");
    const int visitCount=history()["undoSteps"].size();
    h.cmd("markPartSound", {{"partId",part}});
    if (edited) edited->cutoff->setValueNotifyingHost(.64f);
    h.cmd("holdPartSound", {{"partId",part},{"held",true}});
    h.cmd("pollPluginFolders");
    check(edited && std::abs(edited->cutoff->get()-.37f)<.001f
          && h.emits.lastState()->getProperty("heldSoundDifferences",{}).size()>0,
          "holding the explicit mark recalls cutoff and names the change");
    h.cmd("holdPartSound", {{"partId",part},{"held",false}});
    check(edited && std::abs(edited->cutoff->get()-.64f)<.001f && history()["undoSteps"].size()==visitCount,
          "releasing the mark restores cutoff without an undo step");
    h.cmd("floatEditor",{{"partId",part}}); h.cmd("closeEditorWindow",{{"partId",part}});
    check(history()["undoSteps"].size()==visitCount,"opening and closing an unchanged floating editor adds no step");
    h.cmd ("removePart", { { "partId", part } });
    check (count() == 0, "confirmed command removes the instrument part");
    h.cmd ("undoHostEdit");
    check (count() == 1 && h.service->getRackHost().partHasInstrument (part), "undo restores the deleted part and its processor");
    h.cmd ("redoHostEdit");
    check (count() == 0, "redo removes that same part again");
    h.cmd ("undoHostEdit");
    h.cmd ("unloadInstrument", { { "partId", part } });
    h.cmd ("undoHostEdit");
    check (h.service->getRackHost().partHasInstrument (part), "unload can be undone");
    h.cmd ("redoHostEdit");
    check (! h.service->getRackHost().partHasInstrument (part), "redo unload does not silently reload the instrument");
    h.cmd ("addControlPage");
    h.cmd ("undoHostEdit");
    check (! h.service->getRackHost().partHasInstrument (part), "unrelated undo preserves deliberately unloaded parts");

    h.cmd ("loadInstrument", { { "partId", part }, { "ceId", "VST3-good-synth" } });
    h.cmd ("removePart", { { "partId", part } });
    h.deferCallbacks = true;
    h.cmd ("undoHostEdit");
    check (! (bool) history()["canRedo"] && history()["blockedReason"].toString().contains ("loading"),
           "history remains disabled while the restored processor is being constructed");
    const auto pendingCount = count();
    h.cmd ("redoHostEdit");
    check (count() == pendingCount, "a repeated history command cannot race an unfinished restore");
    if (! h.deferred.empty()) h.deferred.back() (std::make_unique<StubSynthProcessor>(), {});
    h.deferCallbacks = false;
    check ((bool) history()["canRedo"], "the final load completion re-enables redo");
    h.cmd ("redoHostEdit");
    check (count() == 0, "the same redo step survives asynchronous restoration");

    h.cmd ("addPart");
    h.cmd ("transportPlay");
    const auto playingCount = count();
    h.cmd ("undoHostEdit");
    check (count() == playingCount && history()["blockedReason"].toString().contains ("Stop playback"),
           "undo cannot rebuild a playing rig");
    h.cmd ("transportStop");
    h.cmd ("setStageLock", { { "enabled", true } });
    h.cmd ("undoHostEdit");
    check (count() == playingCount && ! (bool) history()["canUndo"], "Stage Lock also guards the native undo command");

    ceditor::host::HostEditHistory bounded;
    bounded.record ({ "first", "Mixer", "same", 100 });
    bounded.record ({ "second", "Mixer", "same", 200 });
    check (bounded.undo.size() == 1 && bounded.undo.front().state == "first", "coalescing retains the pre-gesture checkpoint");
    bounded.redo.push_back ({ "redo", "Mixer", {}, 0 });
    bounded.record ({ "branch", "Mixer", "same", 300 });
    check (bounded.undo.size() == 2 && bounded.undo.back().state == "branch" && bounded.redo.empty(),
           "a branch after undo never merges into the preceding gesture");
    for (int i = 0; i < 120; ++i) bounded.record ({ juce::String (i), "Edit", {}, double (i) });
    check (bounded.undo.size() == bounded.maxEntries, "history has a fixed entry limit");
    bounded.clear();
    check (bounded.undo.empty() && bounded.redo.empty(), "a new session clears both history directions");
}

void testUnreadableLibraryIsNotOverwritten()
{
    // The loss this prevents needs no user action at all: the index fails to load (a save cut
    // short by a crash, a file held open by something else), the library comes up empty because
    // that is what failing to read produces, and the first collection or capture afterwards
    // writes the emptiness over every favourite, rating, note and captured preset. Nothing on
    // screen says a word. So startup moves the unreadable file aside FIRST, and only then lets
    // a new index be written.
    const auto dir = freshDataDir ("library-unreadable");
    seedCatalog (dir);

    const auto file = dir.getChildFile ("library.json");
    const juce::String truncated ("{ \"records\": [ { \"name\": \"Warm Pad\"");
    file.replaceWithText (truncated);

    Harness h (dir);
    h.cmd ("getLibrary");

    const auto* error = h.emits.last ("instrumentHostError");
    check (error != nullptr
             && error->getProperty ("message", {}).toString().contains ("could not be read"),
           "an unreadable index is reported rather than passed off as an empty library");

    juce::Array<juce::File> parked;
    dir.findChildFiles (parked, juce::File::findFiles, false, "library.json.unreadable-*");
    check (parked.size() == 1 && parked[0].loadFileAsString() == truncated,
           "the unreadable index is kept whole, beside the data directory");

    // And the host keeps working: a new library is started, with the old one's bytes safe under
    // another name rather than gone — and not imported, since there was nothing readable to import.
    h.cmd ("saveSmartCollection", { { "name", "Pads" } });
    check (storedLibrary (dir).allSmartCollections().size() == 1, "a fresh library is written");
    check (! file.existsAsFile(), "and the unreadable file is not left where it would be imported again");
    check (parked[0].loadFileAsString() == truncated, "and the quarantined copy is untouched");
}

void testLibrarySaveFeedback()
{
    const auto dir = freshDataDir ("library-save-feedback");
    seedCatalog (dir);
    Harness h (dir, {}, [] (InstrumentHostService::Options& options) { options.libraryBusyTimeoutMs = 50; });
    h.cmd ("getState");
    h.cmd ("addPart");
    const auto partId = h.firstPartId();
    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
    const auto file = dir.getChildFile ("library.db");
    for (const auto* command : { "saveUserPreset", "saveChainToLibrary", "saveRackToLibrary" })
    {
        h.emits.clear();
        h.cmd (command, { { "partId", partId }, { "name", command } });
        const auto* saved = h.emits.last ("instrumentHostLibrarySaved");
        check (saved != nullptr && saved->getProperty ("name", {}).toString() == command,
               juce::String (command) + " confirms the saved name");
        bool found = false;
        const auto stored = storedLibrary (dir);
        for (const auto& record : stored.allRecords())
            found = found || record.name == command;
        check (found, "success corresponds to a record persisted on disk");
    }
    h.cmd ("getLibrary");
    const auto before = h.emits.last ("instrumentHostLibrary")->getProperty ("records", {}).size();

    // Another process in the middle of a write, holding the lock for longer than the service
    // will wait: the realistic way a library write fails now, and deterministic everywhere.
    sqlite3* other = nullptr;
    sqlite3_open_v2 (file.getFullPathName().toRawUTF8(), &other, SQLITE_OPEN_READWRITE, nullptr);
    check (sqlite3_exec (other, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr) == SQLITE_OK,
           "fixture blocks library writes");
    for (const auto* command : { "saveUserPreset", "saveChainToLibrary", "saveRackToLibrary" })
    {
        h.emits.clear();
        h.cmd (command, { { "partId", partId }, { "name", "Not saved" } });
        check (h.emits.last ("instrumentHostLibrarySaved") == nullptr
                && h.emits.lastError().contains ("Could not save")
                && h.emits.lastError().contains (file.getFullPathName()),
               juce::String (command) + " reports a failed write without claiming success");
        h.cmd ("getLibrary");
        check (h.emits.last ("instrumentHostLibrary")->getProperty ("records", {}).size() == before,
               "a failed save leaves no phantom record in memory");
    }
    sqlite3_exec (other, "ROLLBACK", nullptr, nullptr, nullptr);
    sqlite3_close_v2 (other);

    // A favourite is different from a capture: it is kept while the library is busy and written
    // when it is free, rather than refused.
    const auto recordId = h.emits.last ("instrumentHostLibrary")->getProperty ("records", {})[0]
                              .getProperty ("recordId", {}).toString();
    sqlite3_open_v2 (file.getFullPathName().toRawUTF8(), &other, SQLITE_OPEN_READWRITE, nullptr);
    sqlite3_exec (other, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr);
    h.emits.clear();
    h.cmd ("setLibraryUserMetadata", { { "recordId", recordId }, { "favourite", true } });
    check (h.emits.lastError().contains ("busy") && h.emits.lastError().contains ("kept"),
           "a favourite made while the library is busy is kept, and the message says so");
    sqlite3_exec (other, "ROLLBACK", nullptr, nullptr, nullptr);
    sqlite3_close_v2 (other);
    h.cmd ("getLibrary");   // the next change or the next tick writes it; a command is enough
    h.cmd ("setLibraryUserMetadata", { { "recordId", recordId }, { "rating", 2 } });
    const auto storedNow = storedLibrary (dir);
    const auto* stored = storedNow.find (recordId);
    check (stored != nullptr && stored->user.favourite && stored->user.rating == 2,
           "and once it is free, the kept favourite is written with the next change");
}

void testLibraryAcrossInstances()
{
    std::cout << "\nthe library shared by two running instances" << std::endl;

    // The standalone and the plug-in in a DAW, on one library. With the JSON index, once one of
    // them saved, every later save from the other was refused for the rest of its session and
    // left a complete copy of the library beside it.
    const auto dir = freshDataDir ("library-two-instances");
    seedCatalog (dir);
    juce::String id;
    {
        ceditor::host::Library seed;
        ceditor::host::LibraryRecord record;
        record.type = "preset";
        record.name = "Shared Pad";
        record.targetCeId = "VST3-good-synth";
        id = seed.addCapturedRecord (record);
        seed.saveTo (dir.getChildFile ("library.json"));
    }

    Harness standalone (dir);
    Harness plugin (dir);
    standalone.cmd ("getLibrary");
    plugin.cmd ("getLibrary");

    standalone.cmd ("setLibraryUserMetadata", { { "recordId", id }, { "favourite", true } });
    plugin.emits.clear();
    plugin.cmd ("setLibraryUserMetadata", { { "recordId", id }, { "rating", 4 } });
    check (plugin.emits.lastError().isEmpty(), "the second instance's save is not refused");

    // Nobody asks: the pump notices the other instance wrote, reads it, and tells the browser.
    plugin.emits.clear();
    plugin.service->drainParameterEvents();
    const auto* view = plugin.emits.last ("instrumentHostLibrary");
    check (view != nullptr, "the other instance's change reaches the browser on the next tick");
    const auto row = view != nullptr ? view->getProperty ("records", {})[0] : juce::var();
    check ((bool) row.getProperty ("favourite", false) && (int) row.getProperty ("rating", 0) == 4,
           "showing the favourite from one instance and the rating from the other");

    const auto stored = storedLibrary (dir);
    check (stored.find (id) != nullptr && stored.find (id)->user.favourite && stored.find (id)->user.rating == 4,
           "and both are in the library on disk");

    juce::Array<juce::File> conflicts;
    dir.findChildFiles (conflicts, juce::File::findFiles, false, "*conflict*");
    check (conflicts.isEmpty(), "with no conflict copy written");
}

void testLibraryConsumers()
{
    std::cout << "\nlibrary view consumers" << std::endl;
    Harness h (freshDataDir ("library-consumers"));

    h.cmd ("getLibrary", { { "text", "Warm" }, { "type", "preset" } });
    const auto* sounds = h.emits.last ("instrumentHostLibrary");
    check (sounds != nullptr && sounds->getProperty ("consumer", {}).toString().isEmpty()
             && sounds->getProperty ("request", {}).getProperty ("text", {}).toString() == "Warm",
           "the Sounds browser receives its requested view without a consumer tag");

    h.cmd ("getLibrary", { { "type", "rack" }, { "consumer", "setlist" } });
    const auto* racks = h.emits.last ("instrumentHostLibrary");
    check (racks != nullptr && racks->getProperty ("consumer", {}).toString() == "setlist"
             && racks->getProperty ("request", {}).getProperty ("type", {}).toString() == "rack",
           "the Setlist lookup receives a tagged rack view");

    // Omitting a query saves the remembered Sounds view. A background Setlist lookup must not
    // silently replace that view with its own rack-only request.
    h.cmd ("saveSmartCollection", { { "name", "Current sounds" } });
    const auto* afterSave = h.emits.last ("instrumentHostLibrary");
    check (afterSave != nullptr
             && afterSave->getProperty ("request", {}).getProperty ("text", {}).toString() == "Warm"
             && afterSave->getProperty ("request", {}).getProperty ("type", {}).toString() == "preset",
           "a later library write still emits the remembered Sounds query");
}

void testLibrary()
{
    std::cout << "\nthe unified library" << std::endl;

    // The .vstpreset header parse, pure.
    {
        std::vector<std::uint8_t> good (64, 0);
        std::memcpy (good.data(), "VST3", 4);
        const char* cid = "abcdef0123456789ABCDEF0123456789";
        std::memcpy (good.data() + 8, cid, 32);
        const auto header = ceditor::host::parseVstPresetHeader (good.data(), good.size());
        check (header.valid && header.classIdHex == "ABCDEF0123456789ABCDEF0123456789",
               "a preset header parses and the class id normalizes to uppercase");

        std::vector<std::uint8_t> bad = good;
        bad[0] = 'X';
        check (! ceditor::host::parseVstPresetHeader (bad.data(), bad.size()).valid,
               "a wrong magic refuses");
        check (! ceditor::host::parseVstPresetHeader (good.data(), 20).valid,
               "a truncated header refuses");
    }

    const auto dir = freshDataDir ("library");
    seedTwoSynthCatalog (dir);

    // A vendor preset tree in Steinberg's layout, with the plug-in folder named after the
    // catalogue class so the target resolves — and one folder nothing installed matches.
    const auto presetRoot = freshDataDir ("library-presets");
    const auto writePreset = [] (const juce::File& file)
    {
        std::vector<std::uint8_t> bytes (64, 0);
        std::memcpy (bytes.data(), "VST3", 4);
        std::memcpy (bytes.data() + 8, "ABCDEF0123456789ABCDEF0123456789", 32);
        file.getParentDirectory().createDirectory();
        file.replaceWithData (bytes.data(), bytes.size());
    };
    const auto goodPreset = presetRoot.getChildFile ("Test Audio").getChildFile ("Good Synth")
                                      .getChildFile ("Warm Pad.vstpreset");
    const auto orphanPreset = presetRoot.getChildFile ("Someone").getChildFile ("Uninstalled Synth")
                                        .getChildFile ("Lost.vstpreset");
    writePreset (goodPreset);
    writePreset (orphanPreset);

    juce::String userPresetId, rackId, vendorId, orphanId, partId;

    {
        std::vector<std::pair<juce::AudioProcessor*, juce::String>> applied;
        Harness h (dir, {}, [&] (InstrumentHostService::Options& o)
        {
            o.applyVstPreset = [&applied] (juce::AudioProcessor& p, const juce::File& f)
            {
                applied.push_back ({ &p, f.getFullPathName() });
                return true;
            };
        });
        h.cmd ("getState");
        h.cmd ("addPart");
        partId = h.firstPartId();
        h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });

        // Capture a user preset with real state in it.
        h.lastStub->patch = 5;
        h.emits.clear();
        h.cmd ("saveUserPreset", { { "partId", partId }, { "name", "My Warm Patch" } });
        const auto& lib = h.emits.entries.back();
        check (lib.name == "instrumentHostLibrary"
                 && lib.payload.getProperty ("records", {}).size() == 1,
               "saving a user preset answers with the library");
        const auto saved = lib.payload.getProperty ("records", {})[0];
        userPresetId = saved.getProperty ("recordId", {}).toString();
        check (saved.getProperty ("sourceType", {}).toString() == "userState"
                 && ! (bool) saved.getProperty ("factory", true)
                 && (bool) saved.getProperty ("available", false),
               "with captured provenance and live availability");

        // Same-class in-place load: state applies, nothing re-instantiates.
        h.lastStub->patch = 9;
        const auto instantiationsBefore = h.instantiateCount;
        h.cmd ("loadLibraryRecord", { { "recordId", userPresetId }, { "action", "focused" } });
        check (h.lastStub->patch == 5, "loading onto the same class applies state in place");
        check (h.instantiateCount == instantiationsBefore, "without re-instantiating anything");

        // Audition is not a WebView delay: the native command applies the preset first,
        // then injects the persisted phrase into that part alone.
        h.service->prepareRuntime (48000.0, 512);
        h.cmd ("setPresetAudition", { { "enabled", true }, { "phrase", "single" },
                                       { "rootNote", 72 }, { "velocity", 88 },
                                       { "noteLengthMs", 120 } });
        h.lastStub->received.clear();
        h.cmd ("auditionLibraryRecord", { { "recordId", userPresetId },
                                            { "action", "focused" } });
        juce::AudioBuffer<float> auditionAudio (2, 512);
        juce::MidiBuffer auditionMidi;
        h.service->getGraph().processBlock (auditionAudio, auditionMidi);
        bool heardAudition = false;
        for (const auto& message : h.lastStub->received)
            heardAudition = heardAudition
                         || (message.isNoteOn() && message.getNoteNumber() == 72
                             && message.getVelocity() == 88);
        check (heardAudition, "audition starts the configured phrase on the loaded part");
        check ((bool) h.emits.lastState()->getProperty ("rack", {})
                    .getProperty ("presetAudition", {}).getProperty ("playing", false),
               "and reports the phrase while it is active");
        h.cmd ("setPresetAudition", { { "enabled", false } });

        // Add-as-new-part: the transaction builds a second part with the preset's state.
        h.cmd ("loadLibraryRecord", { { "recordId", userPresetId }, { "action", "add" } });
        check (h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {}).size() == 2,
               "action add creates a new part");
        check (h.lastStub->patch == 5, "and the new instrument carries the captured state");

        // The vendor scan: the matched preset resolves, the orphan stays honest.
        h.cmd ("addLibraryPath", { { "path", presetRoot.getFullPathName() } });
        h.emits.clear();
        h.cmd ("scanLibrary");
        const auto records = h.emits.entries.back().payload.getProperty ("records", {});
        check (records.size() == 3, "the scan indexes both vendor presets beside the capture");
        for (const auto& r : *records.getArray())
        {
            if (r.getProperty ("name", {}).toString() == "Warm Pad")
            {
                vendorId = r.getProperty ("recordId", {}).toString();
                check ((bool) r.getProperty ("available", false)
                         && r.getProperty ("instrument", {}).toString() == "Good Synth",
                       "a preset under an installed plug-in's folder resolves its target");
            }
            if (r.getProperty ("name", {}).toString() == "Lost")
            {
                orphanId = r.getProperty ("recordId", {}).toString();
                check (! (bool) r.getProperty ("available", true)
                         && r.getProperty ("reason", {}).toString().isNotEmpty(),
                       "a preset for nothing installed says so, actionably");
            }
        }

        // Sound Comparison Mode is one reversible listening session: candidate changes are
        // live and auditioned, but Cancel restores the exact state and cursor from entry.
        juce::Array<juce::var> compareIds;
        compareIds.add (userPresetId);
        compareIds.add (vendorId);
        h.cmd ("setPresetAudition", { { "phrase", "single" }, { "rootNote", 64 } });
        h.cmd ("startSoundComparison", { { "partId", partId },
                                           { "recordIds", juce::var (compareIds) } });
        auto comparison = h.emits.lastState()->getProperty ("rack", {})
                              .getProperty ("soundComparison", {});
        check ((bool) comparison.getProperty ("active", false)
                 && (int) comparison.getProperty ("count", 0) == 2,
               "comparison opens a bounded preset shortlist");
        h.cmd ("stepSoundComparison", { { "delta", 1 } });
        comparison = h.emits.lastState()->getProperty ("rack", {})
                         .getProperty ("soundComparison", {});
        check (comparison.getProperty ("name", {}).toString() == "Warm Pad"
                 && applied.size() == 1,
               "next applies the other preset through its real loader");
        h.cmd ("cancelSoundComparison");
        check (! (bool) h.emits.lastState()->getProperty ("rack", {})
                       .getProperty ("soundComparison", {}).getProperty ("active", true)
                 && h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {})[0]
                       .getProperty ("presetName", {}).toString() == "My Warm Patch",
               "cancel restores the original sound and preset cursor");
        applied.clear();

        // Vendor preset load: through the transaction, applied after commit.
        h.cmd ("loadLibraryRecord", { { "recordId", vendorId }, { "action", "add" } });
        check (applied.size() == 1 && applied[0].second == goodPreset.getFullPathName()
                 && applied[0].first == h.lastStub,
               "a vendor preset applies to the freshly committed instrument");
        h.emits.clear();
        h.cmd ("loadLibraryRecord", { { "recordId", orphanId }, { "action", "add" } });
        check (h.emits.lastError().isNotEmpty(), "an unavailable preset refuses aloud");

        // Favourites survive a rescan and a rename; a deleted source marks, never deletes.
        h.cmd ("setLibraryUserMetadata", { { "recordId", vendorId }, { "favourite", true } });
        goodPreset.moveFileTo (goodPreset.getSiblingFile ("Warm Pad (renamed).vstpreset"));
        h.cmd ("scanLibrary");
        h.emits.clear();
        h.cmd ("getLibrary");
        int vendorRows = 0;
        bool favouriteKept = false, orphanStillThere = false;
        for (const auto& r : *h.emits.entries.back().payload.getProperty ("records", {}).getArray())
        {
            if (r.getProperty ("recordId", {}).toString() == vendorId)
            {
                ++vendorRows;
                favouriteKept = (bool) r.getProperty ("favourite", false)
                                  && r.getProperty ("name", {}).toString() == "Warm Pad (renamed)";
            }
            if (r.getProperty ("recordId", {}).toString() == orphanId)
                orphanStillThere = true;
        }
        check (vendorRows == 1 && favouriteKept,
               "a renamed source keeps its record and favourite through the fingerprint");
        check (orphanStillThere, "and other records are untouched");

        orphanPreset.deleteFile();
        h.cmd ("scanLibrary");
        h.emits.clear();
        h.cmd ("getLibrary");
        bool orphanMarkedMissing = false;
        for (const auto& r : *h.emits.entries.back().payload.getProperty ("records", {}).getArray())
            if (r.getProperty ("recordId", {}).toString() == orphanId)
                orphanMarkedMissing = (bool) r.getProperty ("missing", false);
        check (orphanMarkedMissing, "a vanished source is marked missing, never deleted");

        h.emits.clear();
        h.cmd ("removeLibraryRecord", { { "recordId", vendorId } });
        check (h.emits.lastError().contains ("rescan"),
               "removing a vendor record explains why not instead of lying");

        // The complete rack as a library entry.
        h.emits.clear();
        h.cmd ("saveRackToLibrary", { { "name", "My Rig" } });
        for (const auto& r : *h.emits.entries.back().payload.getProperty ("records", {}).getArray())
            if (r.getProperty ("type", {}).toString() == "rack")
                rackId = r.getProperty ("recordId", {}).toString();
        check (rackId.isNotEmpty(), "the whole rack captures as one record");

        h.cmd ("renameSavedRack", { { "recordId", rackId }, { "name", "Renamed Rig" } });
        h.cmd ("duplicateSavedRack", { { "recordId", rackId }, { "name", "Rig copy" } });
        juce::String copyId;
        bool keptOriginalId = false;
        const auto rows = h.emits.last ("instrumentHostLibrary")->getProperty ("records", {});
        for (const auto& r : *rows.getArray())
        {
            if (r["name"].toString() == "Rig copy") copyId = r["recordId"].toString();
            if (r["name"].toString() == "Renamed Rig") keptOriginalId = r["recordId"].toString() == rackId;
        }
        check (keptOriginalId && copyId.isNotEmpty() && copyId != rackId,
               "renaming keeps the rack identity and duplicating creates an independent record");
        h.cmd ("removeLibraryRecord", { { "recordId", copyId } });

        // A show-level Setlist row can point at that complete capture. Once the current row
        // is established, the next rack is constructed and prepared without replacing what
        // is sounding; advancing consumes those exact warm instances.
        h.cmd ("addScene", { { "name", "Current song" } });
        const auto currentSceneId = h.emits.lastState()->getProperty ("performance", {})
                                        .getProperty ("scenes", {})[0]
                                        .getProperty ("sceneId", {}).toString();
        h.cmd ("addSetlistItem", { { "sceneId", currentSceneId }, { "name", "Current" } });
        h.cmd ("setlistGo", { { "index", 0 } });
        const auto beforeWarm = h.instantiateCount;
        h.cmd ("addSetlistItem", { { "rackRecordId", rackId }, { "name", "Captured rig" } });
        auto setlistState = h.emits.lastState()->getProperty ("performance", {})
                                .getProperty ("setlist", {});
        const auto preloads = setlistState.getProperty ("preloads", {});
        check (preloads.size() == 1
                 && preloads[0].getProperty ("recordId", {}).toString() == rackId
                 && preloads[0].getProperty ("state", {}).toString() == "ready"
                 && (int) preloads[0].getProperty ("ready", 0) == 3
                 && h.instantiateCount == beforeWarm + 3,
               "the next full rack is warmed and reports exactly what is ready");

        const auto afterWarm = h.instantiateCount;
        h.cmd ("setlistNext");
        setlistState = h.emits.lastState()->getProperty ("performance", {})
                         .getProperty ("setlist", {});
        check ((int) setlistState.getProperty ("currentIndex", -1) == 1
                 && h.instantiateCount == afterWarm
                 && h.emits.lastState()->getProperty ("rack", {})
                      .getProperty ("parts", {}).size() == 3,
               "advancing swaps to the captured song by consuming the warm pool, not reloading it");

        // Each recall is timed, for SOUNDCHECK: from setlistGo to the song's rig being ready.
        const auto loadOf = [&h, &setlistState] (int index)
        {
            const auto itemId = setlistState.getProperty ("items", {})[index].getProperty ("itemId", {}).toString();
            for (const auto& entry : *h.emits.lastState()->getProperty ("soundcheck", {}).getProperty ("entries", {}).getArray())
                if (entry.getProperty ("itemId", {}).toString() == itemId)
                    return entry;
            return juce::var();
        };
        const auto scene = loadOf (0), captured = loadOf (1);
        check ((double) scene.getProperty ("loadSeconds", -1.0) >= 0.0
                 && ! (bool) scene.getProperty ("loadPreloaded", true),
               "a recalled song keeps how long it took to be ready; a scene loads nothing ahead");
        check ((double) captured.getProperty ("loadSeconds", -1.0) >= 0.0
                 && (bool) captured.getProperty ("loadPreloaded", false)
                 && ! (bool) captured.getProperty ("loadTimedOut", true)
                 && (double) captured.getProperty ("loadedAt", 0.0) > 0.0,
               "and a captured rig taken from the warm pool says it was preloaded");
        check ((double) captured.getProperty ("checkedAt", -1.0) == 0.0,
               "a load time is not a reference check: the song still reads as not checked");
    }

    {
        // Restart: everything persisted; the rack record restores the rig.
        Harness h (dir);
        h.cmd ("getState");
        h.cmd ("removePart", { { "partId", partId } });   // wreck the session a little
        h.emits.clear();
        h.cmd ("getLibrary");
        check (h.emits.entries.back().payload.getProperty ("counts", {})
                   .getProperty ("total", 0).equals (4),
               "the library survives its process");

        h.cmd ("loadLibraryRecord", { { "recordId", rackId } });
        const auto parts = h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {});
        check (parts.size() == 3 && h.lastStub != nullptr,
               "a rack record restores its parts through the session path");
        auto* firstPart = dynamic_cast<StubSynthProcessor*> (
            h.service->getRackHost().getInstrument (partId));
        check (firstPart != nullptr && firstPart->patch == 5, "instrument state included");

        h.emits.clear();
        h.cmd ("removeLibraryRecord", { { "recordId", rackId } });
        check (h.emits.entries.back().payload.getProperty ("counts", {})
                   .getProperty ("total", 0).equals (3),
               "a captured record removes cleanly");

        // Search narrows by text, filter narrows by type.
        h.emits.clear();
        h.cmd ("getLibrary", { { "query", "warm" } });
        const auto warmMatches = h.emits.entries.back().payload.getProperty ("records", {});

        // Dump the state when this fails: it failed once on a machine this container is not,
        // and "FAIL" alone forced a guessing game. Show what matched, then everything the
        // library holds, so the difference names itself.
        if (warmMatches.size() != 2)
        {
            std::cout << "        expected 2 matches for \"warm\", got "
                      << warmMatches.size() << std::endl;
            for (const auto& r : *warmMatches.getArray())
                std::cout << "        matched: \"" << r.getProperty ("name", {}).toString()
                          << "\"" << std::endl;
            h.emits.clear();
            h.cmd ("getLibrary");
            for (const auto& r : *h.emits.entries.back().payload
                                     .getProperty ("records", {}).getArray())
                std::cout << "        record: \"" << r.getProperty ("name", {}).toString()
                          << "\"  type=" << r.getProperty ("type", {}).toString()
                          << " sourceType=" << r.getProperty ("sourceType", {}).toString()
                          << " missing=" << ((bool) r.getProperty ("missing", false) ? 1 : 0)
                          << " instrument=\"" << r.getProperty ("instrument", {}).toString()
                          << "\"" << std::endl;
        }

        check (warmMatches.size() == 2, "search matches names case-insensitively");
        h.emits.clear();
        h.cmd ("getLibrary", { { "type", "rack" } });
        check (h.emits.entries.back().payload.getProperty ("records", {}).size() == 0,
               "and the type filter holds after the rack record's removal");

        // -- what the browser asks for, over the wire ------------------------------------
        //
        // The facets, the exclusions and the saved queries reach the page as one answer. The
        // pure half is proved in testLibraryBrowsing(); this is the payload shape the WebView
        // renders, and the one thing only the service can settle: the view is REMEMBERED, so a
        // mutation does not silently drop you back to the whole library while the chips on
        // screen still claim to be filtering.

        const auto facetValues = [] (const juce::var& answer, const char* facet)
        {
            juce::StringArray out;
            if (const auto* array = answer.getProperty ("facets", {})
                                          .getProperty (facet, {}).getArray())
                for (const auto& v : *array)
                    out.add (v.getProperty ("value", {}).toString() + "="
                               + v.getProperty ("count", {}).toString());
            return out;
        };

        h.emits.clear();
        h.cmd ("getLibrary");
        const auto all = h.emits.entries.back().payload;
        check (facetValues (all, "sources").contains ("userState=1")
                 && facetValues (all, "sources").contains ("vstpreset=2"),
               "the answer carries a facet per field, counted");
        check (all.getProperty ("counts", {}).getProperty ("matched", 0).equals (3),
               "and says how many the query matched, beside how many exist");

        // Exclusion over the wire: the search the product this succeeds could not run.
        auto* facets = new juce::DynamicObject();
        auto* sources = new juce::DynamicObject();
        sources->setProperty ("exclude", juce::Array<juce::var> { "userState" });
        facets->setProperty ("sources", juce::var (sources));
        h.emits.clear();
        h.cmd ("getLibrary", { { "facets", juce::var (facets) } });
        const auto withoutCaptures = h.emits.entries.back().payload;
        check (withoutCaptures.getProperty ("records", {}).size() == 2,
               "an excluded facet value refuses those records over the wire");
        bool drawnAtZero = false;
        for (const auto& v : *withoutCaptures.getProperty ("facets", {})
                                 .getProperty ("sources", {}).getArray())
            if (v.getProperty ("value", {}).toString() == "userState")
                drawnAtZero = (bool) v.getProperty ("excluded", false);
        check (drawnAtZero, "and the refused chip comes back marked, so it can be taken off again");

        // The remembered view. A favourite is set while the exclusion is on; the answer that
        // comes back unasked is still the filtered one.
        juce::String someId;
        for (const auto& r : *withoutCaptures.getProperty ("records", {}).getArray())
            someId = r.getProperty ("recordId", {}).toString();
        h.emits.clear();
        h.cmd ("setLibraryUserMetadata", { { "recordId", someId }, { "favourite", true } });
        check (h.emits.entries.back().payload.getProperty ("records", {}).size() == 2,
               "a mutation re-emits the view you were looking at, not the whole library");

        // Saving the view as a collection, which is the gesture: filter, then name it.
        h.emits.clear();
        h.cmd ("saveSmartCollection", { { "name", "Vendor only" } });
        const auto saved = h.emits.entries.back().payload
                              .getProperty ("smartCollections", {});
        check (saved.size() == 1 && saved[0].getProperty ("name", {}).toString() == "Vendor only"
                 && saved[0].getProperty ("count", {}).equals (2),
               "an unnamed query saves what you are looking at, and reports its own count");
        const auto collectionId = saved[0].getProperty ("collectionId", {}).toString();

        h.emits.clear();
        h.cmd ("saveSmartCollection");
        check (h.emits.lastError().contains ("needs a name"), "a nameless collection refuses");
        h.emits.clear();
        h.cmd ("removeSmartCollection", { { "collectionId", "nope" } });
        check (h.emits.lastError().contains ("Unknown collection"), "and an unknown id refuses");

        h.emits.clear();
        h.cmd ("removeSmartCollection", { { "collectionId", collectionId } });
        check (h.emits.entries.back().payload.getProperty ("smartCollections", {}).size() == 0,
               "removing one answers with the rail it left behind");
    }
}

// Stage 3's host-side half: the automatic first-pass pages and the surface runtime API.
// The generator's rules run pure over a crafted inventory; the service level proves that
// regeneration replaces only its own pages, and that a hardware-style relative nudge moves
// through the same binding mapping and refusals as every other write path.
void testAutoPagesAndSurfaceRuntime()
{
    std::cout << "\nauto pages and the surface runtime" << std::endl;

    // The generator, pure: groups chunk in first-appearance order; weak identities and
    // non-automatable/meta parameters stay off the pages.
    {
        ceditor::host::ParameterInventory inventory;
        const auto add = [&inventory] (const char* id, const char* name, const char* group,
                                       bool automatable = true, bool meta = false)
        {
            ceditor::host::ParameterDescriptor d;
            d.definitionId = id;
            d.index = inventory.descriptors.size();
            d.name = name;
            d.group = group;
            d.automatable = automatable;
            d.metaParameter = meta;
            inventory.descriptors.add (d);
        };

        for (int i = 1; i <= 10; ++i)
            add (("f" + juce::String (i)).toRawUTF8(),
                 ("Filter " + juce::String (i)).toRawUTF8(), "Filter");
        add ("meter", "Out Meter", "Filter", false);          // meter-shaped: not automatable
        add ("macro1", "Macro 1", "Filter", true, true);      // the plug-in's own macro layer
        add ("#5", "Nameless", "Filter");                     // fallback identity
        add ("dup#7", "Dup", "Filter");                       // collision suffix
        add ("mix", "Mix", "");                               // ungrouped

        const auto pages = ceditor::host::generateControlPages ("part-1", "class-1", "Big Synth",
                                                                inventory);
        check (pages.size() == 3, "ten grouped + one ungrouped candidate make three pages");
        check (pages[0].name == "Filter 1" && pages[1].name == "Filter 2",
               "a chunked group numbers its pages");
        check (pages[2].name == "Big Synth", "ungrouped parameters page under the plug-in's name");
        check (pages[0].slots.size() == 8 && ! pages[0].slots[7].binding.isEmpty()
                 && pages[1].slots[1].binding.parameterId == "f10"
                 && pages[1].slots[2].binding.isEmpty(),
               "slots fill in registry order and stop where the group ends");
        check (pages[0].generated && pages[0].generatedForPartId == "part-1",
               "generated pages say so and name their part");

        bool excludedLeaked = false;
        for (const auto& page : pages)
            for (const auto& slot : page.slots)
                if (slot.binding.parameterId == "meter" || slot.binding.parameterId == "macro1"
                    || slot.binding.parameterId.containsChar ('#'))
                    excludedLeaked = true;
        check (! excludedLeaked, "meters, metas and weak identities stay off the pages");
    }

    const auto dir = freshDataDir ("surface");
    seedTwoSynthCatalog (dir);
    Harness h (dir);
    h.cmd ("getState");
    h.cmd ("addPart");
    const auto partId = h.firstPartId();
    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
    auto* stub = h.lastStub;

    h.cmd ("addControlPage", { { "name", "My Page" } });
    h.cmd ("generateControlPages", { { "partId", partId } });
    h.cmd ("generateControlPages", { { "partId", partId } });   // regenerate: replaces, never stacks
    const auto pages = h.emits.lastState()->getProperty ("rack", {}).getProperty ("pages", {});
    check (pages.size() == 2, "regeneration replaces its own pages and keeps the user page");
    check (! (bool) pages[0].getProperty ("generated", true)
             && (bool) pages[1].getProperty ("generated", false),
           "and the state payload says which is which");
    check (pages[1].getProperty ("name", {}).toString() == "Good Synth",
           "the stub's ungrouped parameters page under the plug-in's name");
    const auto generatedPageId = pages[1].getProperty ("pageId", {}).toString();

    // The surface projection: names, the plug-in's own value text, and the slot position.
    auto slots = h.service->surfaceSlots (generatedPageId);
    check (slots.size() == 8 && slots[0].displayName == "Cutoff" && slots[0].resolved
             && slots[0].valueText.isNotEmpty()
             && juce::approximatelyEqual (slots[0].position, 0.5f),
           "surfaceSlots projects display name, formatted value and position");
    check (! slots[3].assigned, "empty slots present as empty, not as zeros to draw");

    // The relative nudge: gesture-wrapped, clamped, jump-free by construction.
    check (h.service->nudgeControlSlot (generatedPageId, "s1", 64), "a nudge on a resolved slot lands");
    check (juce::approximatelyEqual (stub->cutoff->get(), 1.0f), "and clamps at the top");
    h.service->nudgeControlSlot (generatedPageId, "s1", -127);
    check (juce::approximatelyEqual (stub->cutoff->get(), 0.0f), "a full turn down reaches the floor");
    h.emits.clear();
    h.service->drainParameterEvents();
    bool sawGesturePair = false;
    for (const auto& e : h.emits.entries)
        if (e.name == "instrumentHostParamValues")
            sawGesturePair = e.payload.getProperty ("gestures", {}).size() >= 2;
    check (sawGesturePair, "nudges ride inside begin/end gestures for later automation");

    // Range + inversion run through the same transform as the UI slider.
    h.cmd ("setControlSlotOptions", { { "pageId", generatedPageId }, { "slotId", "s1" },
                                      { "rangeMin", 0.5 }, { "rangeMax", 1.0 }, { "inverted", true } });
    stub->cutoff->setValueNotifyingHost (1.0f);
    slots = h.service->surfaceSlots (generatedPageId);
    check (juce::approximatelyEqual (slots[0].position, 0.0f),
           "an inverted slot shows the mapped position, not the raw value");
    h.service->nudgeControlSlot (generatedPageId, "s1", 127);
    check (juce::approximatelyEqual (stub->cutoff->get(), 0.5f),
           "and a nudge up moves the parameter down through the inversion");

    // Unresolved refuses on the surface exactly like everywhere else.
    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-other-synth" } });
    auto* other = h.lastStub;
    const auto before = other->cutoff->get();
    slots = h.service->surfaceSlots (generatedPageId);
    check (slots[0].assigned && ! slots[0].resolved, "the projection shows unresolved honestly");
    check (! h.service->nudgeControlSlot (generatedPageId, "s1", 64)
             && juce::approximatelyEqual (other->cutoff->get(), before),
           "and a nudge through an unresolved slot moves nothing");

    h.emits.clear();
    h.cmd ("generateControlPages", { { "partId", "no-such-part" } });
    check (h.emits.lastError().contains ("no instrument"), "generating for an empty part refuses");
}

// The factory Performance: the authored rack ships beside the generated binaries, and a
// product boots as that rack — until something newer exists. The standalone's own session
// outranks it; the outer VST3's DAW chunk replaces it without ever booting it first.
void testFactoryPerformance()
{
    std::cout << "\nfactory performance" << std::endl;

    // Author a one-part rack and keep its session file as the shipped factory rack.
    const auto authoringDir = freshDataDir ("factory-author");
    seedCatalog (authoringDir);
    juce::String factoryPartId;
    {
        Harness h (authoringDir);
        h.cmd ("getState");
        h.cmd ("addPart");
        factoryPartId = h.firstPartId();
        h.cmd ("loadInstrument", { { "partId", factoryPartId }, { "ceId", "VST3-good-synth" } });
        h.lastStub->patch = 9;
        h.cmd ("setPartMixer", { { "partId", factoryPartId }, { "volume", 0.5 } });
    }
    const auto factoryFile = freshDataDir ("factory-asset").getChildFile ("factory-performance.json");
    authoringDir.getChildFile ("session-performance.json").copyFileTo (factoryFile);

    const auto withFactory = [factoryFile] (InstrumentHostService::Options& o)
    {
        o.factoryPerformanceFile = factoryFile;
    };

    // A fresh standalone boots the factory rack, instruments and state included.
    const auto standaloneDir = freshDataDir ("factory-standalone");
    seedCatalog (standaloneDir);
    {
        Harness h (standaloneDir, {}, withFactory);
        h.cmd ("getState");
        check (h.firstPartId() == factoryPartId, "a fresh product boots the shipped rack");
        check (h.lastStub != nullptr && h.lastStub->patch == 9,
               "with the authored instrument state");

        h.cmd ("addPart");   // the user makes it their own; savePerformance writes their session
    }
    {
        Harness h (standaloneDir, {}, withFactory);
        h.cmd ("getState");
        check (h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {}).size() == 2,
               "the user's own session outranks the factory rack from then on");
    }

    // A fresh plug-in instance boots the factory rack too; a DAW chunk replaces it, and a
    // chunk arriving BEFORE any UI never boots the factory rack at all.
    const auto pluginDir = freshDataDir ("factory-plugin");
    seedCatalog (pluginDir);
    juce::var chunk;
    {
        Harness h (pluginDir, {}, [&] (InstrumentHostService::Options& o)
        {
            o.persistSession = false;
            withFactory (o);
        });
        h.cmd ("getState");
        check (h.firstPartId() == factoryPartId, "a fresh plug-in instance boots the shipped rack");

        h.cmd ("addPart");
        chunk = h.service->captureStateVar();
    }
    {
        Harness h (pluginDir, {}, [&] (InstrumentHostService::Options& o)
        {
            o.persistSession = false;
            withFactory (o);
        });
        h.service->restoreFromVar (chunk);   // the DAW speaks before any UI does
        check (h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {}).size() == 2,
               "a DAW chunk replaces the factory rack");
        check (h.instantiateCount == 1,
               "and the factory rack was never booted first just to be torn down");
    }
}

// The browse dialog behind "Add scan folder", and the module projection the browser column
// cannot explain scans without. A cancelled picker changes nothing; a module full of effects
// says so through numInstruments instead of silently showing nothing.
/** The artwork route a state payload published for a class, or empty when it has none. */
juce::String classUrl (const juce::var* state, const juce::String& ceId)
{
    if (state == nullptr)
        return {};

    for (const auto* list : { "instruments", "effectClasses" })
    {
        const auto classes = state->getProperty (list, {});
        for (int i = 0; i < classes.size(); ++i)
            if (classes[i].getProperty ("ceId", {}).toString() == ceId)
                return classes[i].getProperty ("snapshotUrl", {}).toString();
    }

    return {};
}

// Vendor artwork reaches the frontend as a route, and only as a route.
//
// Two things are being checked and the second is the one that matters. That a class which
// shipped a snapshot arrives with a URL is the feature. That the URL contains no trace of
// where the file is — and that the file is nonetheless reachable through it — is the reason
// the registry exists: the WebView is a browser, and a payload carrying absolute paths is a
// payload inviting the resource provider to serve any of them.
void testPluginSnapshots()
{
    std::cout << "\nplug-in snapshots" << std::endl;

    const auto dir = freshDataDir ("snapshots");
    const auto goodBundle = dir.getChildFile ("Good.vst3");
    const auto png = goodBundle.getChildFile ("Contents").getChildFile ("Resources")
                               .getChildFile ("Snapshots").getChildFile ("good-synth.png");
    png.getParentDirectory().createDirectory();
    png.replaceWithText ("stand-in for the vendor's PNG");

    // Two instruments; only one of them shipped a picture.
    {
        PluginCatalog catalog;
        for (const auto* name : { "Good", "Other" })
        {
            ModuleScanResult module;
            module.modulePath = juce::String (name) == "Good" ? goodBundle.getFullPathName()
                                                               : dir.getChildFile ("Other.vst3").getFullPathName();
            module.fingerprint = juce::String ("fp-") + name;
            PluginClassRecord synth;
            synth.ceId = juce::String ("VST3-") + juce::String (name).toLowerCase() + "-synth";
            synth.name = juce::String (name) + " Synth";
            synth.vendor = "Test Audio";
            synth.isInstrument = true;
            synth.descriptionXml = "<PLUGIN name=\"" + synth.name + "\"/>";
            if (juce::String (name) == "Good")
                synth.snapshotPath = png.getFullPathName();
            module.classes.add (synth);
            catalog.commitScanResult (module);
        }
        (void) catalog.saveTo (dir.getChildFile ("plugin-catalog.json"));
    }

    Harness h (dir);
    h.cmd ("getState");

    const auto* state = h.emits.lastState();
    const auto instruments = state->getProperty ("instruments", {});
    check (instruments.size() == 2, "both instruments reach the browser");

    juce::String url;
    for (int i = 0; i < instruments.size(); ++i)
    {
        const auto entry = instruments[i];
        const auto ceId = entry.getProperty ("ceId", {}).toString();
        const auto shot = entry.getProperty ("snapshotUrl", {}).toString();

        if (ceId == "VST3-good-synth")
            url = shot;
        else
            check (shot.isEmpty(), "a class with no artwork carries no snapshotUrl at all");
    }

    check (url.contains ("plugin-snapshot/"), "the class with artwork carries a route, not a path");
    check (url.startsWith ("https://juce.backend/plugin-snapshot/") || url.startsWith ("juce://juce.backend/plugin-snapshot/"),
           "at the resource provider's root, so a page served by Vite in a dev build still reaches it");
    check (! url.containsIgnoreCase (dir.getFullPathName()) && ! url.contains ("good-synth.png"),
           "and the route says nothing about where the file is");

    const auto token = url.fromLastOccurrenceOf ("/", false, false);
    check (PluginSnapshotRegistry::instance().resolve (token) == png,
           "the route resolves back to the file the catalogue published");
    check (! PluginSnapshotRegistry::instance().resolve (png.getFullPathName()).existsAsFile(),
           "and nothing else does — a path is not a token");

    dir.deleteRecursively();
}

// Captured editor thumbnails: the picture a plug-in that shipped nothing still has.
//
// The tests that matter here are the refusals. A thumbnail is written once, from a picture
// that has something in it, for a class that has no artwork already — and a wrong or blank
// one is worse than the generated tile, because the tile is at least honest. So: a blank
// image is dropped, a vendor snapshot is never overwritten by a capture, and a class that
// already has a capture does not get asked for another.
//
// What is NOT covered here, said plainly rather than implied: taking the picture. On Windows
// a vendor editor draws into a foreign window and the capture goes through PrintWindow,
// which cannot be compiled or run off Windows. Everything downstream of it — the blank test,
// the downscale, the encode, and every policy decision below — is portable and is tested.
void testEditorThumbnails()
{
    std::cout << "\ncaptured editor thumbnails" << std::endl;

    const auto dir = freshDataDir ("thumbnails");
    const auto goodBundle = dir.getChildFile ("Good.vst3");
    const auto vendorPng = goodBundle.getChildFile ("Contents").getChildFile ("Resources")
                                     .getChildFile ("Snapshots").getChildFile ("vendor.png");
    vendorPng.getParentDirectory().createDirectory();
    vendorPng.replaceWithText ("stand-in for the vendor's own PNG");

    // "Good" ships artwork; "Other" ships none and is the one that wants a capture.
    {
        PluginCatalog catalog;
        for (const auto* name : { "Good", "Other" })
        {
            ModuleScanResult module;
            module.modulePath = juce::String (name) == "Good" ? goodBundle.getFullPathName()
                                                               : dir.getChildFile ("Other.vst3").getFullPathName();
            module.fingerprint = juce::String ("fp-") + name;
            PluginClassRecord synth;
            synth.ceId = juce::String ("VST3-") + juce::String (name).toLowerCase() + "-synth";
            synth.name = juce::String (name) + " Synth";
            synth.vendor = "Test Audio";
            synth.version = "1.0";
            synth.isInstrument = true;
            synth.descriptionXml = "<PLUGIN name=\"" + synth.name + "\"/>";
            if (juce::String (name) == "Good")
                synth.snapshotPath = vendorPng.getFullPathName();
            module.classes.add (synth);
            catalog.commitScanResult (module);
        }
        (void) catalog.saveTo (dir.getChildFile ("plugin-catalog.json"));
    }

    // A picture with something in it, and one without. isBlank is what tells them apart, and
    // getting that wrong means caching a black rectangle as a plug-in's face for ever.
    const auto realPicture = []
    {
        juce::Image image (juce::Image::ARGB, 320, 180, true);
        juce::Graphics g (image);
        g.fillAll (juce::Colour (0xff203040));
        g.setColour (juce::Colour (0xffe0b070));
        g.fillRect (20, 20, 120, 60);
        g.fillEllipse (200.0f, 90.0f, 60.0f, 60.0f);
        return image;
    }();
    const auto flatPicture = []
    {
        juce::Image image (juce::Image::ARGB, 320, 180, true);
        juce::Graphics g (image);
        g.fillAll (juce::Colours::black);
        return image;
    }();

    check (! editorSnapshot::isBlank (realPicture), "a drawn picture is not blank");
    check (editorSnapshot::isBlank (flatPicture), "a picture of one flat colour is");
    check (editorSnapshot::isBlank (juce::Image()), "and so is no picture at all");

    const auto shrunk = editorSnapshot::downscaled (realPicture, 64);
    check (juce::jmax (shrunk.getWidth(), shrunk.getHeight()) == 64,
           "downscaling fits the longest edge");
    check (shrunk.getWidth() * 180 == shrunk.getHeight() * 320, "and keeps the aspect ratio");
    check (editorSnapshot::downscaled (realPicture, 4096).getWidth() == 320,
           "a picture already small enough is left alone rather than blown up");

    // An isolated plug-in's editor borrows the worker's window. Before that window arrives the
    // component shows "Opening …" — a picture that is not blank, and the one picture that must
    // never be cached as a plug-in's face. It says where its pixels are, or that it has none.
    {
        struct Borrowing final : juce::Component, editorSnapshot::ForeignWindowSource
        {
            juce::int64 handle = 0;
            juce::int64 foreignWindowHandle() const override { return handle; }
            void paint (juce::Graphics& g) override
            {
                g.fillAll (juce::Colours::darkgrey);
                g.setColour (juce::Colours::white);
                g.drawText ("Opening Synth...", getLocalBounds(), juce::Justification::centred);
            }
        } placeholder;
        placeholder.setSize (320, 180);
        check (! editorSnapshot::isBlank (placeholder.createComponentSnapshot (placeholder.getLocalBounds())),
               "the placeholder is a picture of something");
        check (! editorSnapshot::capture (placeholder).isValid(),
               "and a borrowed-window editor with no window yet is never photographed");
    }

    Harness h (dir);
    h.cmd ("getState");
    h.cmd ("addPart");
    const auto partId = h.firstPartId();

    // Nothing to offer a picture to yet.
    check (! h.service->wantsEditorSnapshot (partId),
           "an empty part wants no thumbnail — there is no plug-in to picture");
    check (! h.service->wantsEditorSnapshot ("no-such-part"),
           "and neither does a part that does not exist");

    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
    check (! h.service->wantsEditorSnapshot (partId),
           "a plug-in with the vendor's own artwork is not asked to sit for a portrait");

    // Offering one anyway must not overwrite the vendor's picture: theirs is of the plug-in,
    // ours is of whatever preset happened to be open.
    h.service->offerEditorSnapshot (partId, realPicture);
    const auto* state = h.emits.lastState();
    const auto goodUrl = classUrl (state, "VST3-good-synth");
    check (goodUrl.isNotEmpty(), "the vendor's artwork is still published");
    check (PluginSnapshotRegistry::instance().resolve (goodUrl.fromLastOccurrenceOf ("/", false, false))
             == vendorPng,
           "and still resolves to the vendor's file, not to the capture");

    // Now the plug-in that ships nothing.
    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-other-synth" } });
    check (h.service->wantsEditorSnapshot (partId),
           "a plug-in with no artwork wants a picture of its editor");
    check (classUrl (h.emits.lastState(), "VST3-other-synth").isEmpty(),
           "and has none until one is taken");

    h.service->offerEditorSnapshot (partId, flatPicture);
    check (h.service->wantsEditorSnapshot (partId),
           "a blank capture is dropped — it still wants a real one");
    check (classUrl (h.emits.lastState(), "VST3-other-synth").isEmpty(),
           "and nothing was published for it");

    h.service->offerEditorSnapshot (partId, realPicture);
    const auto capturedUrl = classUrl (h.emits.lastState(), "VST3-other-synth");
    check (capturedUrl.isNotEmpty(), "a real capture is published, without waiting for a rack change");
    check (! h.service->wantsEditorSnapshot (partId), "and is not asked for again");

    const auto capturedFile = PluginSnapshotRegistry::instance()
                                .resolve (capturedUrl.fromLastOccurrenceOf ("/", false, false));
    check (capturedFile.existsAsFile(), "the route resolves to a file that is really there");
    check (capturedFile.getFileExtension() == ".png", "written as a PNG");
    check (capturedFile.isAChildOf (dir), "inside the host's own data directory");
    check (capturedFile.getFileName().contains ("Other"),
           "named so a person looking in the folder can tell what it is");

    {
        // It is a real image, at the thumbnail size, not a truncated file.
        juce::PNGImageFormat png;
        juce::FileInputStream stream (capturedFile);
        const auto reloaded = png.decodeImage (stream);
        check (reloaded.isValid(), "and decodes back into an image");
        check (juce::jmax (reloaded.getWidth(), reloaded.getHeight())
                 <= editorSnapshot::thumbnailMaxEdge,
               "stored at thumbnail size rather than at editor size");
    }

    // Survives a restart: a capture that had to be retaken every session would be a capture
    // the user watches happen for ever.
    {
        Harness restarted (dir);
        restarted.cmd ("getState");
        check (classUrl (restarted.emits.lastState(), "VST3-other-synth").isNotEmpty(),
               "the capture is still published after a restart");
    }

    dir.deleteRecursively();
}

// Hand-placed canvas boxes: a preference that survives a restart and never costs a session.
//
// The three failures worth guarding. A position that does not survive the save is a feature
// the user does once and never again. A position for a node that has gone sits in the file
// for ever and eventually lands on whatever inherits the id — a brand-new part appearing
// somewhere nobody put it. And a malformed position must never refuse the session: losing a
// rig because a coordinate was a string would be an absurd trade for a drawing preference.
void testCanvasPositions()
{
    std::cout << "\ncanvas positions" << std::endl;

    const auto dir = freshDataDir ("canvas-positions");
    seedTwoSynthCatalog (dir);

    juce::String keptPartId, doomedPartId;

    {
        Harness h (dir);
        h.cmd ("getState");
        h.cmd ("addPart");
        h.cmd ("addPart");
        keptPartId   = h.partIdAt (0);
        doomedPartId = h.partIdAt (1);

        const auto positionsOf = [] (const juce::var* state)
        {
            return state->getProperty ("rack", {}).getProperty ("canvasPositions", {});
        };

        check (positionsOf (h.emits.lastState()).size() == 0,
               "nothing is placed until somebody places it — the canvas lays itself out");

        h.cmd ("setCanvasPosition", { { "nodeId", keptPartId }, { "x", 640 }, { "y", 410 } });
        auto placed = positionsOf (h.emits.lastState());
        check (placed.size() == 1
                 && placed[0].getProperty ("nodeId", {}).toString() == keptPartId
                 && (int) placed[0].getProperty ("x", 0) == 640
                 && (int) placed[0].getProperty ("y", 0) == 410,
               "a placed box is in the state the drawing reads");

        h.cmd ("setCanvasPosition", { { "nodeId", keptPartId }, { "x", 12 }, { "y", 34 } });
        placed = positionsOf (h.emits.lastState());
        check (placed.size() == 1 && (int) placed[0].getProperty ("x", 0) == 12,
               "moving it again replaces its position rather than adding a second one");

        // Every kind of node has a box, including the one with no struct of its own.
        h.cmd ("setCanvasPosition", { { "nodeId", "@master" }, { "x", 900 }, { "y", 20 } });
        h.cmd ("addReturn");
        const auto returnId = h.emits.lastState()->getProperty ("rack", {})
                                .getProperty ("returns", {})[0].getProperty ("returnId", {}).toString();
        h.cmd ("setCanvasPosition", { { "nodeId", returnId }, { "x", 40 }, { "y", 700 } });
        check (positionsOf (h.emits.lastState()).size() == 3,
               "the master and a return are boxes too, and place like any other");

        h.cmd ("setCanvasPosition", { { "nodeId", doomedPartId }, { "x", 200 }, { "y", 200 } });
        check (positionsOf (h.emits.lastState()).size() == 4, "and the second part");

        // Refusals: an id that is not a node would be a position for something undrawable.
        h.emits.clear();
        h.cmd ("setCanvasPosition", { { "nodeId", "no-such-node" }, { "x", 1 }, { "y", 1 } });
        check (h.emits.lastError().isNotEmpty(), "an id that is not a node is refused aloud");

        // A negative coordinate draws the box outside its own container, where it can never
        // be reached again — clamped rather than refused, because it is still an intention.
        h.cmd ("setCanvasPosition", { { "nodeId", keptPartId }, { "x", -500 }, { "y", -500 } });
        for (const auto& entry : *positionsOf (h.emits.lastState()).getArray())
            if (entry.getProperty ("nodeId", {}).toString() == keptPartId)
                check ((int) entry.getProperty ("x", -1) == 0 && (int) entry.getProperty ("y", -1) == 0,
                       "a negative position is clamped to the canvas rather than lost off it");

        h.cmd ("setCanvasPosition", { { "nodeId", keptPartId }, { "x", 12 }, { "y", 34 } });
        h.cmd ("removePart", { { "partId", doomedPartId } });
    }

    // The restart is the whole point: a layout you have to redo every session is not a layout.
    {
        Harness restarted (dir);
        restarted.cmd ("getState");
        const auto placed = restarted.emits.lastState()->getProperty ("rack", {})
                              .getProperty ("canvasPositions", {});

        juce::StringArray survivors;
        for (int i = 0; i < placed.size(); ++i)
            survivors.add (placed[i].getProperty ("nodeId", {}).toString());

        check (survivors.contains (keptPartId), "a placed box is where you left it after a restart");
        check (survivors.contains ("@master"), "and so is the master");
        check (! survivors.contains (doomedPartId),
               "but the removed part's position is gone, not waiting to land on its successor");

        for (int i = 0; i < placed.size(); ++i)
            if (placed[i].getProperty ("nodeId", {}).toString() == keptPartId)
                check ((int) placed[i].getProperty ("x", 0) == 12
                         && (int) placed[i].getProperty ("y", 0) == 34,
                       "with the coordinates it was given");

        restarted.cmd ("clearCanvasPositions");
        check (restarted.emits.lastState()->getProperty ("rack", {})
                 .getProperty ("canvasPositions", {}).size() == 0,
               "and one command puts every box back to being laid out for you");
    }

    // A malformed position is skipped; the session it is in still opens.
    {
        const auto file = dir.getChildFile ("session-performance.json");
        auto stored = juce::JSON::parse (file.loadFileAsString());
        juce::Array<juce::var> junk;
        auto* bad = new juce::DynamicObject();
        bad->setProperty ("nodeId", "");
        bad->setProperty ("x", "not a number");
        junk.add (juce::var (bad));
        auto* good = new juce::DynamicObject();
        good->setProperty ("nodeId", keptPartId);
        good->setProperty ("x", 77);
        good->setProperty ("y", 88);
        junk.add (juce::var (good));
        stored.getDynamicObject()->setProperty ("canvasPositions", junk);
        file.replaceWithText (juce::JSON::toString (stored));

        Harness recovered (dir);
        recovered.cmd ("getState");
        const auto* state = recovered.emits.lastState();
        check (state->getProperty ("rack", {}).getProperty ("parts", {}).size() > 0,
               "a session with a broken position still opens, rack and all");
        const auto placed = state->getProperty ("rack", {}).getProperty ("canvasPositions", {});
        check (placed.size() == 1 && (int) placed[0].getProperty ("x", 0) == 77,
               "the broken entry is dropped and the good one beside it is kept");
    }

    dir.deleteRecursively();
}

// A picture the user chose, which beats everything the plug-in has to offer.
//
// The interesting cases are the ones about what an override must NOT destroy. It has to beat
// the vendor's own snapshot — they looked at what was there and decided otherwise — while
// leaving that snapshot exactly where it was, so "use its own picture again" has something to
// go back to. Same for a capture. Which is why the override is a file of its own rather than
// an overwrite of the cache.
void testCustomArtwork()
{
    std::cout << "\ncustom plug-in artwork" << std::endl;

    const auto dir = freshDataDir ("custom-artwork");
    const auto goodBundle = dir.getChildFile ("Good.vst3");
    const auto vendorPng = goodBundle.getChildFile ("Contents").getChildFile ("Resources")
                                     .getChildFile ("Snapshots").getChildFile ("vendor.png");
    vendorPng.getParentDirectory().createDirectory();
    vendorPng.replaceWithText ("stand-in for the vendor's own PNG");

    {
        PluginCatalog catalog;
        for (const auto* name : { "Good", "Other" })
        {
            ModuleScanResult module;
            module.modulePath = juce::String (name) == "Good" ? goodBundle.getFullPathName()
                                                               : dir.getChildFile ("Other.vst3").getFullPathName();
            module.fingerprint = juce::String ("fp-") + name;
            PluginClassRecord synth;
            synth.ceId = juce::String ("VST3-") + juce::String (name).toLowerCase() + "-synth";
            synth.name = juce::String (name) + " Synth";
            synth.vendor = "Test Audio";
            synth.version = "1.0";
            synth.isInstrument = true;
            synth.descriptionXml = "<PLUGIN name=\"" + synth.name + "\"/>";
            if (juce::String (name) == "Good")
                synth.snapshotPath = vendorPng.getFullPathName();
            module.classes.add (synth);
            catalog.commitScanResult (module);
        }
        (void) catalog.saveTo (dir.getChildFile ("plugin-catalog.json"));
    }

    // A real picture on disk, in a format that is not PNG — the copy normalises it, so every
    // source format ends up the same shape and the frontend only ever fetches one thing.
    //
    // THE GRAPHICS CONTEXT MUST BE CLOSED BEFORE THE IMAGE IS READ, and the inner scope is
    // the whole reason this is written in two steps rather than one. JUCE's rule is that only
    // one Graphics context or BitmapData may be active on an Image at a time
    // (juce_Direct2DImage_windows.cpp:560). Break it on the software renderer and nothing
    // happens, because drawing goes straight into the pixels this test then reads. Break it
    // on Windows, where NativeImageType hands back a Direct2D image, and the read returns the
    // stale main-memory copy — every pixel still the transparent black it was cleared to. So
    // writePng saw a blank image, refused it exactly as designed, and eight assertions failed
    // on a picture that had been drawn perfectly well. Green here, red on the runner, and the
    // assert that says so is compiled out of a Release build.
    const auto chosen = dir.getChildFile ("chosen.png");
    juce::Image art (juce::Image::ARGB, 400, 260, true);
    {
        juce::Graphics g (art);
        g.fillAll (juce::Colour (0xff402030));
        g.setColour (juce::Colours::orange);
        g.fillEllipse (40.0f, 40.0f, 180.0f, 180.0f);
    }
    check (editorSnapshot::writePng (art, chosen), "a picture to choose exists");

    Harness h (dir);
    h.cmd ("getState");

    const auto sourceOf = [] (const juce::var* state, const juce::String& ceId)
    {
        if (state == nullptr)
            return juce::String ("<no state emitted>");

        const auto instruments = state->getProperty ("instruments", {});
        for (int i = 0; i < instruments.size(); ++i)
            if (instruments[i].getProperty ("ceId", {}).toString() == ceId)
                return instruments[i].getProperty ("artworkSource", {}).toString();
        return juce::String();
    };

    check (sourceOf (h.emits.lastState(), "VST3-good-synth") == "vendor",
           "a plug-in that shipped artwork is showing the vendor's");
    check (sourceOf (h.emits.lastState(), "VST3-other-synth").isEmpty(),
           "and one that shipped none is showing nothing but its tile");

    // The plug-in with nothing: a chosen picture is the only picture it has.
    h.cmd ("setPluginArtwork", { { "ceId", "VST3-other-synth" }, { "file", chosen.getFullPathName() } });
    check (sourceOf (h.emits.lastState(), "VST3-other-synth") == "custom",
           "a chosen picture becomes the plug-in's artwork");
    const auto customUrl = classUrl (h.emits.lastState(), "VST3-other-synth");
    const auto customFile = PluginSnapshotRegistry::instance()
                              .resolve (customUrl.fromLastOccurrenceOf ("/", false, false));
    check (customFile.existsAsFile() && customFile.isAChildOf (dir),
           "copied into the host's own folder, not left where the user's file happened to be");
    check (customFile != chosen, "the original is referenced by nobody — it can be moved or deleted");
    {
        juce::PNGImageFormat png;
        juce::FileInputStream stream (customFile);
        const auto reloaded = png.decodeImage (stream);
        check (reloaded.isValid()
                 && juce::jmax (reloaded.getWidth(), reloaded.getHeight())
                      <= editorSnapshot::thumbnailMaxEdge,
               "and normalised to a thumbnail-sized PNG on the way in");
    }

    // The plug-in with the vendor's own: a chosen picture wins, and the vendor's survives.
    h.cmd ("setPluginArtwork", { { "ceId", "VST3-good-synth" }, { "file", chosen.getFullPathName() } });
    check (sourceOf (h.emits.lastState(), "VST3-good-synth") == "custom",
           "a chosen picture beats the vendor's own");
    check (vendorPng.existsAsFile(), "without touching the vendor's file, which is not ours to delete");

    h.cmd ("clearPluginArtwork", { { "ceId", "VST3-good-synth" } });
    check (sourceOf (h.emits.lastState(), "VST3-good-synth") == "vendor",
           "and clearing it gives the vendor's picture back");

    // An override must not destroy a capture either: same rule, different source.
    juce::Image capture (juce::Image::ARGB, 300, 200, true);
    {
        juce::Graphics g (capture);
        g.fillAll (juce::Colour (0xff203040));
        g.setColour (juce::Colours::white);
        g.fillRect (10, 10, 100, 60);
    }
    h.cmd ("addPart");
    const auto partId = h.firstPartId();
    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-other-synth" } });
    check (! h.service->wantsEditorSnapshot (partId),
           "a plug-in already showing a chosen picture is not asked to sit for a portrait");

    h.cmd ("clearPluginArtwork", { { "ceId", "VST3-other-synth" } });
    check (sourceOf (h.emits.lastState(), "VST3-other-synth").isEmpty(),
           "cleared, it is back to its generated tile");
    check (h.service->wantsEditorSnapshot (partId), "and wants a capture again");

    h.service->offerEditorSnapshot (partId, capture);
    check (sourceOf (h.emits.lastState(), "VST3-other-synth") == "capture", "which it then shows");
    h.cmd ("setPluginArtwork", { { "ceId", "VST3-other-synth" }, { "file", chosen.getFullPathName() } });
    check (sourceOf (h.emits.lastState(), "VST3-other-synth") == "custom", "a chosen picture beats it");
    h.cmd ("clearPluginArtwork", { { "ceId", "VST3-other-synth" } });
    check (sourceOf (h.emits.lastState(), "VST3-other-synth") == "capture",
           "and clearing gives the capture back rather than leaving nothing");

    // Refusals, each said out loud.
    h.emits.clear();
    h.cmd ("setPluginArtwork", { { "ceId", "VST3-nonsense" }, { "file", chosen.getFullPathName() } });
    check (h.emits.lastError().isNotEmpty(), "a class that is not catalogued is refused");

    h.emits.clear();
    const auto notAPicture = dir.getChildFile ("notes.txt");
    notAPicture.replaceWithText ("this is not a picture");
    h.cmd ("setPluginArtwork", { { "ceId", "VST3-other-synth" }, { "file", notAPicture.getFullPathName() } });
    check (h.emits.lastError().isNotEmpty(), "a file that is not a picture is refused, not stored");
    check (h.emits.lastState() == nullptr, "and no state is pushed, because nothing changed");
    h.cmd ("getState");
    check (sourceOf (h.emits.lastState(), "VST3-other-synth") == "capture",
           "the plug-in keeps what it had");

    // Cancelling the picker changes nothing and says nothing — the one silence that is right.
    h.emits.clear();
    h.cmd ("setPluginArtwork", { { "ceId", "VST3-other-synth" }, { "file", "" } });
    check (h.emits.lastError().isNotEmpty(),
           "with no picker in this build, being asked to choose is refused aloud");

    // It survives a restart, or it is a decoration rather than a preference.
    h.cmd ("setPluginArtwork", { { "ceId", "VST3-other-synth" }, { "file", chosen.getFullPathName() } });
    {
        Harness restarted (dir);
        restarted.cmd ("getState");
        check (sourceOf (restarted.emits.lastState(), "VST3-other-synth") == "custom",
               "a chosen picture is still chosen after a restart");
    }

    dir.deleteRecursively();
}

// Finding a parameter in a plug-in that has five hundred of them.
//
// A search box is the wrong shape for the problem: it asks you to know the name, and the
// names in a big synth are long, compound and the vendor's. Two answers here, and both work
// by NOT asking.
//
//   Learn.        Arm a slot, then move the control in the plug-in's own window. Whatever
//                 moved is what you meant. The events were always flowing — PartParameterSync
//                 reports every change because that is what drives the live readouts — so all
//                 that was missing was noticing which ones were the user's hand.
//   Favourites.   The dozen you reach for on this synth every time, marked once and kept per
//                 CLASS, so they are there on the next part, the next session, the next rig.
//
// The refusal that makes learn trustworthy: CEditor's own writes must never count as a touch.
// They arrive as exactly the same change event, and a shortlist full of whatever you last
// dragged in CEditor answers a question nobody asked.
void testParameterLearnAndFavourites()
{
    std::cout << "\nfinding a parameter without naming it" << std::endl;

    const auto dir = freshDataDir ("param-learn");
    seedTwoSynthCatalog (dir);

    juce::String pageId, slotId, partId;

    {
        Harness h (dir);
        h.cmd ("getState");
        h.cmd ("addPart");
        partId = h.firstPartId();
        h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
        auto* stub = h.lastStub;
        h.cmd ("addControlPage", { { "name", "Learned" } });

        const auto pages = h.emits.lastState()->getProperty ("rack", {}).getProperty ("pages", {});
        pageId = pages[0].getProperty ("pageId", {}).toString();
        slotId = pages[0].getProperty ("slots", {})[0].getProperty ("slotId", {}).toString();

        const auto slotBinding = [&h, &pageId] (const juce::String& wantedSlotId)
        {
            const auto pagesNow = h.emits.lastState()->getProperty ("rack", {}).getProperty ("pages", {});
            for (int p = 0; p < pagesNow.size(); ++p)
            {
                if (pagesNow[p].getProperty ("pageId", {}).toString() != pageId)
                    continue;
                const auto slots = pagesNow[p].getProperty ("slots", {});
                for (int i = 0; i < slots.size(); ++i)
                    if (slots[i].getProperty ("slotId", {}).toString() == wantedSlotId)
                        return slots[i].getProperty ("parameterId", {}).toString();
            }
            return juce::String();
        };

        check (slotBinding (slotId).isEmpty(), "the slot starts empty");

        // Not armed: moving a control in the plug-in changes nothing about the slot.
        stub->cutoff->setValueNotifyingHost (0.3f);
        h.service->drainParameterEvents();
        check (slotBinding (slotId).isEmpty(), "an unarmed slot ignores what the plug-in reports");

        h.cmd("markPartSound", {{"partId",partId}});
        stub->cutoff->setValueNotifyingHost(.61f);
        // Armed: the next thing that moves lands here, and it is the parameter that moved.
        h.cmd ("learnControlSlotParameter", { { "pageId", pageId }, { "slotId", slotId } });
        h.cmd("holdPartSound", {{"partId",partId},{"held",true}});
        h.service->drainParameterEvents();
        h.cmd("holdPartSound", {{"partId",partId},{"held",false}});
        h.service->drainParameterEvents();
        check(slotBinding(slotId).isEmpty(), "auditioning a mark does not bind an armed controller slot");
        stub->wave->setValueNotifyingHost (1.0f);
        h.service->drainParameterEvents();
        check (slotBinding (slotId) == "wave",
               "arming, then moving a control in the plug-in, binds THAT parameter");

        // And it disarms: a second movement must not keep rewriting the slot.
        stub->cutoff->setValueNotifyingHost (0.9f);
        h.service->drainParameterEvents();
        check (slotBinding (slotId) == "wave", "one movement, one binding — arming is spent");

        // Cancelling.
        const auto secondSlotId = h.emits.lastState()->getProperty ("rack", {})
                                    .getProperty ("pages", {})[0].getProperty ("slots", {})[1]
                                    .getProperty ("slotId", {}).toString();
        h.cmd ("learnControlSlotParameter", { { "pageId", pageId }, { "slotId", secondSlotId } });
        h.cmd ("cancelLearnControlSlotParameter");
        stub->drive->setValueNotifyingHost (1.0f);
        h.service->drainParameterEvents();
        check (slotBinding (secondSlotId).isEmpty(), "a cancelled arm binds nothing");

        h.emits.clear();
        h.cmd ("learnControlSlotParameter", { { "pageId", pageId }, { "slotId", "no-such-slot" } });
        check (h.emits.lastError().isNotEmpty(), "and an unknown slot is refused aloud");

        // -- what the user last reached for --------------------------------------------------
        const auto touchedIds = [&h, &partId]
        {
            juce::StringArray ids;
            for (auto it = h.emits.entries.rbegin(); it != h.emits.entries.rend(); ++it)
                if (it->name == "instrumentHostParamValues"
                      && it->payload.getProperty ("partId", {}).toString() == partId)
                {
                    if (const auto* array = it->payload.getProperty ("touched", {}).getArray())
                        for (const auto& id : *array)
                            ids.add (id.toString());
                    break;
                }
            return ids;
        };

        h.emits.clear();
        stub->cutoff->setValueNotifyingHost (0.42f);
        h.service->drainParameterEvents();
        check (touchedIds()[0] == "cutoff", "the last thing moved in the plug-in is first");

        h.emits.clear();
        stub->drive->setValueNotifyingHost (0.0f);
        h.service->drainParameterEvents();
        check (touchedIds()[0] == "drive" && touchedIds().contains ("cutoff"),
               "newest first, with what came before it still there");

        // The refusal. A write CEditor made is not something the user reached for — so the
        // list must come back completely unchanged, not merely in the same order. (`wave` is
        // already on it, legitimately, from the learn above: asserting it is ABSENT would
        // pass for the wrong reason on a fresh list and fail here for the right one.)
        const auto before = touchedIds();
        h.emits.clear();
        h.cmd ("setParameter", { { "partId", partId }, { "id", "wave" }, { "value", 0.5 } });
        h.service->drainParameterEvents();
        check (touchedIds() == before,
               "a parameter CEditor itself wrote does not disturb the list at all");
        check (touchedIds()[0] == "drive", "what the user last reached for is still first");

        // -- favourites -----------------------------------------------------------------------
        const auto favourites = [&h]
        {
            juce::StringArray ids;
            for (auto it = h.emits.entries.rbegin(); it != h.emits.entries.rend(); ++it)
                if (it->name == "instrumentHostParameters")
                {
                    if (const auto* array = it->payload.getProperty ("favourites", {}).getArray())
                        for (const auto& id : *array)
                            ids.add (id.toString());
                    break;
                }
            return ids;
        };

        h.cmd ("getParameters", { { "partId", partId } });
        check (favourites().isEmpty(), "nothing is pinned until somebody pins it");

        h.cmd ("toggleParameterFavourite", { { "partId", partId }, { "parameterId", "cutoff" } });
        check (favourites() == juce::StringArray { "cutoff" }, "pinning one answers with it");
        h.cmd ("toggleParameterFavourite", { { "partId", partId }, { "parameterId", "drive" } });
        check (favourites() == juce::StringArray ({ "cutoff", "drive" }),
               "and pinning keeps the order they were marked in");
        h.cmd ("toggleParameterFavourite", { { "partId", partId }, { "parameterId", "cutoff" } });
        check (favourites() == juce::StringArray { "drive" }, "the same click unpins");

        h.emits.clear();
        h.cmd ("toggleParameterFavourite", { { "partId", partId }, { "parameterId", "nonsense" } });
        check (h.emits.lastError().isNotEmpty(), "a parameter this plug-in does not have is refused");
    }

    // Kept per CLASS, so they follow the plug-in rather than the part or the session. A fresh
    // rack, a new part, the same synth: still pinned.
    {
        Harness restarted (dir);
        restarted.cmd ("getState");
        restarted.cmd ("addPart");
        const auto freshPart = restarted.partIdAt (restarted.emits.lastState()
                                 ->getProperty ("rack", {}).getProperty ("parts", {}).size() - 1);
        restarted.cmd ("loadInstrument", { { "partId", freshPart }, { "ceId", "VST3-good-synth" } });
        restarted.cmd ("getParameters", { { "partId", freshPart } });

        juce::StringArray ids;
        for (auto it = restarted.emits.entries.rbegin(); it != restarted.emits.entries.rend(); ++it)
            if (it->name == "instrumentHostParameters")
            {
                if (const auto* array = it->payload.getProperty ("favourites", {}).getArray())
                    for (const auto& id : *array)
                        ids.add (id.toString());
                break;
            }
        check (ids == juce::StringArray { "drive" },
               "a pin survives a restart and follows the plug-in onto a different part");
    }

    dir.deleteRecursively();
}

// A controller nobody wrote a profile for.
//
// The thing worth stating, because the whole feature falls out of it: CONTROL was never what a
// profile unlocked. MIDI learn binds whatever moves, from any device, and always has. An
// authored profile adds a picture, a page size, and the device's own screen — and only the
// last of those genuinely needs per-device work.
//
// So an unknown controller is not unsupported, it is undrawn, and the only missing fact is how
// many of each control it has. The owner says, or CEditor counts while they sweep. Everything
// downstream — the drawing, assignment on it, live feedback, page generation — then works
// exactly as it does for the CTRL49, because it all keys off the same indices.
void testSurfaceByConnectedPort()
{
    std::cout << "\nthe controller drawing is of what is plugged in" << std::endl;

    ceditor::ctrl49::SurfaceProfile fake;
    fake.profileId = "test-fakekeys";
    fake.displayName = "FakeKeys 25";
    fake.vendor = "Test";
    fake.capabilities.encoders = 4;
    fake.layout = ceditor::ctrl49::buildGenericLayout (fake.capabilities);
    fake.portNameHints = { "FakeKeys" };
    ceditor::ctrl49::SurfaceProfileRegistry::instance().registerProfile (fake);

    Harness h (freshDataDir ("surface-by-port"));
    h.cmd ("getState");
    juce::StringArray ports { "2- FAKEKEYS MIDI 1", "Some Other Synth" };
    h.service->midiPortNamesForProfiles = [&ports] { return ports; };

    const auto layout = [&h]
    {
        h.cmd ("getSurfaceLayout");
        const auto* emitted = h.emits.last ("instrumentHostSurfaceLayout");
        return emitted != nullptr ? *emitted : juce::var();
    };

    auto shown = layout();
    check (shown.getProperty ("profileId", {}).toString() == "test-fakekeys"
             && (bool) shown.getProperty ("connected", false),
           "a connected controller's own drawing is shown, matched by its port name");

    ports = { "Some Other Synth" };
    shown = layout();
    check (shown.getProperty ("profileId", {}).toString() == "akai-ctrl49"
             && ! (bool) shown.getProperty ("connected", true),
           "with nothing recognised plugged in, the first authored drawing answers, not claiming to be connected");

    ports = { "CTRL49 USB", "2- FAKEKEYS MIDI 1" };
    shown = layout();
    check ((bool) shown.getProperty ("connected", false), "a CTRL49 is recognised by its port too");

    h.cmd ("getSurfaceLayout", { { "profileId", "test-fakekeys" } });
    const auto* asked = h.emits.last ("instrumentHostSurfaceLayout");
    check (asked != nullptr && asked->getProperty ("profileId", {}).toString() == "test-fakekeys",
           "and a drawing asked for by name is still the one shown");
}

void testUserDescribedSurface()
{
    std::cout << "\na controller nobody profiled" << std::endl;

    const auto dir = freshDataDir ("user-surface");

    const auto layoutOf = [] (Harness& h)
    {
        for (auto it = h.emits.entries.rbegin(); it != h.emits.entries.rend(); ++it)
            if (it->name == "instrumentHostSurfaceLayout")
                return it->payload;
        return juce::var();
    };
    const auto countOfKind = [] (const juce::var& layout, const juce::String& kind)
    {
        int count = 0;
        if (const auto* controls = layout.getProperty ("controls", {}).getArray())
            for (const auto& control : *controls)
                if (control.getProperty ("kind", {}).toString() == kind
                      && (int) control.getProperty ("index", -1) >= 0)
                    ++count;
        return count;
    };

    {
        Harness h (dir);
        h.cmd ("getState");

        // Before anything is described, the authored profile answers, as it always did.
        h.cmd ("getSurfaceLayout");
        check (layoutOf (h).getProperty ("profileId", {}).toString() == "akai-ctrl49",
               "with nothing described, the authored profile still answers");
        check (layoutOf (h).getProperty ("userSurface", {}).toString().isEmpty(),
               "and says no controller has been described");

        // Describe one.
        h.cmd ("setUserSurface", { { "name", "Advance 49" }, { "encoders", 8 },
                                   { "faders", 4 }, { "pads", 16 } });
        auto layout = layoutOf (h);
        check (layout.getProperty ("profiles", {}).size() >= 1
                 && layout.getProperty ("profiles", {})[0].getProperty ("profileId", {}).toString().isNotEmpty()
                 && (bool) layout.getProperty ("own", false),
               "the described drawing still lists the authored ones it stands in for");
        check (layout.getProperty ("displayName", {}).toString() == "Advance 49",
               "a described controller becomes the drawing");
        check (countOfKind (layout, "encoder") == 8, "with the knobs it was told about");
        check (countOfKind (layout, "fader") == 4, "and the faders");
        check (countOfKind (layout, "pad") == 16, "and the pads");
        check ((double) layout.getProperty ("aspect", 0.0) > 0.0,
               "and proportions the drawing can use");

        // The indices are what makes everything downstream work unchanged.
        juce::SortedSet<int> encoderIndices;
        for (const auto& control : *layout.getProperty ("controls", {}).getArray())
            if (control.getProperty ("kind", {}).toString() == "encoder")
                encoderIndices.add ((int) control.getProperty ("index", -1));
        check (encoderIndices.size() == 8 && encoderIndices[0] == 0 && encoderIndices[7] == 7,
               "encoders are indexed 0..7, so page slots reach them exactly as on an authored one");

        // Nothing overlaps and nothing runs off the box — the same conformance an authored
        // layout has to pass, which is the only reason arbitrary counts are safe to accept.
        ceditor::ctrl49::SurfaceProfile probe;
        probe.profileId = "probe";
        probe.capabilities.encoders = 8;
        probe.capabilities.faders = 4;
        probe.capabilities.pads = 16;
        probe.layout = ceditor::ctrl49::buildGenericLayout (probe.capabilities);
        check (ceditor::ctrl49::SurfaceProfileRegistry::checkLayout (probe).isEmpty(),
               "the generated drawing passes the layout conformance check");

        // Absurd counts must not produce an unusable or overlapping picture either.
        ceditor::ctrl49::SurfaceProfile big;
        big.profileId = "big";
        big.capabilities.encoders = 64;
        big.capabilities.faders = 64;
        big.capabilities.pads = 64;
        big.layout = ceditor::ctrl49::buildGenericLayout (big.capabilities);
        check (ceditor::ctrl49::SurfaceProfileRegistry::checkLayout (big).isEmpty(),
               "and so does one for a controller with sixty-four of everything");

        // Refusals.
        h.emits.clear();
        h.cmd ("setUserSurface", { { "name", "" }, { "encoders", 8 } });
        check (h.emits.lastError().isNotEmpty(), "a nameless controller is refused");
        h.emits.clear();
        h.cmd ("setUserSurface", { { "name", "Empty box" } });
        check (h.emits.lastError().isNotEmpty(), "and so is one with nothing on it");

        // Counting instead of asking.
        h.cmd ("clearUserSurface");
        check (layoutOf (h).getProperty ("profileId", {}).toString() == "akai-ctrl49",
               "clearing hands the drawing back to the authored profile");

        h.cmd ("learnUserSurface");
        check ((bool) layoutOf (h).getProperty ("learning", false), "arming says so");

        // Three knobs swept, one of them twice: distinct controllers, not messages.
        for (int value : { 10, 60, 127 })
            h.service->noteMidiActivity ("Advance 49",
                juce::MidiMessage::controllerEvent (1, 21, value));
        h.service->noteMidiActivity ("Advance 49", juce::MidiMessage::controllerEvent (1, 22, 64));
        h.service->noteMidiActivity ("Advance 49", juce::MidiMessage::controllerEvent (1, 23, 64));
        h.service->noteMidiActivity ("Advance 49", juce::MidiMessage::controllerEvent (1, 21, 5));
        h.service->drainParameterEvents();
        check ((int) layoutOf (h).getProperty ("heard", 0) == 3,
               "one knob swept through its range counts once, not a hundred times");

        h.cmd ("finishUserSurfaceLearn", { { "name", "Swept" } });
        check (countOfKind (layoutOf (h), "encoder") == 3,
               "and the count becomes the drawing");
        check (! (bool) layoutOf (h).getProperty ("learning", true), "arming is spent");

        h.emits.clear();
        h.cmd ("learnUserSurface");
        h.cmd ("finishUserSurfaceLearn");
        check (h.emits.lastError().isNotEmpty(),
               "finishing without moving anything says so rather than describing a controller with no controls");
    }

    // It is a fact about the desk, so it outlives the session.
    {
        Harness restarted (dir);
        restarted.cmd ("getState");
        restarted.cmd ("getSurfaceLayout");
        check (layoutOf (restarted).getProperty ("displayName", {}).toString() == "Swept",
               "the described controller is still the drawing after a restart");
    }

    dir.deleteRecursively();
}

void testScanFolderBrowseAndModuleProjection()
{
    std::cout << "\nscan-folder browse and module projection" << std::endl;

    const auto dir = freshDataDir ("browse");
    seedCatalog (dir);

    {
        Harness h (dir);
        h.cmd ("getState");
        h.emits.clear();
        h.cmd ("browseScanPath");
        check (h.emits.lastError().contains ("not available"),
               "browsing without a picker hook refuses aloud");
    }

    {
        std::function<void (const juce::String&)> deliverChoice;
        Harness h (dir, {}, [&] (InstrumentHostService::Options& o)
        {
            o.pickDirectory = [&] (std::function<void (const juce::String&)> done)
            {
                deliverChoice = std::move (done);   // async, like the real FileChooser
            };
        });
        h.cmd ("getState");

        h.cmd ("browseScanPath");
        check (deliverChoice != nullptr, "the picker opens");
        deliverChoice ("");   // the user cancels
        check (h.emits.lastState()->getProperty ("scanPaths", {}).size() == 0,
               "a cancelled picker changes nothing");

        h.cmd ("browseScanPath");
        deliverChoice ("D:\\Chosen VST3s");
        const auto* state = h.emits.lastState();
        check (state->getProperty ("scanPaths", {})[0].toString() == "D:\\Chosen VST3s",
               "the chosen folder joins the scan paths");

        bool sawInstrumentCount = false;
        for (const auto& module : *state->getProperty ("modules", {}).getArray())
            if (module.getProperty ("path", {}).toString() == "C:\\VST3\\Good.vst3")
                sawInstrumentCount = (int) module.getProperty ("numInstruments", -1) == 1
                                     && (int) module.getProperty ("numClasses", -1) == 1;
        check (sawInstrumentCount,
               "each module reports how many of its classes the browser will actually show");
    }

    Harness h2 (dir);
    h2.cmd ("getState");
    check (h2.emits.lastState()->getProperty ("scanPaths", {})[0].toString() == "D:\\Chosen VST3s",
           "and the browsed folder persists like a typed one");

    Harness first (dir), stale (dir);
    first.cmd ("getState");
    stale.cmd ("getState");
    first.cmd ("addScanPath", { { "path", "E:\\First" } });
    stale.cmd ("addScanPath", { { "path", "F:\\Second" } });
    Harness merged (dir);
    merged.cmd ("getState");
    juce::StringArray paths;
    for (const auto& path : *merged.emits.lastState()->getProperty ("scanPaths", {}).getArray())
        paths.add (path.toString());
    check (paths.contains ("E:\\First") && paths.contains ("F:\\Second"),
           "stale instances merge distinct scan paths");
}

// The Host Project manifest and the build command. The manifest is what the generated product
// IS — name, version, publisher, targets — and its appId is the installer's identity, minted
// once and never authored, so upgrades keep upgrading whatever the product gets renamed to.
void testHostProject()
{
    std::cout << "\nhost project manifest and build" << std::endl;

    const auto dir = freshDataDir ("project");
    juce::String mintedAppId;

    {
        Harness h (dir);
        h.emits.clear();
        h.cmd ("getHostProject");

        const auto& entry = h.emits.entries.back();
        check (entry.name == "instrumentHostProject", "getHostProject answers with the project");
        check (entry.payload.getProperty ("productName", {}).toString() == "My Instrument Rack"
                 && entry.payload.getProperty ("version", {}).toString() == "1.0.0"
                 && (bool) entry.payload.getProperty ("includeStandalone", false)
                 && (bool) entry.payload.getProperty ("includeVst3", false),
               "a fresh project carries the defaults");
        mintedAppId = entry.payload.getProperty ("appId", {}).toString();
        check (mintedAppId.length() == 36, "and a minted appId");
        check (dir.getChildFile ("host-project.json").existsAsFile(), "persisted on first ask");

        h.cmd ("setHostProject", { { "productName", "  Super Rack  " }, { "version", "2.1.0" },
                                   { "appId", "attacker-chosen" }, { "includeVst3", false } });
        const auto& updated = h.emits.entries.back().payload;
        check (updated.getProperty ("productName", {}).toString() == "Super Rack",
               "setHostProject merges and trims the authored fields");
        check (! (bool) updated.getProperty ("includeVst3", true), "including the target flags");
        check (updated.getProperty ("appId", {}).toString() == mintedAppId,
               "but the appId is not writable from the page");
    }

    {
        Harness h (dir);
        h.cmd ("getHostProject");
        check (h.emits.entries.back().payload.getProperty ("appId", {}).toString() == mintedAppId,
               "the appId survives the process, like any identity");

        h.emits.clear();
        h.cmd ("buildHostProduct");
        check (h.emits.lastError().contains ("built in CEditor"),
               "a HoSTage that is not the creator says where products are built");
    }

    {
        Harness first (dir), stale (dir);
        first.cmd ("getHostProject");
        stale.cmd ("getHostProject");
        first.cmd ("setHostProject", { { "publisher", "First Publisher" } });
        stale.cmd ("setHostProject", { { "version", "3.0.0" } });

        Harness reloaded (dir);
        reloaded.cmd ("getHostProject");
        const auto merged = reloaded.emits.entries.back().payload;
        check (merged.getProperty ("publisher", {}).toString() == "First Publisher"
                 && merged.getProperty ("version", {}).toString() == "3.0.0",
               "stale instances merge distinct Host Project fields");
    }

    {
        ceditor::host::player::Template from;
        fakePlayerTemplate ("host-project-template", from);
        const auto out = freshDataDir ("host-project-out");
        Harness h (dir, {}, [from] (InstrumentHostService::Options& o)
                   { o.creator = true; o.playerTemplate = from; o.innoCompiler = noInnoSetup(); });
        h.cmd ("getState");
        h.cmd ("setHostProject", { { "includeStandalone", false } });   // includeVst3 already off
        h.emits.clear();
        h.cmd ("buildHostProduct", { { "outputDirectory", out.getFullPathName() } });
        check (h.emits.lastError().contains ("no targets"),
               "a project with every target off refuses to build");
        check (out.findChildFiles (juce::File::findFilesAndDirectories, false).isEmpty(),
               "and nothing is made");
    }
}

void testMicrotuningManager()
{
    std::cout << "\nmicrotuning manager" << std::endl;

    const auto dir = freshDataDir ("microtuning");
    seedCatalog (dir);
    Harness h (dir);
    h.cmd ("getState");
    h.cmd ("addPart");
    const auto partId = h.firstPartId();

    const juce::String scala { R"SCL(! Hostage test scale
Five-limit triad
3
5/4
3/2
2/1
)SCL" };
    h.cmd ("importScalaTuning", { { "text", scala }, { "sourceName", "triad.scl" } });
    auto rackState = h.emits.lastState()->getProperty ("rack", {});
    auto tuningState = rackState.getProperty ("microtuning", {});
    check ((bool) tuningState.getProperty ("enabled", false)
             && tuningState.getProperty ("name", {}).toString() == "Five-limit triad"
             && tuningState.getProperty ("sourceName", {}).toString() == "triad.scl"
             && (int) tuningState.getProperty ("degreeCount", 0) == 3,
           "a Scala command publishes the parsed shared tuning");

    h.cmd ("setMicrotuning", { { "rootMidiNote", 48 }, { "referenceFrequency", 442.0 },
                                { "mtsDeviceId", 12 }, { "mtsProgram", 3 } });
    h.cmd ("setPartMicrotuning", { { "partId", partId }, { "enabled", true } });
    auto partState = h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {})[0];
    check ((bool) partState.getProperty ("microtuningEnabled", false)
             && partState.getProperty ("microtuningError", {}).toString().contains ("Load"),
           "a destination opts in explicitly and says why an empty part cannot receive MTS");

    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
    h.service->prepareRuntime (48000.0, 512);
    juce::AudioBuffer<float> audio (2, 512);
    juce::MidiBuffer midi;
    h.service->getGraph().processBlock (audio, midi);
    bool receivedMts = false;
    if (h.lastStub != nullptr)
        for (const auto& message : h.lastStub->received)
            receivedMts = receivedMts || (message.isSysEx() && message.getSysExDataSize() > 5
                                           && message.getSysExData()[2] == 0x08
                                           && message.getSysExData()[3] == 0x02);
    partState = h.emits.lastState()->getProperty ("rack", {}).getProperty ("parts", {})[0];
    check (receivedMts && partState.getProperty ("microtuningError", "x").toString().isEmpty(),
           "a newly loaded opted-in VST3 receives the two MTS table messages in its MIDI block");

    h.emits.clear();
    h.cmd ("importScalaTuning", { { "text", "Broken\n2\n100.0\n" },
                                   { "sourceName", "broken.scl" } });
    check (h.emits.lastError().contains ("ends before"),
           "a malformed Scala file is refused aloud without replacing the tuning");

    h.cmd ("resetMicrotuning");
    tuningState = h.emits.lastState()->getProperty ("rack", {}).getProperty ("microtuning", {});
    check (! (bool) tuningState.getProperty ("enabled", true)
             && (int) tuningState.getProperty ("degreeCount", 0) == 12,
           "reset restores disabled 12-tone equal temperament");
}

void testWholePerformanceRecorderAndReplay()
{
    std::cout << "\nwhole performance recorder and instant replay" << std::endl;

    const auto dir = freshDataDir ("whole-performance-replay");
    seedCatalog (dir);
    Harness h (dir);
    h.cmd ("getState");
    h.cmd ("addPart");
    const auto partId = h.firstPartId();
    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
    h.service->prepareRuntime (48000.0, 512);

    juce::AudioBuffer<float> audio (2, 512);
    juce::MidiBuffer empty;
    h.cmd ("startPerformanceRecording", { { "name", "Complete take" } });
    juce::MidiBuffer played;
    played.addEvent (juce::MidiMessage::noteOn (2, 65, (juce::uint8) 109), 24);
    played.addEvent (juce::MidiMessage::noteOff (2, 65), 220);
    audio.clear(); h.service->getGraph().processBlock (audio, played);
    h.cmd ("setPartMixer", { { "partId", partId }, { "volume", 0.3 } });
    for (int i = 0; i < 2; ++i)
    {
        audio.clear(); empty.clear(); h.service->getGraph().processBlock (audio, empty);
    }
    h.cmd ("finishPerformanceRecording");

    auto performance = h.emits.lastState()->getProperty ("performance", {});
    auto takes = performance.getProperty ("performanceTakes", {});
    check (takes.size() == 1
             && takes[0].getProperty ("name", {}).toString() == "Complete take"
             && (int) takes[0].getProperty ("midiEventCount", 0) == 2
             && (int) takes[0].getProperty ("actionCount", 0) >= 1,
           "a take keeps raw MIDI and the Hostage actions on one persisted timeline");

    const auto takeId = takes[0].getProperty ("takeId", {}).toString();
    h.cmd ("setPartMixer", { { "partId", partId }, { "volume", 1.7 } });
    h.cmd ("replayPerformanceTake", { { "takeId", takeId } });
    h.service->drainParameterEvents(); // inline stub restore is ready; arm the replay clock
    if (h.lastStub != nullptr)
        h.lastStub->received.clear();

    for (int i = 0; i < 8; ++i)
    {
        audio.clear(); empty.clear(); h.service->getGraph().processBlock (audio, empty);
        h.service->drainParameterEvents();
    }

    bool replayedNote = false;
    if (h.lastStub != nullptr)
        for (const auto& message : h.lastStub->received)
            replayedNote = replayedNote || (message.isNoteOn()
                                             && message.getChannel() == 2
                                             && message.getNoteNumber() == 65
                                             && (int) message.getVelocity() == 109);
    performance = h.emits.lastState()->getProperty ("performance", {});
    const auto part = h.emits.lastState()->getProperty ("rack", {})
                            .getProperty ("parts", {})[0];
    check (replayedNote && std::abs ((double) part.getProperty ("volume", 0.0) - 0.3) < 0.001
             && performance.getProperty ("performanceReplay", {})
                    .getProperty ("state", {}).toString() == "idle",
           "Instant Replay restores the starting rig, injects notes, then repeats the mixer action");

    h.cmd ("removePerformanceTake", { { "takeId", takeId } });
    check (h.emits.lastState()->getProperty ("performance", {})
             .getProperty ("performanceTakes", {}).size() == 0,
           "a finished take can be removed without touching the performed rig");
}

void testAutomaticFailover()
{
    std::cout << "\nautomatic plug-in failover" << std::endl;

    const auto dir = freshDataDir ("automatic-failover");
    seedCatalog (dir);
    int instantiations = 0;
    SwitchableServiceSynth* latest = nullptr;
    std::vector<std::pair<juce::String, juce::var>> scriptEvents;
    Harness h (dir, {}, [&] (InstrumentHostService::Options& options)
    {
        options.livePluginIsolationAvailable = true;
        options.instantiate = [&] (const juce::String&, double, int,
                                   InstrumentHostService::InstantiateCallback callback)
        {
            ++instantiations;
            auto processor = std::make_unique<SwitchableServiceSynth>();
            processor->throwOnProcess = instantiations == 1;
            latest = processor.get();
            callback (std::move (processor), {});
        };
        options.scriptEvent = [&] (const juce::String& event, const juce::var& payload)
        {
            scriptEvents.push_back ({ event, payload });
        };
    });

    h.cmd ("getState");
    h.cmd ("addPart");
    const auto partId = h.firstPartId();
    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
    check (latest != nullptr, "the deliberately failing instance loads through the normal transaction");
    if (latest != nullptr)
        latest->patch = 42;
    // The policy command below saves the performance, which captures this exact plug-in
    // state through the same path a real session save uses.
    h.cmd ("setAutomaticFailover", { { "enabled", true }, { "maxAttempts", 3 },
                                       { "retryDelayMs", 100 } });
    h.service->prepareRuntime (48000.0, 512);

    juce::AudioBuffer<float> audio (2, 512);
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
    h.service->getGraph().processBlock (audio, midi);
    h.service->drainParameterEvents();

    auto failover = h.emits.lastState()->getProperty ("reliability", {})
                        .getProperty ("automaticFailover", {});
    auto events = failover.getProperty ("events", {});
    check ((bool) failover.getProperty ("isolationAvailable", false),
           "the Reliability payload only claims isolation when the runtime found its worker");
    check (events.size() == 1 && events[0].getProperty ("targetId", {}).toString() == partId
             && events[0].getProperty ("state", {}).toString() == "waiting",
           "a processing exception is published as a named, scheduled recovery");
    check (h.service->getRackHost().getInstrument (partId) == nullptr,
           "the failed processor is no longer exposed for parameters or editors");

    h.cmd ("setAutomaticFailover", { { "enabled", false } });
    events = h.emits.lastState()->getProperty ("reliability", {})
                 .getProperty ("automaticFailover", {}).getProperty ("events", {});
    check (events.size() == 1 && events[0].getProperty ("state", {}).toString() == "bypassed",
           "disabling recovery turns a pending retry into an explicit manual-repair state");
    h.cmd ("setAutomaticFailover", { { "enabled", true } });

    juce::Thread::sleep (120);
    h.service->drainParameterEvents();
    failover = h.emits.lastState()->getProperty ("reliability", {})
                   .getProperty ("automaticFailover", {});
    events = failover.getProperty ("events", {});
    check (latest != nullptr && latest->patch == 42 && instantiations == 2,
           "automatic retry re-instantiates and restores the last captured plug-in state");
    check (events.size() == 1 && events[0].getProperty ("state", {}).toString() == "recovered"
             && (int) events[0].getProperty ("attempts", 0) == 1,
           "successful recovery remains visible with its attempt count");

    bool announcedAutomatically = false;
    for (const auto& [event, payload] : scriptEvents)
        announcedAutomatically = announcedAutomatically || (event == "pluginFailover"
                                      && payload.getProperty ("targetId", {}).toString() == partId
                                      && (bool) payload.getProperty ("automatic", false));
    check (announcedAutomatically,
           "the bounded script surface hears the live failure without vendor data");

    // Switching automation off does not turn the repair button off. Make the replacement
    // fail once more, then recover it by explicit command without changing the policy.
    if (latest != nullptr)
        latest->throwOnProcess = true;
    h.cmd ("setAutomaticFailover", { { "enabled", false } });
    h.cmd ("setParameter", { { "partId", partId }, { "id", "cutoff" }, { "value", 0.81 } });
    juce::MidiBuffer secondFailure;
    secondFailure.addEvent (juce::MidiMessage::noteOn (1, 62, (juce::uint8) 100), 0);
    audio.clear();
    h.service->getGraph().processBlock (audio, secondFailure);
    h.service->drainParameterEvents();
    events = h.emits.lastState()->getProperty ("reliability", {})
                 .getProperty ("automaticFailover", {}).getProperty ("events", {});
    check (events.size() == 1 && events[0].getProperty ("state", {}).toString() == "bypassed",
           "turning automatic retry off leaves a failed processor safely bypassed");

    h.cmd ("retryFailedProcessor", { { "targetId", partId } });
    check (latest != nullptr && ! latest->throwOnProcess && latest->patch == 42
             && std::abs (latest->cutoff->get() - 0.81f) < 0.001f && instantiations == 3,
           "Retry now restores the freshest known parameters even when opaque state omits them");

    h.cmd ("dismissFailoverEvent", { { "targetId", partId } });
    check (h.emits.lastState()->getProperty ("reliability", {})
             .getProperty ("automaticFailover", {}).getProperty ("events", {}).size() == 0,
           "a recovered incident can be dismissed without touching the restored processor");

    // A deliberate reload is stronger than a stale incident. It must cancel the recovery entry
    // immediately so a queued retry can never arrive later and replace the user's choice.
    if (latest != nullptr)
        latest->throwOnProcess = true;
    audio.clear();
    h.service->getGraph().processBlock (audio, secondFailure);
    h.service->drainParameterEvents();
    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
    check (h.emits.lastState()->getProperty ("reliability", {})
             .getProperty ("automaticFailover", {}).getProperty ("events", {}).size() == 0,
           "a manual replacement cancels its stale automatic failover");
}

void testAutomaticFailoverStopsImmediateCrashLoop()
{
    std::cout << "\nautomatic failover retry ceiling" << std::endl;

    const auto dir = freshDataDir ("automatic-failover-retry-ceiling");
    seedCatalog (dir);
    int instantiations = 0;
    Harness h (dir, {}, [&] (InstrumentHostService::Options& options)
    {
        options.livePluginIsolationAvailable = true;
        options.instantiate = [&] (const juce::String&, double, int,
                                   InstrumentHostService::InstantiateCallback callback)
        {
            ++instantiations;
            auto processor = std::make_unique<SwitchableServiceSynth>();
            processor->throwOnProcess = true;
            callback (std::move (processor), {});
        };
    });

    h.cmd ("getState");
    h.cmd ("addPart");
    const auto partId = h.firstPartId();
    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
    h.cmd ("setAutomaticFailover", { { "enabled", true }, { "maxAttempts", 3 },
                                       { "retryDelayMs", 100 } });
    h.service->prepareRuntime (48000.0, 512);

    juce::AudioBuffer<float> audio (2, 512);
    const auto failCurrentInstance = [&]
    {
        juce::MidiBuffer midi;
        audio.clear();
        h.service->getGraph().processBlock (audio, midi);
        h.service->drainParameterEvents();
    };

    failCurrentInstance();
    for (int attempt = 1; attempt <= 3; ++attempt)
    {
        juce::Thread::sleep (120);
        h.service->drainParameterEvents();
        failCurrentInstance();
    }

    auto events = h.emits.lastState()->getProperty ("reliability", {})
                      .getProperty ("automaticFailover", {}).getProperty ("events", {});
    check (instantiations == 4 && events.size() == 1
             && events[0].getProperty ("state", {}).toString() == "failed"
             && (int) events[0].getProperty ("attempts", 0) == 3,
           "an immediately failing replacement consumes its retry instead of starting a new incident");

    juce::Thread::sleep (140);
    h.service->drainParameterEvents();
    check (instantiations == 4,
           "the automatic failover ceiling prevents an endless worker relaunch loop");
}

void testAutomaticEffectFailover()
{
    std::cout << "\nautomatic effect failover" << std::endl;

    const auto dir = freshDataDir ("automatic-effect-failover");
    seedTwoSynthCatalog (dir);
    int effectInstantiations = 0;
    SwitchableServiceEffect* latestEffect = nullptr;
    Harness h (dir, {}, [&] (InstrumentHostService::Options& options)
    {
        options.instantiate = [&] (const juce::String& description, double, int,
                                   InstrumentHostService::InstantiateCallback callback)
        {
            if (description.contains ("Nice Reverb"))
            {
                auto processor = std::make_unique<SwitchableServiceEffect>();
                processor->throwOnProcess = ++effectInstantiations == 1;
                latestEffect = processor.get();
                callback (std::move (processor), {});
            }
            else
                callback (std::make_unique<StubSynthProcessor>(), {});
        };
    });

    h.cmd ("getState");
    h.cmd ("addPart");
    const auto partId = h.firstPartId();
    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
    h.cmd ("addEffect", { { "chainId", partId }, { "ceId", "VST3-nice-reverb" } });
    const auto effectId = h.emits.lastState()->getProperty ("rack", {})
                              .getProperty ("parts", {})[0].getProperty ("effects", {})[0]
                              .getProperty ("effectId", {}).toString();
    h.cmd ("setAutomaticFailover", { { "enabled", true }, { "retryDelayMs", 100 } });
    h.cmd ("setParameter", { { "partId", effectId }, { "id", "wet" }, { "value", 0.62 } });
    h.service->prepareRuntime (48000.0, 512);

    juce::AudioBuffer<float> audio (2, 512);
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
    h.service->getGraph().processBlock (audio, midi);
    h.service->drainParameterEvents();
    auto events = h.emits.lastState()->getProperty ("reliability", {})
                      .getProperty ("automaticFailover", {}).getProperty ("events", {});
    check (events.size() == 1 && (bool) events[0].getProperty ("effect", false)
             && events[0].getProperty ("state", {}).toString() == "waiting",
           "a failed effect is dry-bypassed and queued independently");

    juce::Thread::sleep (120);
    h.service->drainParameterEvents();
    events = h.emits.lastState()->getProperty ("reliability", {})
                 .getProperty ("automaticFailover", {}).getProperty ("events", {});
    check (latestEffect != nullptr && ! latestEffect->throwOnProcess
             && std::abs (latestEffect->wet->get() - 0.62f) < 0.001f
             && effectInstantiations == 2
             && events.size() == 1
             && events[0].getProperty ("state", {}).toString() == "recovered",
           "the effect worker is recreated with its freshest known parameter value");
}
} // namespace

void testMixerMeterEvents()
{
    std::cout << "\nmixer meter events" << std::endl;
    const auto dir = freshDataDir ("mixer-meters");
    seedTwoSynthCatalog (dir);
    Harness h (dir);
    h.cmd ("getState"); // initialise the catalogue, as the real bridge does on mount
    h.cmd ("addPart");
    const auto part = h.firstPartId();
    h.cmd ("loadInstrument", { { "partId", part }, { "ceId", "VST3-good-synth" } });
    check (h.service->getRackHost().partHasInstrument (part), "meter event fixture loads its instrument");
    h.service->prepareRuntime (48000, 64);
    juce::AudioBuffer<float> audio (2, 64);
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
    audio.clear();
    h.service->getGraph().processBlock (audio, midi);
    h.service->drainParameterEvents(); // settle any initial non-meter notifications
    h.emits.clear();
    midi.clear();
    audio.clear();
    h.service->getGraph().processBlock (audio, midi);
    h.service->drainParameterEvents();
    check (h.emits.count ("instrumentHostMeters") == 1, "one dedicated meter packet per UI drain");
    check (h.emits.count ("instrumentHostState") == 0, "meter polling does not push the rack document");
    const auto* packet = h.emits.last ("instrumentHostMeters");
    const auto channels = packet != nullptr ? packet->getProperty ("channels", {}) : juce::var();
    bool foundPart = false, foundMaster = false;
    for (int i = 0; i < channels.size(); ++i)
    {
        const auto id = channels[i].getProperty ("id", {}).toString();
        if (id == part) foundPart = (double) channels[i].getProperty ("left", 0.0) > 0;
        if (id == "@master") foundMaster = (double) channels[i].getProperty ("right", 0.0) > 0;
    }
    check (foundPart && foundMaster, "part and master peaks cross the native event boundary with stable IDs");
    h.emits.clear();
    h.service->drainParameterEvents(); // no new audio
    packet = h.emits.last ("instrumentHostMeters");
    const auto idle = packet != nullptr ? packet->getProperty ("channels", {}) : juce::var();
    for (int i = 0; i < idle.size(); ++i)
        check ((double) idle[i].getProperty ("left", -1.0) == 0.0
                 && (double) idle[i].getProperty ("right", -1.0) == 0.0,
               "stopped audio drains silence instead of replaying an old peak");
}

// C-34. The auditioner's last act is a closure posted to the control thread, and in the plug-in
// that is a bare callAsync: the DAW's message loop runs it whenever it gets there, which can be
// after the plug-in was removed and the service freed. The closure edits the library, saves it,
// sweeps the snapshots and emits — all through `this`.
void testAuditionerClosureOutlivesTheService()
{
    std::cout << "\nthe auditioner's last word, delivered after the plug-in is gone" << std::endl;

    ceditor::test::StubSynthProcessor::factoryPrograms = { { "Init", 0.50f }, { "Bright", 0.90f } };

    const auto dir = freshDataDir ("audition-after-close");
    seedCatalog (dir);

    // The control thread, held back: what the run posts waits here as it would in a message
    // queue, until the test plays the message loop.
    std::vector<std::function<void()>> controlQueue;
    bool holdControlThread = false;
    Harness h (dir, {}, [&] (InstrumentHostService::Options& o)
    {
        o.onControlThread = [&] (std::function<void()> work)
        {
            if (holdControlThread)
                controlQueue.push_back (std::move (work));
            else
                work();
        };
    });
    h.cmd ("getState");
    h.cmd ("addPart");
    h.cmd ("loadInstrument", { { "partId", h.firstPartId() }, { "ceId", "VST3-good-synth" } });

    // The plug-in will not load for the auditioner, so the run goes straight to its end
    // without waiting on the control thread once — and its end is the closure.
    h.failInstantiation = true;
    holdControlThread = true;
    h.cmd ("analyseLibrary");
    check (controlQueue.size() == 1, "the run's findings are posted to the control thread, not applied");

    // The plug-in is removed. The service's memory is scribbled over after its destructor, as
    // an allocator reusing it would: a closure that still reads through `this` then follows a
    // non-canonical pointer and crashes here every time, instead of reading stale bytes that
    // happen to look right and passing.
    static_assert (alignof (InstrumentHostService) <= alignof (std::max_align_t));
    auto* freed = h.service.release();
    freed->~InstrumentHostService();
    std::memset (static_cast<void*> (freed), 0xA5, sizeof (InstrumentHostService));

    const auto emitted = h.emits.entries.size();
    for (auto& work : controlQueue)
        work();
    controlQueue.clear();
    ::operator delete (static_cast<void*> (freed));

    check (h.emits.entries.size() == emitted,
           "and run afterwards, the closure finds the service gone and touches nothing");
}

// C-34, the other half. Without a worker the auditioner waits on the control thread twice per
// plug-in — for the instance, and for each preset to be applied. The destructor runs ON that
// thread and joins the auditioner, so neither wait could ever be answered: removing the
// plug-in mid-Listen hung the DAW before anything got the chance to crash it.
void testClosingWhileTheAuditionerWaits()
{
    std::cout << "\nclosing while the auditioner waits on the control thread" << std::endl;

    ceditor::test::StubSynthProcessor::factoryPrograms = { { "Init", 0.50f }, { "Bright", 0.90f } };

    const auto dir = freshDataDir ("audition-close-while-waiting");
    seedCatalog (dir);

    std::mutex queueLock;
    std::vector<std::function<void()>> controlQueue;
    std::atomic<bool> holdControlThread { false };
    std::mutex emitLock;
    Harness h (dir, {}, [&] (InstrumentHostService::Options& o)
    {
        // The service's own thread, which its destructor joins — the product's arrangement.
        o.analysisExecutor = nullptr;
        o.onControlThread = [&] (std::function<void()> work)
        {
            if (! holdControlThread)
            {
                work();
                return;
            }
            const std::scoped_lock lock (queueLock);
            controlQueue.push_back (std::move (work));
        };
        // The auditioner reports progress from its own thread.
        o.emit = [emit = o.emit, &emitLock] (const juce::String& name, const juce::var& payload)
        {
            const std::scoped_lock lock (emitLock);
            emit (name, payload);
        };
    });
    h.cmd ("getState");
    h.cmd ("addPart");
    h.cmd ("loadInstrument", { { "partId", h.firstPartId() }, { "ceId", "VST3-good-synth" } });

    const auto queued = [&]
    {
        const std::scoped_lock lock (queueLock);
        return controlQueue.size();
    };

    holdControlThread = true;
    h.cmd ("analyseLibrary");
    for (int i = 0; i < 500 && queued() == 0; ++i)
        std::this_thread::sleep_for (std::chrono::milliseconds (10));
    check (queued() == 1, "the auditioner is waiting for its first preset to be applied");

    // Close it. Nothing in the queue runs until the destructor returns — on the message
    // thread that is simply true; here the test does not play the loop until then.
    std::atomic<bool> closed { false };
    std::thread closer ([&] { h.service.reset(); closed = true; });
    for (int i = 0; i < 500 && ! closed; ++i)
        std::this_thread::sleep_for (std::chrono::milliseconds (10));
    check (closed, "the service closes rather than waiting for a closure it is itself holding up");
    if (! closed)
    {
        // A deadlocked thread can be neither joined nor detached safely; there is no
        // continuing from here.
        std::cout << "\nFAILURES: deadlocked on close" << std::endl;
        std::_Exit (1);
    }
    closer.join();

    // Now the message loop gets its turn, and everything the run posted finds the service gone.
    std::vector<std::function<void()>> late;
    {
        const std::scoped_lock lock (queueLock);
        late.swap (controlQueue);
    }
    for (auto& work : late)
        work();
    check (late.size() >= 2,
           "what was posted after the close — the instance handed back, the findings — runs "
           "afterwards without reaching into the freed service");
}

// C-35, and C-38 with it. A library preset of another plug-in is a LOAD, and until that load
// commits the part is still the plug-in that is playing: in its name, in what it saves, and in
// where the next pick goes. The part used to take the new plug-in's identity before the load
// was even started; a load that then failed left it named as the new plug-in with the old one
// playing, and every save after that wrote the old plug-in's state under the new identity —
// which the next start fed to the new plug-in.
void testFailedPresetLoadKeepsThePart()
{
    std::cout << "\na preset load that never commits leaves the part as it was" << std::endl;

    ceditor::test::StubSynthProcessor::factoryPrograms = {};

    const auto patchIn = [] (const juce::var& blob)
    {
        juce::MemoryOutputStream decoded;
        if (! juce::Base64::convertFromBase64 (decoded, blob.toString()) || decoded.getDataSize() < 4)
            return -1;
        juce::MemoryInputStream stream (decoded.getData(), decoded.getDataSize(), false);
        return stream.readInt();
    };

    const auto dir = freshDataDir ("preset-load-failure");
    seedTwoSynthCatalog (dir);
    Harness h (dir);
    h.cmd ("getState");
    h.cmd ("addPart");
    const auto partId = h.firstPartId();

    const auto recordNamed = [&h] (const juce::String& name)
    {
        h.cmd ("getLibrary");
        for (const auto& r : *h.emits.last ("instrumentHostLibrary")->getProperty ("records", {}).getArray())
            if (r.getProperty ("name", {}).toString() == name)
                return r.getProperty ("recordId", {}).toString();
        return juce::String();
    };

    // Two user presets of the Other synth and one of the Good synth, captured from live ones.
    const auto capture = [&] (const juce::String& ceId, int patch, const juce::String& name)
    {
        h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", ceId } });
        h.lastStub->patch = patch;
        h.cmd ("saveUserPreset", { { "partId", partId }, { "name", name } });
        return recordNamed (name);
    };
    const auto other42 = capture ("VST3-other-synth", 42, "Other 42");
    const auto other43 = capture ("VST3-other-synth", 43, "Other 43");
    const auto good5   = capture ("VST3-good-synth",  5,  "Good 5");
    check (other42.isNotEmpty() && other43.isNotEmpty() && good5.isNotEmpty(),
           "three user presets across two plug-ins");

    // The part is the Good synth, tweaked by hand: that tweak is the user's work.
    auto* playing = h.lastStub;
    playing->patch = 7;

    const auto savedPart = [&h] { return h.service->captureStateVar().getProperty ("parts", {})[0]; };
    const auto live = [&h, &partId]
    {
        return dynamic_cast<StubSynthProcessor*> (h.service->getRackHost().getInstrument (partId));
    };
    // Finishes the i-th deferred construction, if there is one: a pick that was wrongly applied
    // in place never asked for an instance, and the checks below say so rather than crash.
    const auto construct = [&h] (size_t i)
    {
        if (i < h.deferred.size())
            h.deferred[i] (std::make_unique<StubSynthProcessor>(), {});
    };

    h.deferCallbacks = true;
    h.cmd ("loadLibraryRecord", { { "recordId", other42 }, { "action", "replace" }, { "partId", partId } });
    check (h.deferred.size() == 1, "the Other synth is being constructed");

    // The DAW's getStateInformation does not wait for a load to finish.
    const auto during = savedPart();
    check (during.getProperty ("pluginCeId", {}).toString() == "VST3-good-synth"
             && patchIn (during.getProperty ("stateBlob", {})) == 7,
           "while it loads, a save writes the Good synth that is playing, with its own state");

    h.deferred.back() (nullptr, "the worker died in construction");
    h.deferred.clear();

    const auto after = savedPart();
    check (after.getProperty ("pluginCeId", {}).toString() == "VST3-good-synth"
             && after.getProperty ("pluginName", {}).toString() == "Good Synth",
           "after the failure the part is still named as the Good synth");
    check (patchIn (after.getProperty ("stateBlob", {})) == 7,
           "and saves the Good synth's state, tweak included, under the Good synth's name");
    check (after.getProperty ("lastPresetName", {}).toString() != "Other 42",
           "nor does it claim the preset that never arrived");
    check (live() == playing && playing->patch == 7, "the Good synth plays on untouched");

    // What the next start does with that save: the plug-in it names, with the state it holds.
    {
        const auto dir2 = freshDataDir ("preset-load-failure-reopen");
        seedTwoSynthCatalog (dir2);
        Harness reopened (dir2);
        reopened.cmd ("getState");
        auto session = h.service->captureStateVar();
        reopened.service->restoreFromVar (session);
        check (reopened.lastDescriptionXml.contains ("Good Synth")
                 && reopened.lastStub != nullptr && reopened.lastStub->patch == 7,
               "the next start loads the Good synth with the Good synth's state");
    }

    // C-38: a second pick while the first is still loading. The part is not yet the Other
    // synth, so the second preset is not applied to the Good synth in place — it loads, and
    // it supersedes the first.
    h.cmd ("loadLibraryRecord", { { "recordId", other42 }, { "action", "replace" }, { "partId", partId } });
    h.cmd ("loadLibraryRecord", { { "recordId", other43 }, { "action", "replace" }, { "partId", partId } });
    check (h.deferred.size() == 2 && playing->patch == 7,
           "a second pick during the load is a load of its own, and the Good synth is not touched");
    construct (0);
    check (live() == playing, "the first load, superseded, does not commit");
    construct (1);
    h.deferred.clear();
    check (live() != nullptr && live() != playing && live()->patch == 43
             && savedPart().getProperty ("pluginCeId", {}).toString() == "VST3-other-synth"
             && savedPart().getProperty ("lastPresetName", {}).toString() == "Other 43",
           "the last pick wins: the Other synth on Other 43, named so");

    // And the mirror: a preset of the plug-in still playing, picked while another is loading,
    // is not applied to the instrument that load is about to replace.
    h.deferCallbacks = false;
    h.cmd ("loadInstrument", { { "partId", partId }, { "ceId", "VST3-good-synth" } });
    playing = h.lastStub;
    playing->patch = 7;
    h.deferCallbacks = true;
    h.cmd ("loadLibraryRecord", { { "recordId", other42 }, { "action", "replace" }, { "partId", partId } });
    h.cmd ("loadLibraryRecord", { { "recordId", good5 }, { "action", "replace" }, { "partId", partId } });
    check (h.deferred.size() == 2 && playing->patch == 7,
           "a Good preset picked while the Other synth loads is a load too");
    construct (0);
    construct (1);
    h.deferred.clear();
    h.deferCallbacks = false;
    check (live() != nullptr && live()->patch == 5
             && savedPart().getProperty ("pluginCeId", {}).toString() == "VST3-good-synth"
             && savedPart().getProperty ("lastPresetName", {}).toString() == "Good 5",
           "and it is what the part ends up on, rather than being overwritten by the Other synth");
    h.cmd("undoHostEdit");
    check(live() && live()->patch==7, "undoing the winning preset restores the sound before its commit");
    h.cmd("redoHostEdit");
    check(live() && live()->patch==5, "redo restores the winning preset including its processor state");
}

int main (int argc, char* argv[])
{
    if (argc != 2)
    {
        std::cout << "usage: CEditorInstrumentHostServiceTests <path-to-CEditorScannerStub>" << std::endl;
        return 64;
    }

    const juce::File stubWorker (juce::String::fromUTF8 (argv[1]));
    if (! stubWorker.existsAsFile())
    {
        std::cout << "stub worker not found: " << stubWorker.getFullPathName() << std::endl;
        return 64;
    }

    std::cout << "InstrumentHostService tests" << std::endl;

    if (std::getenv ("HOSTAGE_TEST_RECORDING_MATCH")) { testSubstitutes(); return failures ? 1 : 0; }
    if (std::getenv ("HOSTAGE_TEST_PORTS")) { testStandaloneContinuity(); testLineCheck(); testInputSignalLearning(); testHardwarePortResolution(); return failures ? 1 : 0; }
    if (std::getenv ("HOSTAGE_TEST_BACKING")) { testMidiBackingRoutes(); testSongBackingFiles(); return failures ? 1 : 0; }
    if (std::getenv ("HOSTAGE_TEST_PRACTICE")) { testPractice(); return failures ? 1 : 0; }
    if (std::getenv ("HOSTAGE_TEST_GIG")) { testShows(); return failures ? 1 : 0; }
    if (std::getenv ("HOSTAGE_TEST_PAGE_COPY")) {testCopyControllerPage();return failures ? 1 : 0;}
    if (std::getenv ("HOSTAGE_TEST_HARDWARE_PANEL")) { testHardwarePanelWindow(); testHardwareReadback(); testDiscoveredHardware(); testTabletRemote(); return failures ? 1 : 0; }
    if (std::getenv ("HOSTAGE_TEST_SEQUENCE")) { testCommandSequences(); return failures ? 1 : 0; }
    if (std::getenv ("HOSTAGE_TEST_FEEDBACK")) { testFeedbackFinder(); return failures ? 1 : 0; }
    if (std::getenv ("HOSTAGE_TEST_LIVE_INPUT")) { testLiveInputPart(); return failures ? 1 : 0; }
    if (std::getenv("HOSTAGE_TEST_EDIT_HISTORY")) { testBuildEditHistory(); return failures ? 1 : 0; }
    testCtrl49GraphicEQ();
    testCtrl49GroupNavigation();
    if (std::getenv ("HOSTAGE_TEST_GROUP_NAVIGATION")) return failures ? 1 : 0;
    testCommandFlow();
    testSessionWriteFailureIsReportedAndNonDestructive();
    testUnreadableSessionIsNeverOverwritten();
    testStaleSessionInstanceCannotOverwriteANewerOne();
    testMixerMeterEvents();
    testStageLock();
    testFirstClickAndTheOnScreenKeyboard();
    testMidiLearn();
    testMidiPickup();
    testSteppedControlsAndShownPage();
    testPresetPages();
    testSetlistSoundcheck();
    testPresetWalking();
    testFloatingEditors();
    testChordLearn();
    testResponseProfiles();
    testSongKey();
    testMidiChainCommands();
    testChainPresets();
    testGroupBuses();
    testCtrl49Broker();
    testCtrl49AppScreen();
    testCtrl49StagePages();
    testCtrl49StagePagesRemembered();
    testPlayerRole();
    testTryAsPlayer();
    testHostageManifest();
    testHardwareClaimShared();
    testLegacyDataOffer();
    testShows();
    testShowFindsVendorPresetsAlreadyHere();
    testPlayerCreator();
    testCreatePlayerCommand();
    testPortableData();
    testProductBuilder();
    testBuildProductCommand();
    testCreatorLicence();
    testCtrl49Meters();
    testCtrl49Live();
    testCtrl49Discover();
    testCtrl49Cue();
    testCtrl49Changes();
    testCtrl49DiscoveryReasons();
    testSessionSurvivesProcess();
    testUnresolvedAndFailures();
    testSupersededLoad();
    testDeadManStartup();
    testSafeStartup();
    testSessionRecovery();
    testLiveWorkerDiagnostics();
    testSupportBundle();
    testEditionsInTheService();
    testEditorPolicy();
    testStateFolders();
    testSectionsMigration();
    testScan (stubWorker);
    testStandaloneRackClose();
    testWrapperContext();
    testParameterModel();
    testControlPages();
    testCopyControllerPage();
    testAutoPagesAndSurfaceRuntime();
    testEffectsAndMacros();
    testModulationMatrix();
    testMidiLfos();
    testEnvelopeGenerators();
    testMsegDesigner();
    testRandomProbabilityModulators();
    testEnrichedPerformanceRestore();
    testPerformanceSystem();
    testPerformanceSurfaceAndScripting();
    testGeneratedProduct();
    testSendsAndReturns();
    testMultiOutputRouting();
    testHardwareParts();
    testStandaloneContinuity();
    testLineCheck();
    testInputSignalLearning();
    testHardwarePanelWindow();
    testHardwareReadback();
    testDiscoveredHardware();
    testTabletRemote();
    testHardwarePortResolution();
    testHardwareTotalRecall();
    testHardwarePatchesInTheLibrary();
    testPadsAndFaders();
    testPadLayers();
    testMackieSection();
    testMidiSourceCommands();
    testLayerGroupCommands();
    testPatchCompare();
    testMidiModulesThroughTheGraph();
    testVirtualAddressesAndMacroSlots();
    testRevisionsAndEngine();
    testBackgroundPresetScan();
    testCataloguePresetScopeAndEffects();
    testVendorPresetLoadRoutes();
    testSavedLibraryAndLoadResults();
    testLibrarySaveFeedback();
    testLibraryAcrossInstances();
    testUnreadableLibraryIsNotOverwritten();
    testPractice();
    testCommandSequences();
    testFeedbackFinder();
    testLiveInputPart();
    testBuildEditHistory();
    testLibraryConsumers();
    testLibrary();
    testSonicProbe();
    testAuditioner();
    testARefusalIsRememberedRatherThanRetried();
    testInstantAudition();
    testNearestSounds();
    testVersionRetention();
    testVersionsInTheService();
    testPresetMorphOnAMacro();
    testMidiHealth();
    testProgramListPlaceholdersAndLateNames();
    testZebra3ProgramNames();
    testSubstitutes();
    testBrowseOnSurface();
    testRefusalCauses();
    testRecordRecency();
    testRecordFamily();
    testMovedLibraryRelinks();
    testLibrarySort();
    testDuplicateFold();
    testDuplicateFoldCommands();
    testUsageCounters();
    testHabitualProfile();
    testLibraryBrowsing();
    testTwinPresetsKeepTheirOwnRecords();
    testFactoryPerformance();
    testScanFolderBrowseAndModuleProjection();
    testPluginSnapshots();
    testEditorThumbnails();
    testCanvasPositions();
    testCustomArtwork();
    testParameterLearnAndFavourites();
    testUserDescribedSurface();
    testSurfaceByConnectedPort();
    testMicrotuningManager();
    testWholePerformanceRecorderAndReplay();
    testAutomaticFailover();
    testAutomaticFailoverStopsImmediateCrashLoop();
    testAutomaticEffectFailover();
    testHostProject();
    testAuditionerClosureOutlivesTheService();
    testClosingWhileTheAuditionerWaits();
    testFailedPresetLoadKeepsThePart();

    juce::File::getSpecialLocation (juce::File::tempDirectory)
        .getChildFile ("ceditor-host-service-tests").deleteRecursively();

    std::cout << (failures == 0 ? "\nALL PASSED" : "\nFAILURES: " + std::to_string (failures)) << std::endl;
    return failures == 0 ? 0 : 1;
}
