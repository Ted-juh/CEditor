#pragma once
//
// DeviceProfileEngine.h — the part of the device-profile engine HoSTage's hardware parts use, over
// the device-profile core (CE/core/deviceprofile), which already builds every outgoing message,
// request, identity reply and dump of a profile without the old framework.
//
// ported: HardwareDiscovery.h and HardwarePageProfile.h used CE/src/DeviceProfile's whole
// DeviceProfileEngine (some 3,500 lines on the old framework). They ask it eight things, and this
// answers those eight with the old names and result shapes, so the hardware code ports unchanged:
// loadFromJson, hasErrors, getProfileId, variableValue, matchIdentityReply, compileSetParameter,
// dumpDefinitionIds, compileDeviceRequest and parseDumpMessage. What it does not do:
//   - validation is the checks these callers rely on (an object with an id; every parameter with an
//     id and a known message recipe; requests and dumps with ids), not the old engine's full set;
//   - a transaction carries its messages and send policy; displayedValue and encodedValueHex are
//     left empty (nothing in HoSTage read them);
//   - parseDumpMessage says whether a message is a whole dump; a dump of several messages is put
//     together by the caller (HostService_5's hardware read) from collectionId, expectedMessages
//     and endsWith.

#include "HostTypes.h"

#include <ControlChange.h>
#include <Decode.h>
#include <Dump.h>
#include <Identity.h>
#include <Request.h>
#include <Wire.h>

namespace conspire::device
{
struct MidiMessageSpec
{
    std::string kind;
    std::vector<int> bytes;
    int delayAfterMs = 0;
};

struct MidiTransaction
{
    std::string transactionId;
    std::string deviceRole;
    std::string parameterId;
    cv::Value semanticValue;
    std::vector<MidiMessageSpec> messages;
    std::string displayedValue;
    double normalizedValue = 0.0;
    std::string encodedValueHex;
    std::string checksumStatus;
    std::string sendPolicyMode = "continuous";
    bool coalesce = true;
    int minIntervalMs = 0;
    bool sendFinalOnRelease = true;
    bool realtimeSafe = true;
};

struct CompileResult
{
    bool ok = false;
    std::string error;
    MidiTransaction transaction;
};

struct DeviceRequestResult
{
    bool ok = false;
    std::string error;
    std::string requestId;
    std::string name;
    std::string expectedResponseKind = "dump";
    std::string expectedDumpId;
    std::string nextStartupRequestId;
    std::string continueRequestId;
    int timeoutMs = 2000;
    int retries = 0;
    MidiTransaction transaction;
};

struct IdentityMatchResult
{
    bool ok = false;
    bool isIdentityReply = false;
    bool matched = false;
    std::string error;
    cv::Value values;
};

struct DumpParseResult
{
    bool ok = false;
    std::string error;
    std::string dumpId;
    cv::Value values;
    bool complete = false;
    // From the dump's "completion": a dump that is one of several messages names its collection,
    // how many messages make it, and the dump that ends it (when the instrument decides the size).
    std::string collectionId, endsWith;
    int expectedMessages = 1;
};

class DeviceProfileEngine
{
public:
    bool loadFromJson (const std::string& json, std::string& error)
    {
        profile = {};
        errors.clear();
        loaded = false;
        try
        {
            auto document = cv::parse (json);
            if (! document.isObject()) { error = "The device profile is not a JSON object."; return false; }
            profile = document.asObject();
        }
        catch (const std::exception& e) { error = e.what(); return false; }
        loaded = true;
        validate();
        return true;
    }

    bool hasErrors() const { return ! loaded || ! errors.empty(); }
    const std::vector<std::string>& validationErrors() const { return errors; }
    std::string getProfileId() const { return text (profile, "id"); }

    cv::Value variableValue (const std::string& name) const
    {
        const auto* variables = profile.find ("variables");
        if (variables == nullptr || ! variables->isObject()) return {};
        const auto* found = variables->asObject().find (name);
        return found != nullptr ? *found : cv::Value();
    }

    IdentityMatchResult matchIdentityReply (const std::string& hex) const
    {
        IdentityMatchResult result;
        if (hasErrors()) { result.error = "Profile has validation errors"; return result; }
        std::vector<std::uint8_t> bytes;
        try { bytes = wire::parseHex (hex); }
        catch (const std::exception& e) { result.error = e.what(); return result; }
        if (bytes.size() < 11 || bytes[0] != 0xf0 || bytes[1] != 0x7e || bytes[3] != 0x06 || bytes[4] != 0x02 || bytes.back() != 0xf7)
        { result.error = "Not an identity reply"; return result; }
        result.isIdentityReply = true;
        try { result.values = cv::Value (identityReply (profile, bytes)); }
        catch (const std::exception& e) { result.ok = true; result.error = e.what(); return result; }
        result.ok = result.matched = true;
        return result;
    }

