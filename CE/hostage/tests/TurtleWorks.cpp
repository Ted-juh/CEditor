// The Turtle reader the LV2 host reads bundles with (worker/Turtle.h), and the bundle reader on top
// of it (worker/Lv2World.h): the syntax LV2's files use, IRIs resolved as RFC 3986 says, a bundle
// written here read back into ports, features, a UI and a preset. Where this machine has LV2
// bundles installed (LV2_PATH, or the usual folders), every .ttl in them is read too.
//
//     HoSTageTurtleTests

#include <cb/Environment.h>
#include "Lv2World.h"
#include "Turtle.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <random>
#include <filesystem>
#include <vector>

using namespace conspire::host::worker;
namespace fs = std::filesystem;

namespace
{
int failures = 0;

bool check (bool condition, const std::string& what)
{
    std::printf ("%s  %s\n", condition ? "ok  " : "FAIL", what.c_str());
    if (! condition) ++failures;
    return condition;
}

const std::string rdf = ttl::ns::rdf;
const std::string lv2 = "http://lv2plug.in/ns/lv2core#";

std::string objectText (const ttl::Graph& g, const ttl::Node& s, const std::string& p)
{
    const auto o = g.object (s, p);
    return o ? o->value : std::string ("<none>");
}

void syntax()
{
    const std::string text = R"TTL(
# A comment, then both spellings of the directives.
@prefix lv2: <http://lv2plug.in/ns/lv2core#> .
PREFIX ex: <http://example.org/ns#>
@base <http://example.org/base/doc.ttl> .
@prefix : <#> .

<plugin>
    a lv2:Plugin , ex:Thing ;    # 'a', and two objects
    lv2:binary <plugin.so> ;
    ex:int 42 ; ex:negative -7 ; ex:decimal 0.5 ; ex:double 1.5e3 ; ex:yes true ; ex:no false ;
    ex:plain "plain" ;
    ex:lang "Hallo"@de-AT ;
    ex:typed "3"^^<http://www.w3.org/2001/XMLSchema#int> ;
    ex:typedPrefixed "x"^^ex:Custom ;
    ex:escaped "tab\there \"quoted\" \u00e9" ;
    ex:single 'single \'quoted\'' ;
    ex:long """line one
line "two" ends with a quote"""" ;
    ex:dotted ex:a.b.c ;
    ex:list ( 1 "two" ex:three ) ;
    ex:empty () ;
    lv2:port [
        a lv2:InputPort , lv2:ControlPort ;
        lv2:index 0 ;
        lv2:symbol "gain" ;
        lv2:scalePoint [ ex:label "Off" ; ex:value 0 ] , [ ex:label "On" ; ex:value 1 ]
    ] , [
        lv2:index 1 ;
    ] ;
    ex:ref _:shared ;
    ex:local :here .

_:shared ex:name "shared node" .
[ ex:anon 1 ] .
[] ex:empty "blank subject" .
ex:last ex:value ex:end.
)TTL";
    ttl::Graph g;
    std::string error;
    if (! check (g.parse (text, "http://example.org/base/doc.ttl", error), "a file with every form LV2 uses parses: " + error))
        return;
    const auto plugin = ttl::Node::iri ("http://example.org/base/plugin");
    const auto ex = std::string ("http://example.org/ns#");
    check (g.has (plugin, rdf + "type", ttl::Node::iri (lv2 + "Plugin")) && g.has (plugin, rdf + "type", ttl::Node::iri (ex + "Thing")),
           "'a' is rdf:type, ',' gives two objects");
    check (objectText (g, plugin, lv2 + "binary") == "http://example.org/base/plugin.so", "a relative IRI resolves against @base");
    check (objectText (g, plugin, ex + "int") == "42" && g.object (plugin, ex + "int")->datatype == std::string (ttl::ns::xsd) + "integer",
           "an integer is an xsd:integer");
    check (g.object (plugin, ex + "negative")->number() == -7.0, "a negative number");
    check (g.object (plugin, ex + "decimal")->datatype == std::string (ttl::ns::xsd) + "decimal"
               && g.object (plugin, ex + "decimal")->number() == 0.5, "a decimal");
    check (g.object (plugin, ex + "double")->number() == 1500.0, "a double with an exponent");
    check (g.object (plugin, ex + "yes")->number() == 1.0 && g.object (plugin, ex + "no")->number() == 0.0, "true and false");
    check (objectText (g, plugin, ex + "plain") == "plain" && g.object (plugin, ex + "plain")->datatype.empty(), "a plain string");
    check (g.object (plugin, ex + "lang")->language == "de-AT", "a language tag");
    check (g.object (plugin, ex + "typed")->datatype == std::string (ttl::ns::xsd) + "int", "a datatype as an IRI");
    check (g.object (plugin, ex + "typedPrefixed")->datatype == ex + "Custom", "a datatype as a prefixed name");
    check (objectText (g, plugin, ex + "escaped") == "tab\there \"quoted\" \xc3\xa9", "escapes, \\u among them");
    check (objectText (g, plugin, ex + "single") == "single 'quoted'", "a single-quoted string");
    check (objectText (g, plugin, ex + "long") == "line one\nline \"two\" ends with a quote\"", "a long string, ending in its own quote");
    check (objectText (g, plugin, ex + "dotted") == ex + "a.b.c", "a prefixed name with dots inside");
    const auto list = g.list (*g.object (plugin, ex + "list"));
    check (list.size() == 3 && list[0].value == "1" && list[1].value == "two" && list[2].value == ex + "three", "a collection");
    check (objectText (g, plugin, ex + "empty") == rdf + "nil", "an empty collection is rdf:nil");
    const auto ports = g.objects (plugin, lv2 + "port");
    check (ports.size() == 2 && ports[0].isBlank() && objectText (g, ports[0], lv2 + "symbol") == "gain"
               && objectText (g, ports[1], lv2 + "index") == "1", "blank nodes in [ ], in file order");
    check (g.objects (ports[0], lv2 + "scalePoint").size() == 2, "blank nodes nested in blank nodes");
    const auto shared = g.object (plugin, ex + "ref");
    check (shared && objectText (g, *shared, ex + "name") == "shared node", "a labelled blank node is the same node twice");
    check (objectText (g, plugin, ex + "local") == "http://example.org/base/doc.ttl#here", "the empty prefix");
    check (g.subjects (ex + "anon", ttl::Node::literal ("1", std::string (ttl::ns::xsd) + "integer")).size() == 1, "a [ ... ] statement on its own");
    check (objectText (g, ttl::Node::iri (ex + "last"), ex + "value") == ex + "end", "a statement ending in a name and a dot");

