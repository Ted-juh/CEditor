// Current behaviour only. Replace the loss expectations when the writers migrate.
#include "MoJsonComparison.h"
#include "SharedJsonFile.h"
#include "InstrumentHost/GigHistory.h"
#include "InstrumentHost/PluginWorkerProtocol.h"
#include "InstrumentHost/Library.h"
#include "InstrumentHost/LibraryStore.h"

#include <charconv>
#include <memory>
#include <sqlite3.h>
#include <iomanip>
#include <iostream>

namespace
{
using namespace conspire::host;
constexpr double input = 0.30000000000000004;
constexpr float threshold = 0.12345678f;
int failures = 0;

void check (bool ok, const char* label)
{
    if (! ok)
    {
        std::cerr << "FAILED " << label << '\n';
        ++failures;
    }
}

moCorpus::Comparison savedReaders;

// Check the actual save, even when it has already lost precision. Check the
// original decimal separately so matching the legacy loss cannot pass.
void savedState (const char* label, const juce::String& json)
{
    const auto bytes = json.toStdString();
    const auto value = cv::parse (bytes);
    savedReaders.compare (moCorpus::readOld (bytes), value, label);
    const auto rewritten = cv::write (value);
    check (cv::parse (rewritten) == value, label);
    savedReaders.compare (moCorpus::readOld (rewritten), value, label);
}

void probe (const char* label, const juce::String& json)
{
    savedState (label, json);
    // Isolate the emitted number from any rounding in the product reader.
    const auto token = json.fromFirstOccurrenceOf (":", false, false)
                           .upToFirstOccurrenceOf ("}", false, false).trim().toStdString();
    double independent = 0;
    const auto end = token.data() + token.size();
    const auto result = std::from_chars (token.data(), end, independent);
    const auto value = juce::JSON::parse (json).getProperty ("value", {});
    std::cout << label << " " << input << " -> " << token << '\n';
    check (result.ec == std::errc{} && result.ptr == end && independent == 0.3
           && value.isDouble() && (double) value == independent && independent != input, label);
}

// Exercise the same fields and formatting options without starting the app,
// a DAW, hardware or a browser. These are formatter probes, not UI tests.
void stateFields()
{
    struct Field { const char* label; const char* key; bool singleLine; };
    for (const auto& field : {
        Field { "app settings", "general", false },
        Field { "module manifest", "settings", false },
        Field { "edited profile", "value", true },
        Field { "player panel", "value", true },
        Field { "player stores", "panel", true },
        Field { "player DAW state", "dawState", true },
        Field { "script state", "value", false },
        Field { "script settings", "panel", false },
        Field { "machine settings", "local", false },
        Field { "spare display", "min", true },
        Field { "host session / history / take", "rateHz", false },
        Field { "tablet / nested rack", "rateHz", true },
        Field { "sample kit", "start", false },
        Field { "sampler state", "start", true },
        Field { "practice feedback", "beat", false },
        Field { "support copy", "rateHz", false },
        Field { "controller state", "value", true },
        Field { "Lua signature", "value", true } })
    {
        juce::var data (new juce::DynamicObject());
        data.getDynamicObject()->setProperty (field.key, input);
        const auto json = juce::JSON::toString (data, field.singleLine);
        savedState (field.label, json);
        cv::Object original;
        original.set (field.key, input);
        const auto exact = cv::write (original, { .pretty = ! field.singleLine });
        check (cv::parse (exact) == cv::Value (original), field.label);
        const auto legacy = moCorpus::readOld (exact).getProperty (field.key, {});
        check (legacy.isDouble() && (double) legacy == input, field.label);
        const auto read = juce::JSON::parse (json).getProperty (field.key, {});
        check (read.isDouble() && (double) read == 0.3 && (double) read != input, field.label);
    }
}

void checkQuery (const Library& library, const char* label)
{
    const auto& saved = library.allSmartCollections();
    check (saved.size() == 1, label);
    if (saved.size() != 1) return;
    const auto range = saved.getReference (0).query.brightness;
    std::cout << label << " " << threshold << " -> " << range.min << '\n';
    check (range.active && range.min == 0.1234568f && range.min != threshold, label);
}

// Inspect the bytes persisted by the seven-place writer, before model conversion.
void savedQuery (const juce::File& file)
{
    sqlite3* db = nullptr;
    const auto status = sqlite3_open_v2 (file.getFullPathName().toRawUTF8(), &db, SQLITE_OPEN_READONLY, nullptr);
    std::unique_ptr<sqlite3, decltype (&sqlite3_close)> connection (db, sqlite3_close);
    if (status != SQLITE_OK) throw std::runtime_error ("cannot open library for comparison");
    sqlite3_stmt* row = nullptr;
    if (sqlite3_prepare_v2 (db, "SELECT query FROM smart_collections", -1, &row, nullptr) != SQLITE_OK)
        throw std::runtime_error (sqlite3_errmsg (db));
    std::unique_ptr<sqlite3_stmt, decltype (&sqlite3_finalize)> statement (row, sqlite3_finalize);
    if (sqlite3_step (row) != SQLITE_ROW || sqlite3_column_type (row, 0) != SQLITE_TEXT)
        throw std::runtime_error ("missing saved query");
    savedState ("SQLite query JSON", juce::String::fromUTF8 (reinterpret_cast<const char*> (sqlite3_column_text (row, 0))));
}

void libraryWrites()
{
    juce::TemporaryFile file (".json"), database (".sqlite");
    Library library;
    LibraryStore store;
    store.open (database.getFile(), {}, library);
    SmartCollection collection;
    collection.name = "Precision";
    collection.query.brightness.active = true;
    collection.query.brightness.min = threshold;
    library.putSmartCollection (collection);
    check (library.allSmartCollections().size() == 1
           && library.allSmartCollections().getReference (0).query.brightness.min == threshold,
           "unrounded before save");
    check (library.saveTo (file.getFile()), "export");
    savedState ("library JSON", file.getFile().loadFileAsString());
    const auto exact = cv::write (cv::Array { threshold });
    check ((float) moCorpus::readOld (exact)[0] == threshold, "cv float after narrowing");
    Library imported;
    check (imported.loadFrom (file.getFile()) == Library::LoadResult::loaded, "import");
    checkQuery (imported, "library JSON");
    check (store.sync (library).ok(), "sync");
    savedQuery (database.getFile());
    Library reopened;
    LibraryStore reader;
    check (reader.open (database.getFile(), {}, reopened).result == LibraryStore::OpenResult::opened,
           "reopen");
    checkQuery (reopened, "SQLite query JSON");
}
}