    CompileResult compileSetParameter (const std::string& deviceRole, const std::string& parameterId,
                                       const cv::Value& value, bool /*dryRun*/) const
    {
        if (hasErrors()) return { false, "Profile has validation errors", {} };
        const auto* parameter = findIn ("parameters", parameterId);
        if (parameter == nullptr) return { false, "Unknown parameter: " + parameterId, {} };
        if (const auto* access = parameter->find ("access"); access != nullptr && access->isObject())
            if (const auto* canWrite = access->asObject().find ("canWrite"); canWrite != nullptr && canWrite->isBool() && ! canWrite->asBool())
                return { false, "Parameter is read-only: " + parameterId, {} };
        const auto recipeId = text (*parameter, "messageRecipe");
        const auto* recipe = findIn ("messageRecipes", recipeId);
        if (recipe == nullptr) return { false, "Unknown message recipe: " + recipeId, {} };

        MidiTransaction transaction;
        transaction.transactionId = "dry_tx";
        transaction.deviceRole = deviceRole;
        transaction.parameterId = parameterId;
        transaction.semanticValue = value;
        try
        {
            const auto kind = text (*recipe, "kind");
            if (kind == "sysex")
            {
                const auto bytes = sysexBytes (profile, *parameter, *recipe, value);
                transaction.messages.push_back ({ "sysex", { bytes.begin(), bytes.end() }, 0 });
            }
            else if (kind == "cc" || kind == "ccSequence" || kind == "nrpn" || kind == "rpn")
            {
                const auto delay = std::max (0, number (*recipe, "messageDelayAfterMs", number (*recipe, "delayAfterMs", 0)));
                for (const auto& cc : controlChanges (profile, *parameter, *recipe, value))
                    transaction.messages.push_back ({ "cc", { cc[0], cc[1], cc[2] }, delay });
                if (! transaction.messages.empty()) transaction.messages.back().delayAfterMs = 0;
            }
            else return { false, "Unsupported message recipe kind: " + kind, {} };
        }
        catch (const std::exception& e) { return { false, e.what(), {} }; }

        if (const auto* sendPolicy = parameter->find ("sendPolicy"); sendPolicy != nullptr && sendPolicy->isObject())
        {
            const auto& policy = sendPolicy->asObject();
            const auto mode = text (policy, "mode");
            transaction.sendPolicyMode = ! mode.empty() ? mode : "continuous";
            transaction.coalesce = flag (policy, "coalesce", true);
            transaction.minIntervalMs = number (policy, "minIntervalMs", 0);
            transaction.sendFinalOnRelease = flag (policy, "sendFinalOnRelease", true);
        }
        if (const auto* access = parameter->find ("access"); access != nullptr && access->isObject())
            transaction.realtimeSafe = flag (access->asObject(), "realtimeSafe", true);
        return { true, {}, std::move (transaction) };
    }

    std::vector<std::string> dumpDefinitionIds() const
    {
        std::vector<std::string> ids;
        if (const auto* dumps = profile.find ("dumpDefinitions"); dumps != nullptr && dumps->isArray())
            for (const auto& dump : dumps->asArray())
                if (dump.isObject())
                    if (const auto id = text (dump.asObject(), "id"); ! id.empty()) ids.push_back (id);
        return ids;
    }