    // Errors say where.
    ttl::Graph bad;
    std::string why;
    bool parsed = bad.parse ("@prefix ex: <http://e#> .\nex:a ex:b \"unterminated .\n", "file:///x.ttl", why);
    check (! parsed && why.find (":2:") != std::string::npos, "an unterminated string fails, naming its line: " + why);
    parsed = bad.parse ("nope:a nope:b nope:c .", "file:///x.ttl", why);
    check (! parsed && why.find ("undeclared prefix") != std::string::npos, "an undeclared prefix fails: " + why);
    // Brackets opened without end fail as an error; they used to run the stack out.
    const std::string open = "@prefix ex: <http://e#> .\nex:a ex:b ";
    std::string nodes = open;
    for (int i = 0; i < 200000; ++i) nodes += "[ex:c ";
    parsed = bad.parse (nodes, "file:///x.ttl", why);
    check (! parsed && why.find ("nested too deeply") != std::string::npos, "blank nodes nested without end fail: " + why);
    parsed = bad.parse (open + std::string (200000, '('), "file:///x.ttl", why);
    check (! parsed && why.find ("nested too deeply") != std::string::npos, "and collections: " + why);
    std::string deep = open;
    for (int i = 0; i < 100; ++i) deep += "[ ex:c ";
    deep += "1";
    for (int i = 0; i < 100; ++i) deep += " ]";
    check (ttl::Graph().parse (deep + " .", "file:///x.ttl", why), "a hundred deep still parses");
    check (bad.triples().empty(), "and a failed parse adds nothing");
}