int main()
{
    std::cout << std::setprecision (17);
    const juce::String raw = R"({"value":0.30000000000000004})";
    check (juce::var (raw).toString() == raw, "raw page string");
    const auto original = cv::parse (raw.toStdString());
    const auto* number = original.asObject().find ("value");
    check (number && number->isDouble() && number->asDouble() == input, "cv exact input");
    check (cv::parse (cv::write (cv::Value (raw.toStdString()))).asString() == raw.toStdString(), "cv raw page string");
    const auto object = juce::JSON::parse (raw);
    check ((double) object["value"] == input, "exact input for this witness");
    probe ("default", juce::JSON::toString (object));
    probe ("pretty", juce::JSON::toString (object, false));
    probe ("single line", juce::JSON::toString (object, true));

    stateFields();
    check (show::gig::sameValue (input, 0.3), "gig comparison collapses adjacent values");
    // The protocol accepts doubles. Real parameter edits start as floats.
    const auto message = plugin_worker::makeJsonMessage (plugin_worker::MessageType::setParameter,
                                                         1, 1, object);
    juce::String error;
    const auto decoded = plugin_worker::decodeJsonPayload (message, error);
    savedState ("worker JSON payload", juce::String::fromUTF8 (static_cast<const char*> (message.payload.getData()),
                                                             static_cast<int> (message.payload.getSize())));
    check (error.isEmpty() && (double) decoded["value"] == 0.3, "worker JSON payload");

    juce::Array<juce::var> row { 1, 2, threshold };
    savedState ("edits", juce::JSON::toString (juce::var (row), true));
    const auto edits = juce::JSON::parse (juce::JSON::toString (juce::var (row), true));
    check (edits.isArray() && edits.size() == 3 && (float) edits[2] == threshold,
           "default formatting preserves this float after narrowing");

    juce::TemporaryFile shared (".json"), showFile (".json");
    check (conspire::updateSharedJsonObject (shared.getFile(), [] (auto& root)
           { root.setProperty ("value", input); }), "shared save");
    probe ("shared file", shared.getFile().loadFileAsString());

    // A read-modify-write also reformats untouched fields.
    check (shared.getFile().replaceWithText (R"({"presets":[{"settings":{"start":0.30000000000000004}}]})")
           && conspire::updateSharedJsonObject (shared.getFile(), [] (auto& root)
              { root.setProperty ("other", true); }), "shared mutation");
    savedState ("shared mutation", shared.getFile().loadFileAsString());
    const auto updated = juce::JSON::parse (shared.getFile());
    check ((bool) updated["other"] && updated["presets"].size() == 1
           && (double) updated["presets"][0]["settings"]["start"] == 0.3, "untouched preset");

    auto rack = Performance::create();
    MidiLfo lfo;
    lfo.rateHz = input;
    rack.midiLfos.add (lfo);
    const auto document = rack.toVar();
    const auto rate = [] (const juce::var& data)
    {
        const auto lfos = data.getProperty ("midiLfos", {});
        const auto* list = lfos.getArray();
        return list && list->size() == 1 ? (double) list->getReference (0)["rateHz"] : -1.0;
    };
    check (rate (document) == input, "rack before write");
    check (show::media::write (showFile.getFile(), document, {}), "show manifest write");
    savedState ("show manifest", showFile.getFile().loadFileAsString());
    const auto saved = rate (juce::JSON::parse (showFile.getFile()));
    std::cout << "show manifest LFO " << input << " -> " << saved << '\n';
    check (saved == 0.3 && saved != input, "show before typed rack conversion");
    libraryWrites();
    savedReaders.report ("Saved-state readers");
    check (savedReaders.decimalDifferences == 0, "reader agreement on saved states");
    return failures == 0 ? 0 : 1;
}
