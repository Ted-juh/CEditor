// The library group works: a record saved to the database comes back, and each helper ported
// beside it does its one job once. The rack and catalogue types are not ported yet, so the helpers
// that read them are driven here through small stand-ins with the same members.
#include "Library.h"
#include "LibraryStore.h"
#include "PatchDiff.h"
#include "DeskBanks.h"
#include "GigHistory.h"
#include "VendorPresetDiscovery.h"
#include "HardwareDiscovery.h"
#include "HardwarePageProfile.h"
#include "SonicAnalysisJob.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <vector>

using namespace conspire::host;
namespace txt = conspire::txt;

namespace
{
// -- stand-ins for what is not ported ----------------------------------------------------------
struct Send { std::string returnId; float level = 0, pan = 0; };
struct Part
{
    std::string partId, lastPresetName, inputConnection, pluginName, midiOutputName;
    bool liveInput = false, mute = false, solo = false, enabled = true;
    int audioReturnChannel = 0;
    float volume = 1, pan = 0;
    std::vector<Send> sends;
};
struct Bus { std::string busId, name; float level = 1; bool mute = false, solo = false; };
struct Return { std::string returnId, name; float level = 1; bool mute = false, solo = false; int outputPair = 0; };
struct Rack
{
    std::vector<Part> parts;
    std::vector<Bus> buses;
    std::vector<Return> returns;
    const Part* findPart (const std::string& id) const { for (auto& p : parts) if (p.partId == id) return &p; return nullptr; }
    const Return* findReturn (const std::string& id) const { for (auto& r : returns) if (r.returnId == id) return &r; return nullptr; }
};

struct ClassRecord { std::string formatName, ceId, name, vendor, descriptionXml; };
struct Module { std::string path; std::vector<ClassRecord> classes; };
struct Catalog
{
    std::vector<ClassRecord> instruments;
    std::vector<ClassRecord> instrumentClasses() const { return instruments; }
    std::vector<ClassRecord> effectClasses() const { return {}; }
    std::vector<Module> allModules() const { return {}; }
};

struct Descriptor
{
    std::string definitionId, name, group, label;
    float defaultValue = 0;
    bool boolean = false, discrete = false;
    int numSteps = 0, index = 0;
};
struct Inventory { std::vector<Descriptor> descriptors; };
struct Page {};

/** A synth that plays a 440 Hz sine at the velocity it was given, and lets it ring 0.2 s. */
class SineSynth : public AuditionTarget
{
public:
    void setNonRealtime (bool) override {}
    void prepareToPlay (double rate, int) override { sampleRate = rate; phase = 0; level = 0; gate = false; }
    int getLatencySamples() const override { return 0; }
    int getTotalNumOutputChannels() const override { return 2; }
    int getTotalNumInputChannels() const override { return 0; }
    void releaseResources() override {}
    int getNumPrograms() override { return 4; }
    void setCurrentProgram (int index) override { program = index; }
    void setStateInformation (const void* data, int size) override { state.assign ((const char*) data, (size_t) size); }
    void processBlock (float* const* channels, int numChannels, int numSamples, const std::vector<ProbeEvent>& midi) override
    {
        for (int i = 0; i < numSamples; ++i)
        {
            for (const auto& event : midi)
                if (event.sample == i)
                {
                    if (event.message.isNoteOn()) { gate = true; target = event.message.getVelocity() / 127.0f; }
                    else if (event.message.isNoteOff()) gate = false;
                }
            level = gate ? target : level * (float) std::exp (-1.0 / (0.05 * sampleRate));
            const auto value = level * (float) std::sin (phase);
            phase += 2.0 * 3.14159265358979 * 440.0 / sampleRate;
            for (int c = 0; c < numChannels; ++c) channels[c][i] = value;
        }
    }
    int program = -1;
    std::string state;
private:
    double sampleRate = 44100, phase = 0;
    float level = 0, target = 0;
    bool gate = false;
};
}