void iris()
{
    // RFC 3986, 5.4.1 and 5.4.2.
    const std::string base = "http://a/b/c/d;p?q";
    const std::pair<const char*, const char*> cases[] {
        { "g", "http://a/b/c/g" }, { "./g", "http://a/b/c/g" }, { "g/", "http://a/b/c/g/" }, { "/g", "http://a/g" },
        { "//g", "http://g" }, { "?y", "http://a/b/c/d;p?y" }, { "#s", "http://a/b/c/d;p?q#s" }, { "", "http://a/b/c/d;p?q" },
        { ".", "http://a/b/c/" }, { "..", "http://a/b/" }, { "../g", "http://a/b/g" }, { "../../g", "http://a/g" },
        { "../../../g", "http://a/g" }, { "g;x=1/../y", "http://a/b/c/y" }, { "g:h", "g:h" },
    };
    int good = 0;
    for (const auto& [relative, expected] : cases)
    {
        const auto got = ttl::resolveIri (base, relative);
        if (got == expected) ++good;
        else std::printf ("      \"%s\" -> \"%s\", not \"%s\"\n", relative, got.c_str(), expected);
    }
    check (good == (int) std::size (cases), "RFC 3986's examples resolve (" + std::to_string (good) + " of " + std::to_string (std::size (cases)) + ")");

    const auto path = fs::temp_directory_path() / "a folder" / "x#1.ttl";
    const auto uri = ttl::fileUri (path);
    const auto back = ttl::pathOfFileUri (uri);
    check (back && *back == fs::absolute (path) && uri.find (' ') == std::string::npos, "a path with a space and a '#' makes a file URI and back: " + uri);
}

void bundle()
{
    std::mt19937 random (std::random_device {}());
    const auto root = fs::temp_directory_path() / ("hostage-turtle-" + std::to_string (random()));
   #ifdef _WIN32
    // A plug-in folder outside the ANSI code page must survive the semicolon-separated list.
    const auto unicode = root / L"Music \u266F \u65E5";
    fs::create_directories (unicode);
    const auto saved = cb::environment (L"LV2_PATH").value_or (L"");
    const auto list = root.native() + L";" + unicode.native();
    if (check (_wputenv_s (L"LV2_PATH", list.c_str()) == 0, "set the LV2 search path"))
    {
        const auto found = lv2::searchPath();
        check (_wputenv_s (L"LV2_PATH", saved.c_str()) == 0, "restore the LV2 search path");
        check (found == std::vector<fs::path> { root, unicode }, "the Unicode LV2 search path survives");
    }
   #endif
    const auto dir = root / "Test.lv2";
    fs::create_directories (dir);
    std::ofstream (dir / "manifest.ttl") << R"TTL(
@prefix lv2: <http://lv2plug.in/ns/lv2core#> .
@prefix rdfs: <http://www.w3.org/2000/01/rdf-schema#> .
@prefix ui: <http://lv2plug.in/ns/extensions/ui#> .
@prefix pset: <http://lv2plug.in/ns/ext/presets#> .
<urn:test:synth> a lv2:Plugin ; lv2:binary <synth.so> ; rdfs:seeAlso <synth.ttl> .
<urn:test:synth#ui> a ui:X11UI ; ui:binary <synth_ui.so> ; rdfs:seeAlso <synth.ttl> .
<urn:test:synth#warm> a pset:Preset ; lv2:appliesTo <urn:test:synth> ; rdfs:seeAlso <warm.ttl> .
)TTL";
    std::ofstream (dir / "synth.ttl") << R"TTL(
