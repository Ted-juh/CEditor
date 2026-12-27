#pragma once

#include <juce_core/juce_core.h>

#include <unordered_map>

namespace conspire::device
{
struct ValidationMessage
{
    enum class Level
    {
        info,
        warning,
        error
    };

    Level level = Level::info;
    juce::String path;
    juce::String message;
};

struct MidiMessageSpec
{
    juce::String kind;
    juce::Array<int> bytes;
    int delayAfterMs = 0;
};

struct MidiTransaction
{
    juce::String transactionId;
    juce::String deviceRole;
    juce::String parameterId;
    juce::var semanticValue;
    juce::Array<MidiMessageSpec> messages;
    juce::String displayedValue;
    double normalizedValue = 0.0;
    juce::String encodedValueHex;
    juce::String checksumStatus;
    juce::String sendPolicyMode = "continuous";
    bool coalesce = true;
    int minIntervalMs = 0;
    bool sendFinalOnRelease = true;
    bool realtimeSafe = true;
};

struct CompileResult
{
    bool ok = false;
    juce::String error;
    MidiTransaction transaction;
};

/**
 * The result of building a dump message from current values — `ce.device.buildDump`'s encode side.
 *
 * The decode direction (parseDumpMessage) has existed for a long time; this is its inverse, and the
 * asymmetry was user-visible: a script could read a patch out of a synth and had no way to assemble
 * one to send back. `unmappedParameters` is reported rather than treated as an error, because a
 * panel that binds forty of a dump's sixty parameters is the normal case, not a broken one — those
 * bytes keep whatever `defaultByte` the definition gives them.
 */
struct DumpBuildResult
{
    bool ok = false;
    juce::String error;
    juce::String dumpId;
    juce::String dumpName;
    juce::Array<int> bytes;
    juce::String hex;
    juce::String checksumStatus = "none";
    juce::StringArray unmappedParameters;   // in the definition, absent from the values given
    juce::StringArray unknownParameters;    // values given that the definition does not carry
};

struct DeviceRequestResult
{
    bool ok = false;
    juce::String error;
    juce::String requestId;
    juce::String name;
    juce::String expectedResponseKind = "dump";
    juce::String expectedDumpId;
    juce::String nextStartupRequestId;
    juce::String continueRequestId;
    int timeoutMs = 2000;
    int retries = 0;
    MidiTransaction transaction;
};

struct IdentityMatchResult
{
    bool ok = false;
    bool isIdentityReply = false;
    bool matched = false;
    juce::String error;
    juce::String deviceIdHex;
    juce::String manufacturerIdHex;
    juce::String familyCodeHex;
    juce::String modelNumberHex;
    juce::String revisionHex;
    juce::var values;
};

struct ProfileTestResult
{
    juce::String name;
    bool passed = false;
    juce::String kind = "parameter";
    juce::String expectedHex;
    juce::String actualHex;
    juce::var expectedValues;
    juce::var actualValues;
    juce::String error;
};

struct DumpParseResult
{
    bool ok = false;
    juce::String error;
    juce::String dumpId;
    juce::String dumpName;
    juce::String checksumStatus = "none";
    juce::var values;
    juce::String matchStatus = "unknown";
    bool complete = false;
    int expectedMessageCount = 1;
    int receivedMessageCount = 1;
    int expectedBytes = 0;
    int receivedBytes = 0;
    juce::var completion;
    juce::var diagnostics;
    juce::var partialFailures;
};

struct DumpCollectionResult
{
    bool ok = false;
    bool complete = false;
    juce::String status = "empty";
    juce::String error;
    juce::String collectionId;
    int expectedMessageCount = 0;
    int receivedMessageCount = 0;
    int parsedMessageCount = 0;
    int failedMessageCount = 0;
    int expectedBytes = 0;
    int receivedBytes = 0;
    juce::var values;
    juce::var messages;
    juce::var receivedRanges;
    juce::var missingRanges;
    juce::var duplicateRanges;
    juce::var diagnostics;
};

class DeviceProfileEngine
{
public:
    bool loadFromFile (const juce::File& file, juce::String& error);
    bool loadFromJson (const juce::String& json, juce::String& error);