int main()
{
    int failures = 0;
    const auto check = [&] (bool ok, const char* what) { if (! ok) { std::printf ("FAILED: %s\n", what); ++failures; } };
    const auto folder = fs::temp_directory_path() / ("hostage-library-test-" + cb::uuid());
    fs::create_directories (folder);

    // -- Library and LibraryStore: a record written to the database comes back --------------------
    {
        Library library;
        LibraryRecord record;
        record.type = "preset";
        record.sourceType = "userState";
        record.name = "Warm Pad";
        record.instrument = "Zebra3";
        record.stateBlobBase64 = cb::toBase64 (std::string ("\x01\x02state", 7));
        record.sonic.measured = true;
        record.sonic.brightness = 0.25f;
        record.sonic.envelope.assign ((size_t) sonicEnvelopePoints, 0.5f);
        const auto id = library.addCapturedRecord (record);
        check (! id.empty(), "a captured record gets an id");

        {
            LibraryStore store;
            Library opened;
            const auto report = store.open (folder / "library.db", folder / "library.json", opened);
            check (report.result == LibraryStore::OpenResult::created, "a new database is created");
            check (store.write (library).ok(), "the library is written");
        }
        LibraryStore store;
        Library reread;
        const auto report = store.open (folder / "library.db", folder / "library.json", reread);
        check (report.result == LibraryStore::OpenResult::opened, "the database opens again");
        const auto* back = reread.find (id);
        check (back != nullptr && back->name == "Warm Pad" && back->stateBlobBase64 == record.stateBlobBase64
                   && back->sonic.brightness == 0.25f && back->sonic.envelope.size() == (size_t) sonicEnvelopePoints,
               "the record, its state and its measurement come back");
        check (searchLibrary (reread, "warm").size() == 1 && searchLibrary (reread, "organ").empty(), "search finds it by name");

        // Removed, then adopted again under the same id before the next write (a show import
        // does this): the removal must not be written after the record and take it away again.
        {
            auto again = *back;
            check (reread.removeRecord (id) && reread.adoptRecord (again) && store.write (reread).ok(),
                   "a removed record is adopted again and written");
            LibraryStore second;
            Library third;
            second.open (folder / "library.db", folder / "library.json", third);
            check (third.find (id) != nullptr && reread.find (id) != nullptr, "and it is still in the library");
        }

        // The same again through a sync, which reads back what it wrote: its own row is not
        // counted as another process's change.
        {
            auto again = *reread.find (id);
            again.name = "Warm Pad II";
            // A version with its state in memory: the store hands it back with the state left on
            // disk, which is how a row read back differs from the one just written.
            LibraryVersion version;
            version.versionId = "v-1";
            version.label = "first";
            version.savedAtMs = 1;
            version.stateBlobBase64 = cb::toBase64 (std::string ("earlier", 7));
            version.stateLength = (int) version.stateBlobBase64.size();
            again.versions.push_back (version);
            const bool swapped = reread.removeRecord (id) && reread.adoptRecord (again);
            const auto synced = store.sync (reread);
            check (swapped && synced.ok() && synced.written == 1 && synced.changedByOthers == 0,
                   "a sync does not count its own write as changed by others");
            check (reread.find (id) != nullptr && reread.find (id)->name == "Warm Pad II", "and the record is as it was written");
        }

        // Removed, adopted and removed again before the next write. The row is in the database,
        // so the last removal has to be written: adopted as a new row, it was "never written",
        // no removal was noted, and the record came back.
        {
            auto again = *reread.find (id);
            check (reread.removeRecord (id) && reread.adoptRecord (again) && reread.removeRecord (id)
                       && store.write (reread).ok(),
                   "a record adopted again and then removed is written");
            LibraryStore second;
            Library third;
            second.open (folder / "library.db", folder / "library.json", third);
            check (third.find (id) == nullptr && reread.find (id) == nullptr, "and it is gone from the database");
        }

        check (library.saveTo (folder / "library.json"), "the library saves as JSON");
        Library fromFile;
        check (fromFile.loadFrom (folder / "library.json") == Library::LoadResult::loaded && fromFile.find (id) != nullptr, "and loads back");
    }

    // -- PatchDiff ----------------------------------------------------------------------------------
    {
        const std::vector<std::uint8_t> a { 0xf0, 0x41, 0x10, 0xf7, 0xf0, 0x41, 0x20, 0xf7 };
        auto b = a;
        b[6] = 0x21;
        const auto result = patchDiff::compare (a, b);
        check (! result.identical && result.messagesA == 2 && result.totalDifferences == 1
                   && result.differences.size() == 1 && result.differences[0].message == 1 && result.differences[0].offset == 2,
               "patch diff finds the one changed byte");
        check (intOf (prop (patchDiff::toVar (result), "totalDifferences")) == 1, "and says so as a value");
    }

    // -- DeskBanks ----------------------------------------------------------------------------------
    {
        Rack rack;
        for (int i = 0; i < 10; ++i) rack.parts.push_back ({ "p" + std::to_string (i), "Sound " + std::to_string (i) });
        rack.buses.push_back ({ "b1", "Drums" });
        const auto banks = deskBanks (rack);
        check (banks.size() == 3 && banks[0].name == "Parts" && banks[0].strips.size() == 8 && banks[1].strips.size() == 2
                   && banks[2].name == "Buses and returns",
               "desk banks page the parts by eight and keep the buses apart");
    }

    // -- GigHistory ---------------------------------------------------------------------------------
    {
        const auto before = fromJson (R"({"rack":{"parts":[{"partId":"a","name":"Piano","volume":1}],"tempo":120},"library":{"records":[]}})");
        const auto after = fromJson (R"({"rack":{"parts":[{"partId":"a","name":"Piano","volume":0.5},{"partId":"b","name":"Bass"}],"tempo":120},"library":{"records":[]}})");
        const auto list = show::gig::changes (before, after);
        check (txt::contains (list, "Part · Piano changed (volume)") && txt::contains (list, "Part · Bass added") && list.size() == 2,
               "gig history names what changed");
        std::ofstream (folder / "gig.json") << toJson (before);
        check (show::gig::sameValue (show::gig::readManifest (folder / "gig.json"), before), "a plain show reads back as its manifest");
    }

    // -- VendorPreset and VendorPresetDiscovery -----------------------------------------------------
    {
        const auto root = folder / cb::pathFromUtf8 ("\xD0\x97\xD0\xB2\xD1\x83\xD0\xBA") / "u-he";
        const auto presets = root / "Pads";
        fs::create_directories (presets);
        std::ofstream (presets / "Soft.h2p") << "#AM=Zebra3\n#Vers=1\n#pgm=old\n#cm=MainMix\n#cm=MPreset\nVol=1\n";
        const auto preset = readVendorPreset (presets / "Soft.h2p");
        check ((bool) preset && preset.instrument == "Zebra3" && preset.category == "Pads" && preset.componentState.back() == 0,
               "a Zebra3 patch reads, with its folder as category");
        check (vendor_preset_detail::isWellFormedXml ("<a x='1'><b/>text &amp; <!-- c --></a>")
                   && ! vendor_preset_detail::isWellFormedXml ("<a><b></a>"),
               "the XML check tells a document from a broken one");
        check (vendor_preset_detail::xmlRootAttribute ("<PLUGIN uniqueId=\"1a2b\"/>", "uniqueId").value_or ("") == "1a2b",
               "and reads a root attribute");

        Catalog catalog;
        catalog.instruments.push_back ({ "VST3", "ce:zebra3", "Zebra3", "u-he", {} });
        const auto found = discoverVendorPresets (catalog, { root });
        check (found.size() == 1 && found[0].targetCeId == "ce:zebra3" && found[0].fingerprint.size() == 64
               && cb::pathFromUtf8 (found[0].sourceLocator) == presets / "Soft.h2p",
               "discovery files the patch under its plug-in, fingerprinted");
    }

    // -- HardwareDiscovery and HardwarePageProfile over the device-profile core ---------------------
    {
        const auto profileFile = fs::path (HOSTAGE_PROFILES_DIR) / "alesis-a6-andromeda.mo-device.json";
        const auto catalog = folder / "devices";
        fs::create_directories (catalog);
        fs::copy_file (profileFile, catalog / profileFile.filename());

        HardwareDiscovery discovery;
        const std::map<std::string, std::string> outputs { { "out1", "Andromeda" } };
        const std::vector<MidiSource> inputs { { "Andromeda", "in1" } };
        int sent = 0;
        const auto send = [&] (const std::string&, const std::string&) { ++sent; };
        discovery.poll ({}, {}, catalog, send);   // the first poll only notes the ports there at start
        check (! discovery.poll (outputs, inputs, catalog, send) && sent == 1, "a port that appears is asked who it is");
        const MidiSource source { "Andromeda", "in1" };
        discovery.handleIncomingMidiMessage (&source, cm::MidiMessage (
            std::vector<std::uint8_t> { 0xf0, 0x7e, 0x00, 0x06, 0x02, 0x00, 0x00, 0x0e, 0x1d, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0xf7 }));
        check (discovery.poll (outputs, inputs, catalog, send) && discovery.offers.count ("out1") == 1
                   && discovery.offers["out1"].profileId == "alesis-a6-andromeda",
               "its identity reply is matched to the profile");

        BasicHardwarePageProfile<Inventory, Descriptor, Page> page (loadFileAsString (profileFile));
        check (page.error.empty() && ! page.controls.empty() && page.inventory.descriptors.size() == page.controls.size(),
               "a hardware page lists the profile's live controls");
        bool compiled = false;
        for (const auto& [definitionId, control] : page.controls)
        {
            const auto result = page.engine.compileSetParameter ("rack", textOf (prop (control.definition, "id")),
                                                                 control.semantic (control.initial), true);
            compiled = result.ok && ! result.transaction.messages.empty() && ! result.transaction.messages[0].bytes.empty();
            break;
        }
        check (compiled, "and a control's value compiles to MIDI");
    }

    // -- SonicProbe and SonicAnalysisJob ------------------------------------------------------------
    {
        SineSynth synth;
        ProbeSpec spec;
        spec.settleWallMs = 0;
        spec.settleMinBlocks = 0;
        const auto profile = probeProcessor (synth, spec);
        check (profile.measured && ! profile.silent && profile.centroidHz > 380 && profile.centroidHz < 520
                   && profile.dynamics > 0.3f && profile.width < 0.01f && profile.envelope.size() == (size_t) sonicEnvelopePoints,
               "the probe hears a mono 440 Hz sine that answers touch");

        AnalysisJob job;
        job.targetCeId = "ce:sine";
        job.spec = spec;
        job.presets.push_back ({ "r1", "f1", "One", "programList", "programs/2", {} });
        job.presets.push_back ({ "r2", "f2", "Two", "userState", {}, cb::toBase64 (std::string ("abc")) });
        AnalysisJob back;
        check (analysisJobFromJson (analysisJobToJson (job), back) && back.presets.size() == 2
                   && back.presets[1].stateBlobBase64 == job.presets[1].stateBlobBase64,
               "an audition job round-trips");

        std::vector<std::string> lines;
        measurePresets (back, synth, applyPresetStatePlain, [&] (const AnalysisEvent& event)
        {
            lines.push_back (event.kind == AnalysisEvent::Kind::trying ? analysisTryingLine (event.recordId)
                                                                     : analysisFindingLine (event.finding));
        });
        const auto last = analysisEventFromLine (lines.back());
        check (lines.size() == 4 && synth.program == 2 && synth.state == "abc"
                   && last.kind == AnalysisEvent::Kind::finding && last.finding.recordId == "r2" && last.finding.profile.measured,
               "measuring plays each preset and reports it a line at a time");
        check (analysisEventFromLine ("plug-in noise").kind == AnalysisEvent::Kind::unknown
                   && analysisEventFromLine (analysisDoneLine()).kind == AnalysisEvent::Kind::done,
               "a stray line is ignored and DONE is read");
    }

    std::error_code ignored;
    fs::remove_all (folder, ignored);
    std::printf (failures == 0 ? "HoSTage library: all passed\n" : "HoSTage library: %d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