@prefix rdf: <http://www.w3.org/1999/02/22-rdf-syntax-ns#> .
@prefix rdfs: <http://www.w3.org/2000/01/rdf-schema#> .
@prefix lv2: <http://lv2plug.in/ns/lv2core#> .
@prefix doap: <http://usefulinc.com/ns/doap#> .
@prefix foaf: <http://xmlns.com/foaf/0.1/> .
@prefix atom: <http://lv2plug.in/ns/ext/atom#> .
@prefix urid: <http://lv2plug.in/ns/ext/urid#> .
@prefix ui: <http://lv2plug.in/ns/extensions/ui#> .
@prefix pprops: <http://lv2plug.in/ns/ext/port-props#> .
@prefix rsz: <http://lv2plug.in/ns/ext/resize-port#> .
@prefix pg: <http://lv2plug.in/ns/ext/port-groups#> .
<urn:test:synth#filter> a pg:Group ; lv2:symbol "filter" ; lv2:name "Filter" .
<urn:test:synth> a lv2:Plugin , lv2:InstrumentPlugin ;
    doap:name "Test Synth" ; doap:maintainer [ foaf:name "Someone" ] ;
    lv2:minorVersion 2 ; lv2:microVersion 4 ;
    doap:release [ doap:revision "1.9.2" ] , [ doap:revision "1.10.0-rc1" ] ,
                 [ doap:revision "1.10.0" ] , [ doap:revision "1.10.0-beta12" ] , [ doap:revision "1.2" ] ;
    lv2:requiredFeature urid:map ; lv2:optionalFeature lv2:hardRTCapable ;
    ui:ui <urn:test:synth#ui> ;
    lv2:port [ a lv2:InputPort , atom:AtomPort ; lv2:index 0 ; lv2:symbol "midi_in" ; lv2:name "MIDI" ;
               atom:bufferType atom:Sequence ; atom:supports <http://lv2plug.in/ns/ext/midi#MidiEvent> ; rsz:minimumSize 65536 ] ,
             [ a lv2:OutputPort , lv2:AudioPort ; lv2:index 2 ; lv2:symbol "out_r" ; lv2:name "Right" ] ,
             [ a lv2:OutputPort , lv2:AudioPort ; lv2:index 1 ; lv2:symbol "out_l" ; lv2:name "Left" ] ,
             [ a lv2:InputPort , lv2:ControlPort ; lv2:index 3 ; lv2:symbol "cutoff" ; lv2:name "Cutoff" ;
               lv2:default 1000 ; lv2:minimum 20 ; lv2:maximum 20000 ; lv2:portProperty pprops:logarithmic ;
               pg:group <urn:test:synth#filter> ] ,
             [ a lv2:InputPort , lv2:ControlPort ; lv2:index 4 ; lv2:symbol "wave" ; lv2:name "Wave" ;
               lv2:default 1 ; lv2:minimum 0 ; lv2:maximum 2 ; lv2:portProperty lv2:integer , lv2:enumeration , pprops:notAutomatic ;
               lv2:scalePoint [ rdfs:label "Saw" ; rdf:value 1 ] , [ rdfs:label "Sine" ; rdf:value 0 ] ] ,
             [ a lv2:OutputPort , lv2:ControlPort ; lv2:index 5 ; lv2:symbol "latency" ; lv2:portProperty lv2:reportsLatency ] .
<urn:test:synth#ui> lv2:requiredFeature ui:idleInterface ; lv2:extensionData ui:idleInterface .
)TTL";
    std::ofstream (dir / "warm.ttl") << R"TTL(
@prefix lv2: <http://lv2plug.in/ns/lv2core#> .
@prefix pset: <http://lv2plug.in/ns/ext/presets#> .
@prefix rdfs: <http://www.w3.org/2000/01/rdf-schema#> .
@prefix state: <http://lv2plug.in/ns/ext/state#> .
@prefix atom: <http://lv2plug.in/ns/ext/atom#> .
<urn:test:synth#warm> a pset:Preset ; rdfs:label "Warm" ;
    lv2:port [ lv2:symbol "cutoff" ; pset:value 440.0 ] ;
    state:state [ <urn:test:name> "warm pad" ; <urn:test:sample> "samples/pad-\u266F.wav"^^atom:Path ; <urn:test:voices> 8 ] .
)TTL";
    // A preset bundle beside it, as ZynAddSubFX.lv2presets is.
    fs::create_directories (root / "Test.lv2presets");
    std::ofstream (root / "Test.lv2presets" / "manifest.ttl") << R"TTL(