    DeviceRequestResult compileDeviceRequest (const std::string& deviceRole, const std::string& requestId,
                                              const cv::Value& variables = {}) const
    {
        DeviceRequestResult result;
        if (hasErrors()) { result.error = "Profile has validation errors"; return result; }
        // A dump the profile defines is asked for by the request that answers with it.
        const auto* request = findIn ("requests", requestId);
        if (request == nullptr)
            if (const auto* requests = profile.find ("requests"); requests != nullptr && requests->isArray())
                for (const auto& candidate : requests->asArray())
                    if (candidate.isObject() && dumpOf (candidate.asObject()) == requestId) { request = &candidate.asObject(); break; }
        if (request == nullptr) { result.error = "Unknown device request: " + requestId; return result; }

        std::vector<std::uint8_t> bytes;
        try { bytes = requestBytes (profile, *request, variables.isObject() ? variables.asObject() : cv::Object()); }
        catch (const std::exception& e) { result.error = e.what(); return result; }

        result.requestId = text (*request, "id");
        result.name = text (*request, "name");
        result.expectedDumpId = dumpOf (*request);
        if (const auto* response = request->find ("response"); response != nullptr && response->isObject())
        {
            const auto& r = response->asObject();
            result.continueRequestId = text (r, "continueRequest");
            if (text (r, "kind") == "identity" || flag (r, "identity", false)) result.expectedResponseKind = "identity";
        }
        else result.continueRequestId = text (*request, "continueRequest");
        result.timeoutMs = number (*request, "timeoutMs", 2000);
        result.retries = number (*request, "retries", 0);

        auto kind = text (*request, "kind");
        if (kind.empty()) kind = ! bytes.empty() && bytes[0] == 0xf0 ? "sysex" : "raw";
        auto& transaction = result.transaction;
        transaction.transactionId = "request_" + result.requestId;
        transaction.deviceRole = deviceRole;
        transaction.parameterId = result.requestId;
        transaction.semanticValue = true;
        transaction.messages.push_back ({ kind, { bytes.begin(), bytes.end() }, number (*request, "delayAfterMs", 0) });
        transaction.displayedValue = ! result.name.empty() ? result.name : result.requestId;
        transaction.normalizedValue = 1.0;
        transaction.sendPolicyMode = "request";
        transaction.coalesce = false;
        transaction.minIntervalMs = number (*request, "minIntervalMs", 0);
        transaction.realtimeSafe = false;
        result.ok = true;
        return result;
    }

    DumpParseResult parseDumpMessage (const std::string& hex) const
    {
        DumpParseResult result;
        if (hasErrors()) { result.error = "Profile has validation errors"; return result; }
        try
        {
            const auto bytes = wire::parseHex (hex);
            result.values = cv::Value (dumpValues (profile, bytes, &result.dumpId));
            result.ok = true;
            if (const auto* dump = findIn ("dumpDefinitions", result.dumpId))
                if (const auto* c = dump->find ("completion"); c != nullptr && c->isObject())
                {
                    result.collectionId = text (c->asObject(), "collectionId");
                    result.endsWith = text (c->asObject(), "endsWith");
                    result.expectedMessages = std::max (1, number (c->asObject(), "expectedMessages", 1));
                }
            result.complete = result.collectionId.empty() && result.expectedMessages <= 1;
        }
        catch (const std::exception& e) { result.error = e.what(); }
        return result;
    }

private:
    cv::Object profile;
    std::vector<std::string> errors;
    bool loaded = false;

    static std::string text (const cv::Object& object, std::string_view key)
    {
        const auto* found = object.find (key);
        return found != nullptr && found->isString() ? found->asString() : std::string();
    }
    static int number (const cv::Object& object, std::string_view key, int fallback)
    {
        const auto* found = object.find (key);
        return found != nullptr && found->isNumber() ? (int) found->asNumber() : fallback;
    }
    static bool flag (const cv::Object& object, std::string_view key, bool fallback)
    {
        const auto* found = object.find (key);
        return found != nullptr && found->isBool() ? found->asBool() : fallback;
    }
    static std::string dumpOf (const cv::Object& request)
    {
        if (const auto* response = request.find ("response"); response != nullptr && response->isObject())
        {
            auto dump = text (response->asObject(), "dump");
            if (dump.empty() && text (response->asObject(), "kind") == "bulkDump") dump = text (response->asObject(), "collectionId");
            return dump;
        }
        return text (request, "expectedDump");
    }

    const cv::Object* findIn (std::string_view list, const std::string& id) const
    {
        const auto* items = profile.find (list);
        if (items == nullptr || ! items->isArray()) return nullptr;
        for (const auto& item : items->asArray())
            if (item.isObject() && text (item.asObject(), "id") == id) return &item.asObject();
        return nullptr;
    }

    void validate()
    {
        if (getProfileId().empty()) errors.push_back ("Profile has no id");
        if (const auto* parameters = profile.find ("parameters"); parameters != nullptr && parameters->isArray())
            for (const auto& item : parameters->asArray())
            {
                if (! item.isObject() || text (item.asObject(), "id").empty()) { errors.push_back ("A parameter has no id"); continue; }
                const auto recipe = text (item.asObject(), "messageRecipe");
                if (! recipe.empty() && findIn ("messageRecipes", recipe) == nullptr)
                    errors.push_back ("Unknown message recipe: " + recipe);
            }
        for (const auto* list : { "requests", "dumpDefinitions", "messageRecipes" })
            if (const auto* items = profile.find (list); items != nullptr && items->isArray())
                for (const auto& item : items->asArray())
                    if (! item.isObject() || text (item.asObject(), "id").empty())
                        errors.push_back (std::string ("An entry of ") + list + " has no id");
    }
};
}
