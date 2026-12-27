// Unit test for the compiler-free export identity — CE/src/Export/PanelIdentitySidecar.h.
//
// WHAT IS ACTUALLY BEING PROVED, and why it is the only thing that matters here.
//
// Exporting a panel as a VST3 needed a C++ toolchain on the user's machine for one reason: the
// plugin's identity was baked at link time. The claim this file tests is that it does not have to
// be — that a single prebuilt binary reading a panel document at load can report *byte-identical*
// identifiers to the ones a per-panel compile would have produced.
//
// Byte-identical, not merely "unique". A host keys a plugin by its FUID. If the compiler-free path
// derived a different id for the same panel, then the day a user upgraded, every saved session
// would stop finding its plugin — a worse failure than the limitation being removed. So the central
// assertion below builds the 16-byte VST3 InterfaceId twice, once through JUCE's own
// `convertJucePluginId` from the compile-time codes and once from the runtime derivation, and
// compares all sixteen bytes.
//
// The second thing tested is drift. The runtime derivation has to reproduce the exporter's fallback
// chain in tools/scripts/export-panel-vst3.mjs exactly — 'Modus Operandi', 'MdOp', '1.0.0', the 'x' padding,
// the pluginName/name/constructed-default order. A difference in any one of them is a different
// string into the hash, so a different pluginCode, so a different FUID, silently. Each is pinned.

#include "Export/PanelIdentitySidecar.h"
#include "Export/ClapSidecarIdentity.h"
#include "Export/Lv2SidecarIdentity.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <cstring>
#include <iostream>

namespace
{
int failures = 0;

void check (bool cond, const juce::String& label)
{
    std::cout << (cond ? "  PASS  " : "  FAIL  ") << label << std::endl;
    if (! cond) ++failures;
}

using InterfaceId = juce::VST3ClientExtensions::InterfaceId;
using InterfaceType = juce::VST3ClientExtensions::InterfaceType;

juce::String toHex (const InterfaceId& id)
{
    juce::String out;
    for (auto byte : id)
        out << juce::String::toHexString ((int) (juce::uint8) byte).paddedLeft ('0', 2);
    return out;
}

/** Write a panel document to a temp directory and read identity back out of it. */
struct TempPanel
{
    explicit TempPanel (const juce::String& json, const juce::String& fileName = "panel.conspire")
        : directory (juce::File::getSpecialLocation (juce::File::tempDirectory)
                         .getChildFile ("conspire-sidecar-" + juce::String (juce::Random::getSystemRandom().nextInt (1 << 30))))
    {
        directory.createDirectory();
        directory.getChildFile (fileName).replaceWithText (json);
    }

    ~TempPanel() { directory.deleteRecursively(); }

    conspire::exporter::SidecarIdentity read() const
    {
        // A module file that does not exist: the lookup only ever uses its parent directory, and a
        // real plugin binary is not something a unit test can produce.
        return conspire::exporter::readIdentityBesideModule (directory.getChildFile ("CONspirePlayer.vst3"));
    }

    juce::File directory;
};

const char* kPanel = R"JSON({
  "name": "GAIA Filter",
  "panelGuid": "7f3a1c22-90ab-4d0e-9c11-5e6b2f88a301",
  "exportSettings": { "pluginName": "GAIA Filter", "vendor": "Modus Operandi", "manufacturerCode": "MdOp", "version": "1.0.0" },
  "controls": []
})JSON";
} // namespace