@prefix lv2: <http://lv2plug.in/ns/lv2core#> .
@prefix rdfs: <http://www.w3.org/2000/01/rdf-schema#> .
@prefix pset: <http://lv2plug.in/ns/ext/presets#> .
<urn:test:synth#bright> a pset:Preset ; lv2:appliesTo <urn:test:synth> ; rdfs:label "Bright" ; rdfs:seeAlso <bright.ttl> .
)TTL";

    std::string error;
    const auto plugins = lv2::readBundle (dir, true, error);
    if (! check (plugins.size() == 1, "a bundle written here reads as one plug-in: " + error)) return;
    const auto& p = plugins[0];
    check (p.uri == "urn:test:synth" && p.name == "Test Synth" && p.vendor == "Someone" && p.version == "1.10.0",
           "its URI, name, maintainer and newest release: " + p.name + ", " + p.vendor + ", " + p.version);
    check (p.binary == fs::weakly_canonical (dir) / "synth.so", "its binary is in the bundle: " + ttl::pathText (p.binary));
    check (p.instrument && p.requiredFeatures.size() == 1 && p.requiredFeatures[0] == "http://lv2plug.in/ns/ext/urid#map",
           "it is an instrument and needs urid:map");
    check (p.ports.size() == 6 && p.ports[1].symbol == "out_l" && p.ports[2].symbol == "out_r", "six ports, in index order");
    check (p.ports[0].type == lv2::PortInfo::Type::atom && p.ports[0].midi && p.ports[0].input && p.ports[0].minimumSize == 65536,
           "a MIDI atom input with its minimum size");
    check (p.audioInputs() == 0 && p.audioOutputs() == 2 && p.midiInput() && ! p.midiOutput(), "no audio in, two out, MIDI in");
    const auto& cutoff = p.ports[3];
    check (cutoff.type == lv2::PortInfo::Type::control && cutoff.defaultValue == 1000.0f && cutoff.minimum == 20.0f
               && cutoff.maximum == 20000.0f && cutoff.logarithmic, "a control port's range and log scale");
    check (cutoff.group == "Filter" && ! cutoff.notAutomatic && p.ports[4].group.empty() && p.ports[4].notAutomatic,
           "a port's group by its name, and a port the plug-in asks hosts not to automate: " + cutoff.group);
    check (p.ports[4].enumeration && p.ports[4].scalePoints.size() == 2 && p.ports[4].scalePoints[0].label == "Sine",
           "scale points, in value order");
    check (p.ports[5].reportsLatency && ! p.ports[5].input, "the latency output");
    check (p.uis.size() == 1 && p.uis[0].type == "http://lv2plug.in/ns/extensions/ui#X11UI" && p.uis[0].binary.filename() == "synth_ui.so"
               && p.uis[0].requiredFeatures.size() == 1, "its X11 UI, binary and required feature");
    check (p.presets.size() == 2, "two presets, one beside the bundle (" + std::to_string (p.presets.size()) + ")");
    for (const auto& preset : p.presets)
        if (preset.label == "Warm")
        {
            std::string why;
            const auto data = lv2::loadPreset (preset, why);
            check (data.ports.size() == 1 && data.ports[0].symbol == "cutoff" && data.ports[0].value == 440.0f,
                   "the preset's port value: " + why);
            bool name = false, path = false, voices = false;
            for (const auto& property : data.properties)
            {
                if (property.key == "urn:test:name") name = std::string ((const char*) property.value.data()) == "warm pad";
                if (property.key == "urn:test:sample") path = property.type == "http://lv2plug.in/ns/ext/atom#Path"
                    && std::string ((const char*) property.value.data()) == ttl::pathText (preset.bundle / u8"samples/pad-\u266F.wav");
                if (property.key == "urn:test:voices") voices = property.type == "http://lv2plug.in/ns/ext/atom#Int" && property.value.size() == 4;
            }
            check (name && path && voices, "its state: a string, a path made absolute, an int");
        }

    std::error_code ignored;
    fs::remove_all (root, ignored);
}