    [[nodiscard]] juce::String getProfileId() const;
    [[nodiscard]] juce::String getProfileName() const;

    /**
     * What a picker needs to show this profile without loading its parameters into the UI: maker,
     * family, how many parameters, what kind of messages it sends, whether it can read the synth
     * back, recall presets and recognise the synth, the document it was read from, and whether it
     * has been checked on a real instrument. Every value is read from the profile as it is; nothing
     * is inferred. Sent with each entry of listProfiles.
     */
    [[nodiscard]] juce::var getCatalogSummary() const;
    [[nodiscard]] juce::String getDefaultSyncDirection() const;
    [[nodiscard]] const juce::Array<ValidationMessage>& getValidationMessages() const { return validationMessages; }
    [[nodiscard]] bool hasErrors() const;

    /**
     * Assemble a dump message for `dumpId` from semantic parameter values.
     *
     * The exact inverse of parseDumpMessage, and deliberately built from the same pieces so the two
     * cannot drift: `validateAndEncodeValue` is the same encoder a knob move uses,
     * `parsePatternBytes` builds the same prefix/suffix the parser matches, and the checksum comes
     * from the shared `ce::checksums` table the verifier reads. A dump this produces is required to
     * parse back to the values it was given — asserted directly in DeviceProfileEngineTests, which
     * is the only assertion here that really matters.
     *
     * `values` is keyed by parameter id, holding SEMANTIC values (what a script sees), not raw bytes.
     */
    [[nodiscard]] DumpBuildResult buildDumpMessage (const juce::String& dumpId,
                                                    const juce::var& values) const;

    /**
     * Every dump this profile declares, in the order it declares them.
     *
     * Added for Total Recall S3, which needs to capture a whole patch into the DAW session without
     * a script naming a dump first: the plugin has to ask the profile what patches exist. Order is
     * the profile's own, and it matters on restore — a device with a common block and per-part
     * blocks wants the common block sent first, and the profile author is the only one who knows.
     */
    [[nodiscard]] juce::StringArray dumpDefinitionIds() const;

    /**
     * The template variables a dump is addressed by, without the `$`: every `$name` in its
     * matcher's prefix and suffix, and in the template of each request that fetches it (its
     * `requestRecipe`, and any request whose response names it). No duplicates.
     *
     * A fact about the profile, not a judgement: the exported plugin uses it, with
     * presetSlotVariables, to recognise a dump that addresses the synth's stored memory (the AN1x
     * `userVoice` bulk is `... 11 $slot 00`) and must never be written back by Total Recall.
     */
    [[nodiscard]] juce::StringArray dumpAddressVariables (const juce::String& dumpId) const;

    /**
     * The variables this profile uses to name a stored preset slot: the preset-recall vocabulary
     * compilePresetRecall substitutes (`slot`, `program`, `bankMsb`, `bankLsb`), plus any
     * `slotVariable` declared by `presetBrowser` or `presets.nameRequest`.
     */
    [[nodiscard]] juce::StringArray presetSlotVariables() const;

    CompileResult compileSetParameter (const juce::String& deviceRole,
                                       const juce::String& parameterId,
                                       const juce::var& value,
                                       bool dryRun = true) const;

    DeviceRequestResult compileDeviceRequest (const juce::String& deviceRole,
                                              const juce::String& requestId = {},
                                              const juce::var& variables = {}) const;

    DeviceRequestResult compileIdentityRequest (const juce::String& deviceRole) const;