int main()
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    std::cout << "PanelIdentitySidecar\n--------------------" << std::endl;

    // ---------------------------------------------------------------- the equivalence
    //
    // The whole route stands or falls here.

    {
        TempPanel panel { kPanel };
        const auto sidecar = panel.read();
        check (sidecar.valid, "identity is derived from a panel sitting beside the module");

        // What a per-panel compile would have produced: the exporter passes these two 4-char codes
        // to CMake, JUCEUtils packs each into a uint32, and JUCE builds the id from them.
        const auto compiled = juce::VST3ClientExtensions::convertJucePluginId (
            conspire::exporter::fourccFromCode ("MdOp"),
            conspire::exporter::fourccFromCode (sidecar.identity.pluginCode),
            InterfaceType::component);

        const auto runtime = juce::VST3ClientExtensions::convertJucePluginId (
            sidecar.manufacturerCode, sidecar.pluginCode, InterfaceType::component);

        check (compiled == runtime,
               "the runtime-derived FUID is byte-identical to the compiled one: " + toHex (runtime));

        // Every interface type, not just the component. A plugin reports several ids and they must
        // all match, or a host loads the processor and fails to find its controller.
        bool allTypes = true;
        for (auto type : { InterfaceType::component, InterfaceType::controller,
                           InterfaceType::processor, InterfaceType::compatibility, InterfaceType::ara })
        {
            const auto a = juce::VST3ClientExtensions::convertJucePluginId (
                conspire::exporter::fourccFromCode ("MdOp"),
                conspire::exporter::fourccFromCode (sidecar.identity.pluginCode), type);
            const auto b = juce::VST3ClientExtensions::convertJucePluginId (
                sidecar.manufacturerCode, sidecar.pluginCode, type);
            if (a != b) allTypes = false;
        }
        check (allTypes, "  and for every VST3 interface type, not only the component");
    }

    // The fourcc packing is JUCEUtils.cmake's, reproduced. "Cep1" is the repo's own default plugin
    // code, and 0x43657031 is what _juce_to_char_literal writes for it.
    {
        check (conspire::exporter::fourccFromCode ("Cep1") == 0x43657031u,
               "fourccFromCode packs four ASCII bytes big-endian, as JUCE's CMake does");
        check (conspire::exporter::fourccFromCode ("MdOp") == 0x4D644F70u, "  'MdOp' -> 0x4D644F70");
        check (conspire::exporter::fourccFromCode ("ab") == 0x61620000u,
               "  a short code is zero-padded on the right, not space-padded");
        check (conspire::exporter::fourccFromCode ("abcdef") == 0x61626364u, "  a long code is truncated to four");
    }

    // The identity bytes really are the last eight of the id — the fact the whole approach rests on.
    {
        const auto id = juce::VST3ClientExtensions::convertJucePluginId (0x54646A68u, 0x43657031u,
                                                                        InterfaceType::component);
        const juce::uint8 expectedTail[] = { 'T','d','j','h','C','e','p','1' };
        bool tailMatches = true;
        for (size_t i = 0; i < 8; ++i)
            if ((juce::uint8) id[8 + i] != expectedTail[i]) tailMatches = false;
        check (tailMatches, "bytes 8-15 of the FUID are literally the two four-character codes");
    }

    // The canonical fixture, the other half of a cross-language pin.
    //
    // 'HlSQ' is the value exportIdentity.test.js and PanelExportIdentityTests.cpp both assert for
    // (guid-AAAA-1111, GAIA Filter, Modus Operandi, MdOp, 1.0.0). Reaching it from a DOCUMENT rather than
    // from five arguments is what proves this file's fallback chain agrees with the JavaScript one
    // in panelIdentityInputs.js -- the two cannot share code, so they share an expectation instead.
    {
        TempPanel canonical { R"JSON({
          "name": "GAIA Filter",
          "panelGuid": "guid-AAAA-1111",
          "exportSettings": { "pluginName": "GAIA Filter", "vendor": "Modus Operandi",
                              "manufacturerCode": "MdOp", "version": "1.0.0" }
        })JSON" };
        check (canonical.read().identity.pluginCode == "HlSQ",
               "the canonical fixture reaches the canonical pluginCode through a document");
    }

    // ---------------------------------------------------------------- determinism and uniqueness

    {
        TempPanel a { kPanel };
        TempPanel b { kPanel };
        check (a.read().pluginCode == b.read().pluginCode,
               "the same panel derives the same code twice — re-export keeps a session working");

        TempPanel other { juce::String (kPanel).replace ("7f3a1c22", "8a4b2d33") };
        check (a.read().pluginCode != other.read().pluginCode,
               "a different GUID derives a different code — two panels are two plugins");
    }

    // Two panels that share a display name must still differ. The GUID is the only source of
    // uniqueness, and this is the case a name-based scheme would get wrong.
    {
        TempPanel a { juce::String (kPanel) };
        TempPanel b { juce::String (kPanel).replace ("7f3a1c22-90ab-4d0e-9c11-5e6b2f88a301",
                                                     "11112222-3333-4444-5555-666677778888") };
        check (a.read().identity.productName == b.read().identity.productName, "two panels share a name");
        check (a.read().pluginCode != b.read().pluginCode, "  and still get different plugin codes");
    }

    // ---------------------------------------------------------------- the exporter's fallbacks
    //
    // Each of these is a silent-divergence risk: get a default wrong and the template binary and the
    // compiling exporter derive different FUIDs from the same panel, with nothing to show for it.

    {
        TempPanel bare { R"JSON({ "name": "Bare", "panelGuid": "abc-123", "controls": [] })JSON" };
        const auto id = bare.read();
        check (id.valid, "a panel with no exportSettings still derives an identity");
        check (id.identity.vendorName == "Modus Operandi", "  vendor falls back to Modus Operandi");
        check (id.identity.manufacturerCode == "MdOp", "  manufacturer code falls back to MdOp");
        check (id.identity.version == "1.0.0", "  version falls back to 1.0.0");
        check (id.identity.productName == "Bare", "  product name falls back to the panel's name");
    }

    {
        TempPanel unnamed { R"JSON({ "panelGuid": "abc-123", "controls": [] })JSON", "Custom Name.conspire" };
        check (unnamed.read().identity.productName == "CONspire Custom Name",
               "with no name at all, the product name is built from the file name");
    }

    {
        TempPanel shortCode { juce::String (kPanel).replace ("\"manufacturerCode\": \"MdOp\"",
                                                            "\"manufacturerCode\": \"Ab\"") };
        check (shortCode.read().identity.manufacturerCode == "Abxx",
               "a short manufacturer code is padded with 'x' to four, as the exporter pads it");
    }

    {
        TempPanel named { juce::String (kPanel).replace ("\"pluginName\": \"GAIA Filter\"",
                                                         "\"pluginName\": \"Override\"") };
        check (named.read().identity.productName == "Override",
               "exportSettings.pluginName wins over the panel's own name");
    }

    // ---------------------------------------------------------------- refusing to guess

    {
        TempPanel noGuid { R"JSON({ "name": "No GUID", "controls": [] })JSON" };
        check (! noGuid.read().valid,
               "a panel with no GUID yields no identity — the binary keeps its compiled-in one");
    }

    {
        TempPanel broken { "{ this is not json" };
        check (! broken.read().valid, "an unparseable panel yields no identity rather than throwing");
    }

    {
        // Two panels beside one binary has no right answer, and picking one would mean a plugin
        // whose FUID changes when somebody drops a file in the folder.
        TempPanel two { kPanel };
        two.directory.getChildFile ("second.conspire").replaceWithText (kPanel);
        check (! two.read().valid, "two panels beside the module is refused, not guessed at");
    }

    {
        const auto empty = juce::File::getSpecialLocation (juce::File::tempDirectory)
                               .getChildFile ("conspire-sidecar-empty-" + juce::String (juce::Random::getSystemRandom().nextInt (1 << 30)));
        empty.createDirectory();
        check (! conspire::exporter::readIdentityBesideModule (empty.getChildFile ("x.vst3")).valid,
               "no panel beside the module yields no identity");
        empty.deleteRecursively();
    }

    // ---------------------------------------------------------------- the VST3 bundle layout
    //
    // A Windows VST3 is Foo.vst3/Contents/x86_64-win/Foo.vst3. A panel next to the binary would be
    // three levels below where a user would ever put one, so the bundle root and Contents/Resources
    // are searched too.

    {
        const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory)
                              .getChildFile ("conspire-bundle-" + juce::String (juce::Random::getSystemRandom().nextInt (1 << 30)));
        const auto bundle = root.getChildFile ("CONspirePlayer.vst3");
        const auto archDir = bundle.getChildFile ("Contents").getChildFile ("x86_64-win");
        archDir.createDirectory();
        const auto binary = archDir.getChildFile ("CONspirePlayer.vst3");
        binary.replaceWithText ("not really a dll");

        // At the bundle root, which is where a user would drop it.
        bundle.getChildFile ("panel.conspire").replaceWithText (kPanel);
        check (conspire::exporter::readIdentityBesideModule (binary).valid,
               "a panel at the VST3 bundle root is found from the nested binary");

        // Contents/Resources, the VST3 convention.
        bundle.getChildFile ("panel.conspire").deleteFile();
        const auto resources = bundle.getChildFile ("Contents").getChildFile ("Resources");
        resources.createDirectory();
        resources.getChildFile ("panel.conspire").replaceWithText (kPanel);
        check (conspire::exporter::readIdentityBesideModule (binary).valid,
               "  and one in Contents/Resources is found too");

        // Nearest wins: a panel beside the binary beats the one further out.
        const auto near = juce::String (kPanel).replace ("7f3a1c22", "cafe9999");
        archDir.getChildFile ("panel.conspire").replaceWithText (near);
        const auto nearest = conspire::exporter::readIdentityBesideModule (binary);
        const auto expected = conspire::exporter::identityFromPanelDocument (juce::JSON::parse (near), {});
        check (nearest.pluginCode == expected.pluginCode,
               "  a panel beside the binary wins over one further out");

        // An ambiguous directory refuses rather than silently resolving to the next candidate.
        archDir.getChildFile ("second.conspire").replaceWithText (kPanel);
        check (! conspire::exporter::readIdentityBesideModule (binary).valid,
               "  two panels in the nearest directory refuses, rather than falling through");

        root.deleteRecursively();
    }

    // ---------------------------------------------------------------- the other identifiers
    //
    // CLAP and LV2 have no fixed-id contract at all, which is why they were already named as the
    // easy half. They come from the same derivation, so they ride along for free.

    {
        TempPanel panel { kPanel };
        const auto id = panel.read();
        check (id.identity.clapId.startsWith ("com.modus-operandi.gaia-filter."),
               "the CLAP id is derived from the same GUID: " + id.identity.clapId);
        check (id.identity.auSubtype.isNotEmpty() && id.identity.auSubtype != id.identity.pluginCode,
               "the AU subtype is derived too, and is independent of the plugin code");
    }

    // ---------------------------------------------------------------- the CLAP template
    //
    // A prebuilt .clap fills its descriptor from the panel beside it (ClapSidecarIdentity.h). The
    // id must be the one a per-panel build of the same panel bakes (the compiling exporter passes
    // identity.clapId as CE_CLAP_ID), or a session saved against one export stops finding the other.
    {
        TempPanel panel { kPanel };
        const auto sidecar = panel.read();
        const auto descriptor = conspire::clapDescriptorFrom (sidecar);
        const auto compiled = conspire::exporter::deriveIdentity ("7f3a1c22-90ab-4d0e-9c11-5e6b2f88a301",
                                                                "GAIA Filter", "Modus Operandi", "MdOp", "1.0.0");
        check (descriptor.valid && descriptor.id == compiled.clapId.toStdString(),
               "the CLAP descriptor's id is the one a per-panel build bakes: " + juce::String (descriptor.id));
        check (descriptor.name == "GAIA Filter" && descriptor.vendor == "Modus Operandi" && descriptor.version == "1.0.0",
               "  with the panel's product name, vendor and version");

        TempPanel noGuid { R"JSON({ "name": "Nameless", "controls": [] })JSON" };
        check (! conspire::clapDescriptorFrom (noGuid.read()).valid,
               "a panel with no GUID gives no descriptor, so the template reports no plugin");
    }

    // ---------------------------------------------------------------- the LV2 template
    //
    // A prebuilt .lv2 reports the URI of the panel beside it (Lv2SidecarIdentity.h). It must be the
    // one the compiling exporter passes as CE_LV2_URI, urn:conspire:<clapId>, or a session saved
    // against one build stops finding the other. Unlike the CLAP, a template with no panel keeps
    // its compiled identity: the template build generates its own Turtle files from the bare binary.
    {
        TempPanel panel { kPanel };
        const auto sidecar = panel.read();
        const auto lv2 = conspire::lv2IdentityFrom (sidecar);
        check (lv2.valid && lv2.uri == "urn:conspire:" + sidecar.identity.clapId.toStdString(),
               "the LV2 URI is urn:conspire: and the CLAP id, as the compiling exporter passes it: " + juce::String (lv2.uri));
        check (lv2.uri == "urn:conspire:com.modus-operandi.gaia-filter.983f0fe7", "  pinned, so a change to the rule shows here");
        check (lv2.name == "GAIA Filter" && lv2.vendor == "Modus Operandi" && lv2.version == "1.0.0",
               "  with the panel's product name, vendor and version");

        TempPanel noGuid { R"JSON({ "name": "Nameless", "controls": [] })JSON" };
        check (! conspire::lv2IdentityFrom (noGuid.read()).valid,
               "a panel with no GUID gives no LV2 identity, so the compiled one stands");
    }

    // ---------------------------------------------------------------- reading only the top level
    //
    // Identity is read while a host scans, so the reader skips everything but the three members it
    // needs instead of building the panel (topLevelMembers). Skipping must never change the answer.
    {
        const auto members = [] (const char* json)
        {
            return conspire::exporter::topLevelMembers (json, json + std::strlen (json), { "panelGuid", "name", "exportSettings" });
        };

        const auto fast = members (kPanel);
        const auto full = juce::JSON::parse (kPanel);
        check (fast.isObject() && fast["panelGuid"] == full["panelGuid"] && fast["name"] == full["name"]
                   && juce::JSON::toString (fast["exportSettings"]) == juce::JSON::toString (full["exportSettings"]),
               "the top-level reader gives the members a full parse gives");
        check (! fast.hasProperty ("controls"), "  and builds none of the rest");

        // Brackets and quotes inside strings, a nested member of the same name, a member after them,
        // and escapes: the places a bracket counter goes wrong.
        const auto tricky = members (R"JSON({
          "controls": [ { "name": "not me", "text": "} ] { [ "quoted" \\" }, 1.5e3, true, null ],
          "name": "Tr\u00e4cky \"one\"",
          "panelGuid": "g-1"
        })JSON");
        check (tricky["name"].toString() == juce::String::fromUTF8 ("Tr\xc3\xa4" "cky \"one\"") && tricky["panelGuid"] == "g-1",
               "  past strings full of brackets and quotes, and not fooled by a nested 'name'");

        check (members ("{ \"panelGuid\": \"g\", \"name\": \"a\", \"exportSettings\": {}, \"controls\": [ unparsed }").isObject(),
               "  it stops once it has every member, and reads nothing after them");
        check (! members ("{ \"panelGuid\": \"g\", \"name\": \"a\", \"controls\": [").isObject(),
               "  cut off before it has them all is refused, for the caller to read more");
        check (members ("\xEF\xBB\xBF{ \"panelGuid\": \"bom\" }")["panelGuid"] == "bom", "  a UTF-8 byte order mark is skipped");
        check (! members ("{ \"name\": \"a\" ").isObject() && ! members ("[1]").isObject() && ! members ("{ \"a\" 1 }").isObject(),
               "  anything it cannot follow is refused, for the full parse to decide");

        // A document the fast reader refuses still reads, through the full parse: JUCE's parser takes
        // a single-quoted value, which this reader does not follow past a comma inside it.
        const char* singleQuotedJson = "{ \"panelGuid\": 'single, quoted', \"name\": \"Single\", \"controls\": [] }";
        check (! members (singleQuotedJson).isObject() && juce::JSON::parse (singleQuotedJson).isObject(),
               "  (a single-quoted value with a comma: refused here, read by JUCE)");
        TempPanel singleQuoted { singleQuotedJson };
        check (singleQuoted.read().valid, "a panel only the full parser can read still gives an identity");

        // Members past the 64 KB head the reader takes first: found by reading the rest.
        juce::String late { "{ \"controls\": [ \"" };
        late << juce::String::repeatedString ("x", 100 * 1024)
             << "\" ], \"name\": \"Late\", \"panelGuid\": \"late-guid\", \"exportSettings\": { \"vendor\": \"Far\" } }";
        TempPanel farDown { late };
        const auto farIdentity = farDown.read();
        check (farIdentity.valid && farIdentity.identity.productName == "Late" && farIdentity.identity.vendorName == "Far",
               "members past the head of a large panel are still found");
    }

    if (failures == 0)
    {
        std::cout << "--------------------\nALL PASS" << std::endl;
        return 0;
    }

    std::cout << "--------------------\n" << failures << " FAILED" << std::endl;
    return 1;
}