void installed()
{
    int files = 0, bad = 0, bundles = 0, plugins = 0;
    for (const auto& folder : lv2::searchPath())
    {
        std::error_code error;
        for (fs::recursive_directory_iterator it (folder, fs::directory_options::skip_permission_denied, error), end;
             ! error && it != end; it.increment (error))
        {
            if (it->path().extension() == ".lv2" && it->is_directory())
            {
                std::string why;
                plugins += (int) lv2::readBundle (it->path(), false, why).size();
                ++bundles;
            }
            if (it->path().extension() != ".ttl" || fs::file_size (it->path(), error) > 8 * 1024 * 1024) continue;
            ttl::Graph g;
            std::string why;
            ++files;
            if (! g.parseFile (it->path(), why)) { ++bad; std::printf ("      %s\n", why.c_str()); }
        }
    }
    if (files == 0) { std::printf ("skip  no LV2 bundles installed here\n"); return; }
    check (bad == 0, "every installed .ttl parses (" + std::to_string (files - bad) + " of " + std::to_string (files) + "; "
                         + std::to_string (plugins) + " plug-ins in " + std::to_string (bundles) + " bundles)");
}
} // namespace

/** What the worker says of an LV2 plug-in whose window it cannot show. */
void uiRefusals()
{
    const std::string ui = lv2::uri::ui;
   #if defined (_WIN32)
    const std::string native = ui + "WindowsUI", foreign = ui + "X11UI", foreignName = "X11UI";
   #elif defined (__APPLE__)
    const std::string native = ui + "CocoaUI", foreign = ui + "X11UI", foreignName = "X11UI";
   #else
    const std::string native = ui + "X11UI", foreign = ui + "WindowsUI", foreignName = "WindowsUI";
   #endif
    const auto plugin = [] (std::vector<lv2::UiInfo> uis) { lv2::PluginInfo p; p.uis = std::move (uis); return p; };
    const auto uiOf = [] (const std::string& type, fs::path binary = {}, std::vector<std::string> required = {})
    {
        lv2::UiInfo u;
        u.type = type;
        u.binary = std::move (binary);
        u.requiredFeatures = std::move (required);
        return u;
    };
    // Any file stands in for the UI's library: it is not opened to decide.
    const auto library = fs::path (__FILE__);

    check (lv2::uiRefusal (plugin ({})).empty(), "a plug-in with no UI is not refused a window: it has none");
    check (lv2::uiRefusal (plugin ({ uiOf (ui + "GtkUI") })) == "This plug-in's window needs Gtk, which HoSTage does not load",
           "a Gtk UI is refused, saying so");
    check (lv2::uiRefusal (plugin ({ uiOf (ui + "Qt5UI"), uiOf (ui + "Gtk3UI") })) == "This plug-in's window needs Gtk or Qt, which HoSTage does not load",
           "a Qt UI and a Gtk 3 one");
    check (lv2::uiRefusal (plugin ({ uiOf (lv2::uri::externalUi, library) })).empty(), "an external UI says it opens a window of its own");
    check (lv2::uiRefusal (plugin ({ uiOf (ui + "external", library) })).empty(), "the LV2 external UI too");
    auto shown = uiOf ({}, library);
    shown.extensionData = { ui + "showInterface" };
    check (lv2::uiRefusal (plugin ({ shown })).empty(), "a plain UI with the show interface (ZynAddSubFX's) too");
    shown.requiredFeatures = { ui + "parent" };
    check (! lv2::uiRefusal (plugin ({ shown })).empty(), "a floating UI cannot require an embedding parent");
    check (lv2::uiRefusal (plugin ({ uiOf (foreign, library) })).find (foreignName) != std::string::npos,
           "another system's UI is named: " + lv2::uiRefusal (plugin ({ uiOf (foreign, library) })));
    check (lv2::uiRefusal (plugin ({ uiOf (native, library, { "http://example.org/needs#this" }) }))
               == "This plug-in's window needs http://example.org/needs#this, which HoSTage does not supply",
           "a UI needing a feature HoSTage lacks names it");
    check (lv2::uiRefusal (plugin ({ uiOf (ui + "GtkUI"), uiOf (native, library, { ui + "parent", ui + "resize", ui + "portSubscribe" }) })).empty(),
           "a UI this system shows, beside a Gtk one, is not refused");
}

int main()
{
    syntax();
    iris();
    bundle();
    installed();
    uiRefusals();
    std::printf ("%s\n", failures == 0 ? "all passed" : "FAILED");
    return failures == 0 ? 0 : 1;
}