    /**
     * The profile's preset-recall action for a slot.
     *
     * Mirrors localCompilePresetRecall in deviceProfileLocalEngine.js — the two have to agree, or a
     * preset recalled from the editor and the same preset recalled from the exported plugin address
     * different patches. Handles the three kinds the schema defines: `pc` (a bare Program Change),
     * `bankPc` (CC 0 / CC 32 / PC), and `sysex` (a template with $slot / $program / $bank /
     * $bankMsb / $bankLsb and an optional $checksum).
     *
     * The engine knew nothing about presets before this: the exported plugin could not recall one
     * window-closed, and a script had no way to ask for it.
     */
    CompileResult compilePresetRecall (const juce::String& deviceRole, int slot) const;

    /** Which bank a slot falls in, and the Program Change number it maps to. */
    struct PresetSlotInfo
    {
        bool inBank = false;
        juce::String bankId, bankLabel, role, category, catalogName;
        bool writable = true;
        int program = 0;
        int bankIndex = 0;                // which bank, from 0, in the order the profile lists them
        int bankMsb = -1, bankLsb = -1;   // -1 = the bank declares none
    };
    [[nodiscard]] PresetSlotInfo presetSlotInfo (int slot) const;
    IdentityMatchResult matchIdentityReply (const juce::String& hex) const;

    /**
     * The Universal Identity Reply the profile's `identity` block describes, sent as device
     * `deviceId`: matchIdentityReply's inverse, the way buildDumpMessage is parseDumpMessage's, and
     * built so the one accepts what the other produces. The revision is the block's own, or four
     * zero bytes when it gives none. Empty when the profile declares no identity.
     */
    [[nodiscard]] juce::Array<int> buildIdentityReply (int deviceId) const;

    /**
     * The addressed-memory protocol a profile speaks, when it speaks one — the Roland DT1 / RQ1
     * shape: a write recipe whose template is a header, `$address`, `$encodedValue`, `$checksum`,
     * F7, and a request recipe whose template is a header, `$address`, `$size`, `$checksum`, F7,
     * both checksummed from the address to the end of the value.
     *
     * The headers are the template bytes before `$address`, with each `$variable` resolved; the
     * positions that came from a variable are listed, because those are the bytes a device matches
     * against its own setting (the device id) rather than as constants.
     */
    struct AddressedProtocol
    {
        bool ok = false;
        juce::Array<int> writeHeader;
        juce::Array<int> requestHeader;
        juce::Array<int> writeVariablePositions;
        juce::Array<int> requestVariablePositions;
        int addressBytes = 4;
        int sizeBytes = 4;
        juce::String checksumType;
        int checksumOffset = 0xa5;
        int checksumBytes = 1;
    };
    [[nodiscard]] AddressedProtocol addressedProtocol() const;

    /** A profile variable's value (`deviceId`, `channel` …) as a template's `$name` resolves it;
        void when the profile has no such variable. */
    [[nodiscard]] juce::var variableValue (const juce::String& name) const { return resolveVariable (name); }

    DumpParseResult parseDumpMessage (const juce::String& hex) const;
    DumpCollectionResult collectDumpMessages (const juce::StringArray& hexMessages) const;

    juce::var listParameterDescriptors() const;
    juce::var getPresetBrowser() const;
    juce::var getTiming() const;
    juce::Array<ProfileTestResult> runTests() const;

    static juce::String bytesToHex (const juce::Array<int>& bytes);
    static juce::String transactionToHex (const MidiTransaction& transaction);

private:
    juce::var profile;
    juce::Array<ValidationMessage> validationMessages;

    // Parameters and message recipes by id, built once per load. A generated profile has one recipe
    // per parameter, and a KRONOS drum kit has 20,352 of each: found by searching the list, validating
    // that one profile compared some two hundred million ids, and every DeviceProfileService loads
    // the whole library. The first entry with an id wins, as the search it replaces did.
    std::unordered_map<juce::String, const juce::DynamicObject*> parametersById;
    std::unordered_map<juce::String, const juce::DynamicObject*> recipesById;

    void indexProfile();
    void validate();
    void addValidation (ValidationMessage::Level level,
                        const juce::String& path,
                        const juce::String& message);

    [[nodiscard]] const juce::DynamicObject* profileObject() const;
    [[nodiscard]] const juce::DynamicObject* findParameter (const juce::String& parameterId) const;
    [[nodiscard]] const juce::DynamicObject* findMessageRecipe (const juce::String& recipeId) const;
    [[nodiscard]] const juce::DynamicObject* findDeviceRequest (const juce::String& requestId) const;
    /** The request that asks for a dump the profile defines, or nullptr. */
    [[nodiscard]] const juce::DynamicObject* findRequestForDump (const juce::String& dumpId) const;
    [[nodiscard]] const juce::DynamicObject* findDumpDefinition (const juce::String& dumpId) const;
    [[nodiscard]] juce::var resolveVariable (const juce::String& name) const;
    [[nodiscard]] juce::String defaultStartupRequestId() const;
    [[nodiscard]] juce::String nextStartupRequestId (const juce::String& requestId) const;

    DumpParseResult parseDumpWithDefinition (const juce::DynamicObject& dump, const juce::Array<int>& bytes) const;
    juce::Result decodeDumpParameterValue (const juce::DynamicObject& parameter,
                                           const juce::Array<int>& bytes,
                                           int offset,
                                           juce::var& semanticValue,
                                           const juce::var& codecOverride = {}) const;

    CompileResult compileWithParameter (const juce::String& deviceRole,
                                        const juce::DynamicObject& parameter,
                                        const juce::var& value,
                                        bool dryRun) const;

    juce::Result validateAndEncodeValue (const juce::DynamicObject& parameter,
                                         const juce::var& inputValue,
                                         juce::var& semanticValue,
                                         juce::Array<int>& encodedBytes,
                                         double& normalizedValue,
                                         juce::String& displayedValue) const;

    CompileResult compileCc (const juce::String& deviceRole,
                             const juce::DynamicObject& parameter,
                             const juce::DynamicObject& recipe,
                             const juce::var& semanticValue,
                             const juce::Array<int>& encodedBytes,
                             double normalizedValue,
                             const juce::String& displayedValue,
                             bool dryRun) const;

    // NRPN and RPN are ONE builder. They differ only in which pair of controllers selects the
    // parameter number — 99/98 for an NRPN, 101/100 for an RPN — and in the null that closes it.
    // Everything else (channel, 7- vs 14-bit value on CC 6/38, the delays) is identical, so a second
    // copy would be a second place for the value handling to drift.
    CompileResult compileParameterNumber (const juce::String& deviceRole,
                                          const juce::DynamicObject& parameter,
                                          const juce::DynamicObject& recipe,
                                          const juce::var& semanticValue,
                                          const juce::Array<int>& encodedBytes,
                                          double normalizedValue,
                                          const juce::String& displayedValue,
                                          bool dryRun,
                                          int selectMsbController,
                                          int selectLsbController,
                                          const juce::String& label) const;

    CompileResult compileSysex (const juce::String& deviceRole,
                                const juce::DynamicObject& parameter,
                                const juce::DynamicObject& recipe,
                                const juce::var& semanticValue,
                                const juce::Array<int>& encodedBytes,
                                double normalizedValue,
                                const juce::String& displayedValue,
                                bool dryRun) const;

    // Several CCs on one channel, each a fixed number or one of the encoded value's bytes: a 14-bit
    // CC pair, an NRPN sending its data LSB first, a Ctrlr Multi message.
    CompileResult compileCcSequence (const juce::String& deviceRole,
                                     const juce::DynamicObject& parameter,
                                     const juce::DynamicObject& recipe,
                                     const juce::var& semanticValue,
                                     const juce::Array<int>& encodedBytes,
                                     double normalizedValue,
                                     const juce::String& displayedValue,
                                     bool dryRun) const;
};
}
