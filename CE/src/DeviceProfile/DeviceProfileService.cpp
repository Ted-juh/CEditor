// Core: construction, profile loading (files + internal test profiles),
// profile source / parameter editor API, tests, runtime state, monitor and
// diagnostics queries, engine/profile-id resolution, event emission.

#include "DeviceProfileService.h"
#include "DeviceProfileServiceInternal.h"
#include "../AtomicFileWrite.h"

#include <algorithm>
#include <functional>
#include <map>
#include <memory>
#include <mutex>

namespace conspire::device
{

namespace
{
// Every service alive in this process — one per plug-in instance — so one can tell whether a reply
// arriving on a MIDI input it shares with another is the other's (replyBelongsToAnotherInstance).
// Services live and are used on the message thread; the lock guards the list.
struct LiveServices
{
    std::mutex lock;
    std::vector<DeviceProfileService*> all;
};

LiveServices& liveServices()
{
    static LiveServices services;
    return services;
}

/*  A profile file's engine, loaded once for every service in the process that loads that file
    unchanged. Each plug-in instance has a service of its own, and each scans the whole profiles
    folder: two GAIA instances held every profile there twice, 9.4 MB apiece (the AN1x's and the
    SH-201's included, for a GAIA panel). An engine is read-only once loaded (every question it
    answers is const), so services can share one, on any thread. Held weakly: the last service to
    let go of it frees it. */
std::shared_ptr<DeviceProfileEngine> sharedEngineForFile (const juce::File& file, juce::String& error)
{
    struct Entry { juce::Time modified; std::weak_ptr<DeviceProfileEngine> engine; };
    static std::mutex lock;
    static std::map<juce::String, Entry> cache;

    const auto path = file.getFullPathName();
    const auto modified = file.getLastModificationTime();
    {
        const std::scoped_lock held (lock);
        if (auto it = cache.find (path); it != cache.end() && it->second.modified == modified)
            if (auto engine = it->second.engine.lock()) return engine;
    }
    // Loaded outside the lock, so instances built at once on two threads load two files at once.
    auto engine = std::make_shared<DeviceProfileEngine>();
    if (! engine->loadFromFile (file, error))
        return nullptr;
    const std::scoped_lock held (lock);
    auto& entry = cache[path];
    if (entry.modified == modified)
        if (auto first = entry.engine.lock()) return first;   // another thread loaded it meanwhile
    entry = { modified, engine };
    return engine;
}
} // namespace
DeviceProfileService::DeviceProfileService (std::optional<RackPort> port) : rackPort (std::move (port))
{
    startUp();
}

DeviceProfileService::DeviceProfileService (const juce::var& panelDocument)
{
    if (panelDocument.isObject())
    {
        limitedToProfiles = true;
        wantedProfileIds = profileIdsNamedIn (panelDocument);
        // The default mapping below, and what a device nobody described is mapped to.
        wantedProfileIds.addIfNotAlreadyThere ("test-cc-synth");
        wantedProfileIds.addIfNotAlreadyThere ("generic-cc-dpd");
    }
    startUp();
}

juce::StringArray DeviceProfileService::profileIdsNamedIn (const juce::var& panelDocument)
{
    static const juce::Identifier profileIdKey ("profileId");
    juce::StringArray ids;
    std::function<void (const juce::var&)> walk = [&] (const juce::var& value)
    {
        if (auto* array = value.getArray())
        {
            for (const auto& item : *array)
                walk (item);
            return;
        }
        if (auto* object = value.getDynamicObject())
            for (const auto& property : object->getProperties())
            {
                if (property.name == profileIdKey && property.value.isString())
                    ids.addIfNotAlreadyThere (property.value.toString());
                else
                    walk (property.value);
            }
    };
    walk (panelDocument);
    ids.removeEmptyStrings();
    return ids;
}

bool DeviceProfileService::wantsProfileFile (const juce::File& file) const
{
    if (! limitedToProfiles)
        return true;
    static const juce::String suffix (".mo-device.json");
    const auto name = file.getFileName();
    return name.endsWithIgnoreCase (suffix) && wantedProfileIds.contains (name.dropLastCharacters (suffix.length()));
}

bool DeviceProfileService::wantProfile (const juce::String& profileId)
{
    if (! limitedToProfiles || profileId.isEmpty() || wantedProfileIds.contains (profileId))
        return false;
    wantedProfileIds.add (profileId);
    return true;
}

void DeviceProfileService::startUp()
{
    {
        const std::scoped_lock lock (liveServices().lock);
        liveServices().all.push_back (this);
    }
    loadInternalTestProfiles();

    if (! profiles.empty())
        roleMappings["mainSynth"].profileId = profiles.begin()->first;

    if (profiles.find ("test-cc-synth") != profiles.end())
        roleMappings["mainSynth"].profileId = "test-cc-synth";
}

DeviceProfileService::~DeviceProfileService()
{
    {
        const std::scoped_lock lock (liveServices().lock);
        auto& all = liveServices().all;
        all.erase (std::remove (all.begin(), all.end(), this), all.end());
    }
    if (publishedRequests.isNotEmpty())
        publishedRequestsFile.deleteFile();
    // MidiInput::stop waits for an in-flight callback. The callback resolves its role under
    // midiInputLock, so stopping while holding that lock can deadlock with it. Detach first.
    decltype (midiInputsByRole) inputsToStop;
    {
        const juce::ScopedLock lock (midiInputLock);
        inputsToStop.swap (midiInputsByRole);
    }

    for (auto& [role, input] : inputsToStop)
    {
        juce::ignoreUnused (role);
        if (input != nullptr)
            input->stop();
    }
}

void DeviceProfileService::setEventCallback (EventCallback callback)
{
    eventCallback = std::move (callback);
}

juce::var DeviceProfileService::listProfiles()
{
    loadInternalTestProfiles (true);   // the dropdown must show a profile generated a moment ago

    juce::Array<juce::var> items;
    for (const auto& [profileId, loaded] : profiles)
    {
        // The picker groups and describes profiles from this summary, so it never has to fetch a
        // profile's parameters just to list it.
        juce::var summary = loaded.engine->getCatalogSummary();
        auto* object = summary.getDynamicObject();
        jassert (object != nullptr);
        object->setProperty ("id", profileId);
        object->setProperty ("name", loaded.engine->getProfileName());
        object->setProperty ("filePath", loaded.file.getFullPathName());
        items.add (summary);
    }

    return items;
}

juce::var DeviceProfileService::loadProfileFromFile (const juce::File& file)
{
    juce::String error;
    DeviceProfileEngine probe;
    if (! probe.loadFromFile (file, error))
        return errorResponse ({}, error);

    auto profileId = probe.getProfileId();

    if (! loadProfileFile (file, error))
        return errorResponse ({}, error);

    auto loaded = profiles.find (profileId);
    auto* engine = loaded != profiles.end() ? loaded->second.engine.get() : nullptr;
    if (engine == nullptr)
        return errorResponse ({}, "Profile loaded but could not be resolved: " + file.getFullPathName());

    auto* response = new juce::DynamicObject();
    response->setProperty ("ok", true);
    response->setProperty ("id", profileId);
    response->setProperty ("name", engine->getProfileName());
    response->setProperty ("filePath", file.getFullPathName());
    return juce::var (response);
}

/**
 * A profile's text, in the only shape this bridge can carry cheaply.
 *
 * WebBrowserComponent::emitEvent embeds the payload in a JavaScript source string, escaping it with
 *     objectAsString.replace ("\\", "\\\\").replace ("'", "\\'")
 * and juce::String::replace is O(occurrences x length) — it re-walks from the start of the string
 * and reallocates the whole thing per hit. JSON::toString turns every quote in the source into \",
 * so a profile's own punctuation decides the cost: the 790 KB GAIA profile has 77,554 quotes, and
 * that first replace then runs 77,554 times over 790 KB. 61.3 billion character operations, measured
 * at 55,298 ms with the window unresponsive throughout — for one profile, opened once.
 *
 * Base64 has no backslash and no apostrophe, so both replaces find nothing and return after a single
 * scan. The encode costs a fraction of a millisecond. Until the escape upstream is fixed, no large
 * text may cross this bridge unencoded.
 */
static juce::String profileSourceForBridge (const juce::File& file)
{
    juce::MemoryBlock raw;
    file.loadFileAsData (raw);
    return juce::Base64::toBase64 (raw.getData(), raw.getSize());
}

juce::var DeviceProfileService::getProfileSource (const juce::var& payload)
{
    auto* obj = payload.getDynamicObject();
    auto requestId = objectString (obj, "requestId");
    auto profileId = objectString (obj, "profileId");

    auto profile = profiles.find (profileId);
    if (profile == profiles.end())
        return errorResponse (requestId, "Unknown profileId: " + profileId);

    const auto& file = profile->second.file;
    if (! file.existsAsFile())
        return errorResponse (requestId, "Profile file does not exist: " + file.getFullPathName());

    auto* response = new juce::DynamicObject();
    response->setProperty ("ok", true);
    response->setProperty ("requestId", requestId);
    response->setProperty ("profileId", profileId);
    response->setProperty ("filePath", file.getFullPathName());
    response->setProperty ("sourceBase64", profileSourceForBridge (file));
    response->setProperty ("lastModified", file.getLastModificationTime().toISO8601 (true));
    return juce::var (response);
}

juce::var DeviceProfileService::validateProfileSource (const juce::var& payload)
{
    auto* obj = payload.getDynamicObject();
    auto requestId = objectString (obj, "requestId");
    auto requestedProfileId = objectString (obj, "profileId");
    auto source = objectString (obj, "source");

    juce::String error;
    DeviceProfileEngine probe;
    auto ok = probe.loadFromJson (source, error);

    auto* response = new juce::DynamicObject();
    response->setProperty ("ok", ok);
    response->setProperty ("requestId", requestId);
    response->setProperty ("profileId", requestedProfileId);
    response->setProperty ("detectedProfileId", probe.getProfileId());
    response->setProperty ("name", probe.getProfileName());
    response->setProperty ("error", error);
    response->setProperty ("validation", validationMessagesToVar (probe.getValidationMessages()));
    return juce::var (response);
}

juce::File DeviceProfileService::defaultUserProfilesFolder()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
#if JUCE_MAC
        .getChildFile ("Application Support")
#endif
        .getChildFile ("Modus Operandi/Profiles");
}

juce::var DeviceProfileService::saveProfileSource (const juce::var& payload)
{
    auto* obj = payload.getDynamicObject();
    auto requestId = objectString (obj, "requestId");
    auto profileId = objectString (obj, "profileId");
    auto source = objectString (obj, "source");

    juce::String error;
    DeviceProfileEngine probe;
    if (! probe.loadFromJson (source, error))
    {
        auto response = errorResponse (requestId, error);
        if (auto* responseObj = response.getDynamicObject())
            responseObj->setProperty ("validation", validationMessagesToVar (probe.getValidationMessages()));
        return response;
    }

    juce::File file;
    auto profile = profiles.find (profileId);
    if (profile != profiles.end())
    {
        file = profile->second.file;
    }
    else
    {
        // A profile made in the editor: its first save gives it a file in the user's own folder,
        // named by its id. Never over a file already there — that is somebody's profile, loaded or
        // not — and never under an id another profile already has.
        const auto newId = probe.getProfileId();
        if (newId.isEmpty())
            return errorResponse (requestId, "The profile has no id, so it cannot be given a file");
        if (newId != profileId && profiles.find (newId) != profiles.end())
            return errorResponse (requestId, "Another profile already has the id " + newId);
        file = userProfilesFolder.getChildFile (juce::File::createLegalFileName (newId) + ".mo-device.json");
        if (file.exists())
            return errorResponse (requestId, "A profile file is already there: " + file.getFullPathName());
        if (! userProfilesFolder.createDirectory())
            return errorResponse (requestId, "Could not make the profiles folder: " + userProfilesFolder.getFullPathName());
    }
    if (! conspire::writeTextAtomically (file, source))
        return errorResponse (requestId, "Could not save profile: " + file.getFullPathName());

    auto savedSource = file.loadFileAsString();
    if (normalizeLineEndingsForCompare (savedSource) != normalizeLineEndingsForCompare (source))
        return errorResponse (requestId, "Profile save verification failed: " + file.getFullPathName());

    auto oldProfileId = profileId;
    auto newProfileId = probe.getProfileId();
    if (! loadProfileFile (file, error))
        return errorResponse (requestId, "Profile saved but reload failed: " + error);

    if (newProfileId.isNotEmpty() && newProfileId != oldProfileId)
        profiles.erase (oldProfileId);

    auto* response = new juce::DynamicObject();
    response->setProperty ("ok", true);
    response->setProperty ("requestId", requestId);
    response->setProperty ("profileId", newProfileId);
    response->setProperty ("name", probe.getProfileName());
    response->setProperty ("filePath", file.getFullPathName());
    response->setProperty ("sourceBase64", juce::Base64::toBase64 (source.toRawUTF8(), source.getNumBytesAsUTF8()));
    response->setProperty ("lastModified", file.getLastModificationTime().toISO8601 (true));
    response->setProperty ("savedBytes", static_cast<int> (source.getNumBytesAsUTF8()));
    response->setProperty ("validation", validationMessagesToVar (probe.getValidationMessages()));
    return juce::var (response);
}

juce::var DeviceProfileService::listProfileParameters (const juce::var& payload)
{
    auto* obj = payload.getDynamicObject();
    auto requestId = objectString (obj, "requestId");
    auto profileId = objectString (obj, "profileId");
    auto deviceRole = varToStringOr (obj != nullptr ? obj->getProperty ("deviceRole") : juce::var {}, "mainSynth");
    auto offset = juce::jmax (0, objectIntOr (obj, "offset", 0));
    auto limit = objectIntOr (obj, "limit", 160);
    if (limit <= 0)
        limit = 160;
    limit = juce::jlimit (1, 500, limit);
    auto query = objectString (obj, "query").trim();
    auto group = objectString (obj, "group").trim();
    auto type = objectString (obj, "type").trim();
    auto access = objectString (obj, "access").trim();

    auto* engine = resolveEngine (profileId, deviceRole);
    if (engine == nullptr)
        return errorResponse (requestId, profileId.isNotEmpty() ? "Unknown profileId: " + profileId
                                                                : "No profile mapped for role: " + deviceRole);

    auto allDescriptors = engine->listParameterDescriptors();
    juce::Array<juce::var> page;
    juce::StringArray groups;
    juce::StringArray types;
    auto total = 0;

    if (auto* descriptorArray = allDescriptors.getArray())
    {
        for (const auto& descriptorValue : *descriptorArray)
        {
            auto* descriptor = descriptorValue.getDynamicObject();
            if (descriptor == nullptr)
                continue;

            groups.addIfNotAlreadyThere (objectString (descriptor, "group").isNotEmpty() ? objectString (descriptor, "group") : "Ungrouped");
            types.addIfNotAlreadyThere (objectString (descriptor, "type").isNotEmpty() ? objectString (descriptor, "type") : "unknown");

            if (! descriptorMatches (*descriptor, query, group, type, access))
                continue;

            if (total >= offset && page.size() < limit)
                page.add (descriptorValue);

            ++total;
        }
    }

    groups.sort (true);
    types.sort (true);
    juce::Array<juce::var> groupItems;
    juce::Array<juce::var> typeItems;
    for (const auto& item : groups)
        groupItems.add (item);
    for (const auto& item : types)
        typeItems.add (item);

    auto* response = new juce::DynamicObject();
    response->setProperty ("ok", true);
    response->setProperty ("requestId", requestId);
    response->setProperty ("profileId", resolveProfileId (profileId, deviceRole));
    response->setProperty ("deviceRole", deviceRole);
    response->setProperty ("parameters", page);
    response->setProperty ("offset", offset);
    response->setProperty ("limit", limit);
    response->setProperty ("total", total);
    response->setProperty ("hasMore", offset + page.size() < total);
    response->setProperty ("query", query);
    response->setProperty ("group", group);
    response->setProperty ("type", type);
    response->setProperty ("access", access);
    response->setProperty ("groups", groupItems);
    response->setProperty ("types", typeItems);
    return juce::var (response);
}

juce::var DeviceProfileService::getProfileParameterDetail (const juce::var& payload)
{
    auto* obj = payload.getDynamicObject();
    auto requestId = objectString (obj, "requestId");
    auto profileId = objectString (obj, "profileId");
    auto deviceRole = varToStringOr (obj != nullptr ? obj->getProperty ("deviceRole") : juce::var {}, "mainSynth");
    auto parameterId = objectString (obj, "parameterId");
    auto resolvedProfileId = resolveProfileId (profileId, deviceRole);

    auto profile = profiles.find (resolvedProfileId);
    if (profile == profiles.end())
        return errorResponse (requestId, resolvedProfileId.isNotEmpty() ? "Unknown profileId: " + resolvedProfileId
                                                                        : "No profile mapped for role: " + deviceRole);

    const auto source = profile->second.file.loadFileAsString();
    juce::var parsed;
    auto parseResult = juce::JSON::parse (source, parsed);
    if (parseResult.failed())
        return errorResponse (requestId, parseResult.getErrorMessage());

    auto* root = parsed.getDynamicObject();
    auto parametersValue = root != nullptr ? root->getProperty ("parameters") : juce::var {};
    auto* parameters = varArray (parametersValue);
    if (parameters == nullptr)
        return errorResponse (requestId, "Profile has no parameter array: " + resolvedProfileId);

    juce::var parameter;
    int parameterIndex = -1;
    for (int index = 0; index < parameters->size(); ++index)
    {
        auto* candidate = (*parameters)[index].getDynamicObject();
        if (candidate != nullptr && objectString (candidate, "id") == parameterId)
        {
            parameter = cloneVar ((*parameters)[index]);
            parameterIndex = index;
            break;
        }
    }

    if (parameterIndex < 0)
        return errorResponse (requestId, "Unknown parameter: " + parameterId);

    auto* parameterObject = parameter.getDynamicObject();
    auto recipeId = objectString (parameterObject, "messageRecipe");
    juce::var recipe;
    auto recipesValue = root != nullptr ? root->getProperty ("messageRecipes") : juce::var {};
    if (auto* recipes = varArray (recipesValue))
    {
        for (const auto& recipeValue : *recipes)
        {
            auto* candidate = recipeValue.getDynamicObject();
            if (candidate != nullptr && objectString (candidate, "id") == recipeId)
            {
                recipe = cloneVar (recipeValue);
                break;
            }
        }
    }

    juce::Array<juce::var> tests;
    auto testsValue = root != nullptr ? root->getProperty ("tests") : juce::var {};
    if (auto* testArray = varArray (testsValue))
    {
        for (const auto& testValue : *testArray)
        {
            auto* candidate = testValue.getDynamicObject();
            if (candidate != nullptr && objectString (candidate, "parameter") == parameterId)
                tests.add (cloneVar (testValue));
        }
    }

    auto* response = new juce::DynamicObject();
    response->setProperty ("ok", true);
    response->setProperty ("requestId", requestId);
    response->setProperty ("profileId", resolvedProfileId);
    response->setProperty ("deviceRole", deviceRole);
    response->setProperty ("parameterId", parameterId);
    response->setProperty ("parameterIndex", parameterIndex);
    response->setProperty ("parameter", parameter);
    response->setProperty ("recipe", recipe);
    response->setProperty ("tests", tests);
    response->setProperty ("filePath", profile->second.file.getFullPathName());
    response->setProperty ("lastModified", profile->second.file.getLastModificationTime().toISO8601 (true));
    return juce::var (response);
}

juce::var DeviceProfileService::saveProfileParameterDetail (const juce::var& payload)
{
    auto* obj = payload.getDynamicObject();
    auto requestId = objectString (obj, "requestId");
    auto profileId = objectString (obj, "profileId");
    auto deviceRole = varToStringOr (obj != nullptr ? obj->getProperty ("deviceRole") : juce::var {}, "mainSynth");
    auto parameterId = objectString (obj, "parameterId");
    auto parameter = obj != nullptr ? cloneVar (obj->getProperty ("parameter")) : juce::var {};
    auto* parameterObject = parameter.getDynamicObject();
    auto savedParameterId = objectString (parameterObject, "id");
    auto resolvedProfileId = resolveProfileId (profileId, deviceRole);

    if (parameterObject == nullptr)
        return errorResponse (requestId, "Parameter payload is required");

    if (savedParameterId.isEmpty())
        return errorResponse (requestId, "Parameter id is required");

    auto profile = profiles.find (resolvedProfileId);
    if (profile == profiles.end())
        return errorResponse (requestId, resolvedProfileId.isNotEmpty() ? "Unknown profileId: " + resolvedProfileId
                                                                        : "No profile mapped for role: " + deviceRole);

    const auto source = profile->second.file.loadFileAsString();
    juce::var parsed;
    auto parseResult = juce::JSON::parse (source, parsed);
    if (parseResult.failed())
        return errorResponse (requestId, parseResult.getErrorMessage());

    auto* root = parsed.getDynamicObject();
    auto parametersValue = root != nullptr ? root->getProperty ("parameters") : juce::var {};
    auto* parameters = parametersValue.getArray();
    if (parameters == nullptr)
        return errorResponse (requestId, "Profile has no parameter array: " + resolvedProfileId);

    auto replaceId = parameterId.isNotEmpty() ? parameterId : savedParameterId;
    auto found = false;
    for (auto& item : *parameters)
    {
        auto* candidate = item.getDynamicObject();
        if (candidate != nullptr && objectString (candidate, "id") == replaceId)
        {
            item = parameter;
            found = true;
            break;
        }
    }

    if (! found)
        return errorResponse (requestId, "Unknown parameter: " + replaceId);

    auto nextSource = juce::JSON::toString (parsed, true);
    juce::String error;
    DeviceProfileEngine probe;
    if (! probe.loadFromJson (nextSource, error))
    {
        auto response = errorResponse (requestId, error);
        if (auto* responseObj = response.getDynamicObject())
            responseObj->setProperty ("validation", validationMessagesToVar (probe.getValidationMessages()));
        return response;
    }

    auto file = profile->second.file;
    if (! conspire::writeTextAtomically (file, nextSource))
        return errorResponse (requestId, "Could not save profile: " + file.getFullPathName());

    if (! loadProfileFile (file, error))
        return errorResponse (requestId, "Parameter saved but profile reload failed: " + error);

    auto* response = new juce::DynamicObject();
    response->setProperty ("ok", true);
    response->setProperty ("requestId", requestId);
    response->setProperty ("profileId", probe.getProfileId());
    response->setProperty ("deviceRole", deviceRole);
    response->setProperty ("parameterId", savedParameterId);
    response->setProperty ("parameter", parameter);
    response->setProperty ("filePath", file.getFullPathName());
    response->setProperty ("lastModified", file.getLastModificationTime().toISO8601 (true));
    response->setProperty ("savedBytes", static_cast<int> (nextSource.getNumBytesAsUTF8()));
    response->setProperty ("validation", validationMessagesToVar (probe.getValidationMessages()));
    return juce::var (response);
}

juce::var DeviceProfileService::runProfileTests (const juce::var& payload)
{
    auto* obj = payload.getDynamicObject();
    auto profileId = objectString (obj, "profileId");
    auto deviceRole = varToStringOr (obj != nullptr ? obj->getProperty ("deviceRole") : juce::var {}, "mainSynth");

    auto* engine = resolveEngine (profileId, deviceRole);
    if (engine == nullptr)
        return errorResponse ({}, profileId.isNotEmpty() ? "Unknown profileId: " + profileId
                                                        : "No profile mapped for role: " + deviceRole);

    return testResultsToVar (resolveProfileId (profileId, deviceRole), engine->runTests());
}

juce::var DeviceProfileService::getRuntimeState() const
{
    auto* root = new juce::DynamicObject();

    for (const auto& [role, values] : runtimeState)
    {
        auto* roleObject = new juce::DynamicObject();
        for (const auto& [parameterId, value] : values)
            roleObject->setProperty (parameterId, value);

        root->setProperty (role, juce::var (roleObject));
    }

    return juce::var (root);
}

juce::var DeviceProfileService::getMonitorEvents() const
{
    return juce::var (monitorEvents);
}

void DeviceProfileService::publishMonitorEvents()
{
    emitDeviceEvent ("midiMonitorEvents", {});
}

/**
 * The events the UI has not been sent, oldest first, as { events, full: false }.
 *
 * Every message either way used to push the WHOLE log, up to 500 events: about 120 KB of JSON once
 * full, at up to 20 a second while MIDI flowed, for the page to compile and parse each time. A
 * panel whose controls send MIDI as they move kept that up for as long as it was open. The page
 * appends what it is sent and keeps the last 500 itself (utils/midiMonitor.js, mergeMonitorEvents).
 */
juce::var DeviceProfileService::takeNewMonitorEvents()
{
    // Event ids only grow, so the new ones are a run at the end.
    int first = monitorEvents.size();
    while (first > 0 && static_cast<juce::int64> (monitorEvents.getReference (first - 1).getProperty ("eventId", 0))
                            > lastPublishedMonitorEventId)
        --first;
    juce::Array<juce::var> fresh;
    for (int i = first; i < monitorEvents.size(); ++i)
        fresh.add (monitorEvents.getReference (i));
    lastPublishedMonitorEventId = monitorEventSequence;
    auto* payload = new juce::DynamicObject();
    payload->setProperty ("events", fresh);
    payload->setProperty ("full", false);
    return juce::var (payload);
}

juce::var DeviceProfileService::takeMonitorSnapshot()
{
    lastPublishedMonitorEventId = monitorEventSequence;
    auto* payload = new juce::DynamicObject();
    payload->setProperty ("events", getMonitorEvents());
    payload->setProperty ("full", true);
    return juce::var (payload);
}

/**
 * Forget the monitor log.
 *
 * The engine owns this list, and when every message pushed the WHOLE of it to the UI, a Clear that
 * emptied only the browser's copy looked like it worked and was undone by the next slider move,
 * which arrived carrying all 500 old events again. The UI is sent only what is new now, but a page
 * that opens asks for the whole log, so clearing still has to happen here or it does not happen.
 */
void DeviceProfileService::clearMonitorEvents()
{
    monitorEvents.clear();
}

juce::var DeviceProfileService::getDiagnostics() const
{
    juce::Array<juce::var> issues;

    auto addIssue = [&issues] (const juce::String& level,
                              const juce::String& source,
                              const juce::String& message)
    {
        auto* issue = new juce::DynamicObject();
        issue->setProperty ("level", level);
        issue->setProperty ("source", source);
        issue->setProperty ("message", message);
        issues.add (juce::var (issue));
    };

    if (profiles.empty())
        addIssue ("error", "profiles", "No device profiles are loaded");

    for (const auto& [profileId, loaded] : profiles)
    {
        for (const auto& message : loaded.engine->getValidationMessages())
            addIssue (validationLevelToString (message.level),
                      profileId + (message.path.isNotEmpty() ? ":" + message.path : ""),
                      message.message);
    }

    for (const auto& [role, mapping] : roleMappings)
    {
        if (mapping.profileId.isEmpty())
            addIssue ("error", role, "Device role has no profile mapping");
        else if (profiles.find (mapping.profileId) == profiles.end())
            addIssue ("error", role, "Device role references missing profile: " + mapping.profileId);

        if (mapping.destination.type == "previewOnly")
            addIssue ("info", role, "MIDI destination is preview-only");
        else if (mapping.destination.type == "simulatedDevice")
            addIssue ("info", role, "MIDI destination is the simulated device: replies come from the profile, not an instrument");
        else if (mapping.destination.type == "none")
            addIssue ("warning", role, "MIDI destination is disabled");
        else if (mapping.destination.type == "hardwareOutput")
        {
            auto found = false;
            for (const auto& device : juce::MidiOutput::getAvailableDevices())
                if (device.identifier == mapping.destination.id)
                    found = true;

            if (! found)
                addIssue ("warning", role, "Mapped hardware MIDI output is not currently available: " + mapping.destination.name);
        }

        if (mapping.input.type == "none" && mapping.destination.type != "simulatedDevice")
            addIssue ("info", role, "MIDI input is disabled; startup pull and live device sync cannot receive replies");
        else if (mapping.input.type == "hardwareInput")
        {
            auto found = false;
            for (const auto& device : juce::MidiInput::getAvailableDevices())
                if (device.identifier == mapping.input.id)
                    found = true;

            if (! found)
                addIssue ("warning", role, "Mapped hardware MIDI input is not currently available: " + mapping.input.name);
        }
    }

    if (! queuedTransactions.empty())
        addIssue ("info", "queue", juce::String (static_cast<int> (queuedTransactions.size())) + " MIDI transaction(s) queued");

    auto* response = new juce::DynamicObject();
    response->setProperty ("ok", true);
    response->setProperty ("issues", juce::var (issues));
    response->setProperty ("queuedTransactions", static_cast<int> (queuedTransactions.size()));
    response->setProperty ("loadedProfiles", static_cast<int> (profiles.size()));
    return juce::var (response);
}

/**
 * Load the shipped profiles, and — the point of this function — do almost nothing when they are
 * already loaded.
 *
 * It reads as a one-time startup step, and it was written as one, but resolveEngine() calls it on
 * every resolve: every knob move (compileParameterMessage), every request, every parsed dump, and
 * every single inbound MIDI message (processIncomingMidiMessage). Unconditionally it re-read and
 * re-parsed the whole directory each time — 1.9 MB of JSON across nine files, ~1,600 parameters
 * recompiled, on the message thread, which is the thread that draws the UI.
 *
 * The result is exactly what it sounds like: a knob sweep on the instrument sends a CC stream, each
 * CC queues a full reparse, the message thread never catches up and Windows paints the window
 * "(Not Responding)". A startup pull is worse: the full GAIA's startup.sync is ten RQ1s, each reply a
 * large dump that pays for the reload again on arrival and again when it is parsed. An identity reply
 * queued behind all that arrives seconds late, long past the profile's 1000ms timeout, so a synth
 * that answered correctly is reported as "No answer".
 *
 * LoadedProfile has carried a `lastModificationTime` since it was written and nothing ever read it.
 * This reads it: a file already loaded, and unchanged on disk since, is skipped. Editing a profile
 * still takes effect — findChildFiles + one stat per file is the whole cost of noticing — but that
 * is still disk I/O per inbound byte, so the directory itself is only rescanned once a second unless
 * a caller asks for a fresh look. A profile written a moment ago therefore appears within a second
 * everywhere, and immediately in the places where someone is waiting to see it.
 */
void DeviceProfileService::loadInternalTestProfiles (bool force)
{
    if (rackPort) return;
    // Long enough that a MIDI stream cannot make this touch the disk more than once per second;
    // short enough that regenerating a profile and switching to the app picks it up on arrival.
    static constexpr double rescanIntervalMs = 1000.0;

    auto now = nowMs();
    if (! force && lastProfileScanMs > 0.0 && now - lastProfileScanMs < rescanIntervalMs)
        return;
    lastProfileScanMs = now;

    const auto bundled = sourceRoot()
        .getChildFile ("CE")
        .getChildFile ("profiles")
        .getChildFile ("test");

    juce::Array<juce::File> files;
    for (const auto& directory : { bundled, userProfilesFolder })
        if (directory.isDirectory())
            files.addArray (directory.findChildFiles (juce::File::findFiles, false, "*.mo-device.json"));

    for (const auto& file : files)
    {
        if (! wantsProfileFile (file) || isLoadedProfileCurrent (file))
            continue;

        // A file the engine refuses is not in `profiles`, so without this it would be re-parsed on
        // every scan forever — the same unbounded rework, just for the broken profile instead of all
        // of them. Remember the exact copy we refused; a corrected one has a new modification time.
        auto path = file.getFullPathName();
        auto modified = file.getLastModificationTime();
        auto refused = refusedProfiles.find (path);
        if (refused != refusedProfiles.end() && refused->second == modified)
            continue;

        juce::String error;
        if (loadProfileFile (file, error))
            refusedProfiles.erase (path);
        else
            refusedProfiles[path] = modified;
    }
}

/** Is this file already loaded, from the same bytes that are on disk now? */
bool DeviceProfileService::isLoadedProfileCurrent (const juce::File& file) const
{
    for (const auto& entry : profiles)
        if (entry.second.file == file)
            return entry.second.lastModificationTime == file.getLastModificationTime();

    return false;
}

bool DeviceProfileService::loadProfileFile (const juce::File& file, juce::String& error)
{
    auto engine = sharedEngineForFile (file, error);
    if (engine == nullptr)
        return false;

    auto profileId = engine->getProfileId();
    if (profileId.isEmpty())
    {
        error = "Profile id is empty";
        return false;
    }

    profiles[profileId] = LoadedProfile { file, file.getLastModificationTime(), engine };
    wantProfile (profileId);   // a limited service keeps a profile it was given current, as the editor's does
    return true;
}

DeviceProfileEngine* DeviceProfileService::resolveEngine (const juce::String& profileId, const juce::String& deviceRole)
{
    loadInternalTestProfiles();

    auto resolvedProfileId = resolveProfileId (profileId, deviceRole);
    // A limited service reads a profile it was not told about the first time it is asked for it, and
    // once only: a stream of messages for a profile with no file does not rescan the disk each time.
    if (wantProfile (resolvedProfileId))
        loadInternalTestProfiles (true);
    auto profile = profiles.find (resolvedProfileId);
    return profile != profiles.end() ? profile->second.engine.get() : nullptr;
}

juce::String DeviceProfileService::resolveProfileId (const juce::String& profileId, const juce::String& deviceRole) const
{
    if (profileId.isNotEmpty())
        return profileId;

    auto role = roleMappings.find (deviceRole);
    return role != roleMappings.end() ? role->second.profileId : juce::String {};
}

void DeviceProfileService::emitDeviceEvent (const juce::String& eventName, const juce::var& payload)
{
    // The log is a snapshot, not a MIDI delivery channel. Coalesce snapshots in
    // both directions, including high-rate SysEx parameter edits. Raw MIDI and
    // transaction replies still reach listeners immediately.
    if (eventName == "midiMonitorEvents")
    {
        const auto now = nowMs();
        if (now - lastMonitorEmitMs < 50.0)
        {
            monitorEmitPending = true;
            startTimerHz (60);
            return;
        }
        lastMonitorEmitMs = now;
        monitorEmitPending = false;
        if (! eventCallback)
            return;
        // What is new is worked out now, not when the call was made: a coalesced call left it for
        // the timer, and an empty delta is not worth a push.
        auto fresh = takeNewMonitorEvents();
        if (auto* events = fresh.getProperty ("events", {}).getArray(); events != nullptr && ! events->isEmpty())
            eventCallback (eventName, fresh);
        return;
    }
    if (eventCallback)
        eventCallback (eventName, payload);
}
namespace
{
/** Whether `hex` answers a request for `kind` ("identity", or a dump) `expectedDumpId`, read with
    the requester's profile. Reading a message this way changes nothing. */
bool answersRequest (DeviceProfileEngine& engine, const juce::String& kind,
                     const juce::String& expectedDumpId, const juce::String& hex)
{
    if (kind == "identity")
        return engine.matchIdentityReply (hex).isIdentityReply;
    const auto parsed = engine.parseDumpMessage (hex);
    if (! parsed.ok)
        return false;
    const auto collectionId = parsed.completion.getProperty ("collectionId", {}).toString();
    return expectedDumpId == parsed.dumpId || (collectionId.isNotEmpty() && expectedDumpId == collectionId);
}

/** A message, short enough to publish one per message of a bulk dump: its bytes' 64-bit hash. */
juce::String fingerprintOf (const juce::String& hex)
{
    return juce::String::toHexString ((juce::int64) hex.removeCharacters (" ").toUpperCase().hashCode64());
}

/** The start of the names of this process's files in pendingRequestsDirectory(). Its own services
    are asked directly instead: a file trails what it describes by up to a timer tick. */
const juce::String& processToken()
{
    static const juce::String token = juce::Uuid().toString().substring (0, 12);
    return token;
}
} // namespace

bool DeviceProfileService::awaitsReply (const juce::String& inputId, const juce::String& hex)
{
    for (const auto& [correlationId, request] : pendingDeviceRequests)
    {
        juce::ignoreUnused (correlationId);
        auto mapping = roleMappings.find (request.deviceRole);
        if (mapping == roleMappings.end() || mapping->second.input.type != "hardwareInput"
            || mapping->second.input.id != inputId)
            continue;

        if (auto* engine = resolveEngine (request.profileId, request.deviceRole))
            if (answersRequest (*engine, request.expectedResponseKind, request.expectedDumpId, hex))
                return true;
    }
    return false;
}

bool DeviceProfileService::wasAnsweredWith (const juce::String& inputId, const juce::String& hex) const
{
    if (answeredReplies.empty())
        return false;
    const auto since = nowMs() - answeredReplyGraceMs;
    const auto fingerprint = fingerprintOf (hex);
    for (const auto& answered : answeredReplies)
        if (answered.atMs >= since && answered.inputId == inputId && answered.fingerprint == fingerprint)
            return true;
    return false;
}

juce::File DeviceProfileService::pendingRequestsDirectory()
{
    return juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("CONspireMidiRequests");
}

/*  Another process can share a MIDI input too: a standalone beside a DAW, or the editor beside
    either, on Linux and macOS (and on Windows where the MIDI driver lets several programs open a
    port). So each service writes to a file of its own what it waits for on which input, and what
    it was just answered with, each until when; and removes the file when there is nothing in it.
    A file a crash left behind lapses with its deadlines.

    Called when a request is added and on every tick of the timer, which runs while anything is
    pending, answered within the grace period, or still in the file — so the file follows within a
    tick. A request's entry and its answer's entry change places in one write: there is no moment
    at which another process could see neither. */
void DeviceProfileService::publishPendingRequests()
{
    const auto now = nowMs();
    answeredReplies.erase (std::remove_if (answeredReplies.begin(), answeredReplies.end(),
                                           [since = now - answeredReplyGraceMs] (const AnsweredReply& answered)
                                           { return answered.atMs < since; }),
                           answeredReplies.end());

    // The deadlines are wall-clock time, the one clock other processes share, so they come out a
    // little different on every tick; the signature leaves them out and says when to write.
    const auto wallNow = (double) juce::Time::currentTimeMillis();
    const auto until = [&] (double atMs) { return wallNow + juce::jmax (0.0, atMs - now); };
    juce::Array<juce::var> entries;
    juce::String signature;
    for (const auto& [correlationId, request] : pendingDeviceRequests)
    {
        auto mapping = roleMappings.find (request.deviceRole);
        if (mapping == roleMappings.end() || mapping->second.input.type != "hardwareInput"
            || mapping->second.input.id.isEmpty())
            continue;
        auto* entry = new juce::DynamicObject();
        entry->setProperty ("input", mapping->second.input.id);
        entry->setProperty ("profile", resolveProfileId (request.profileId, request.deviceRole));
        entry->setProperty ("kind", request.expectedResponseKind);
        entry->setProperty ("dump", request.expectedDumpId);
        entry->setProperty ("until", until (request.timeoutAtMs));
        entries.add (juce::var (entry));
        signature << correlationId << ' ' << mapping->second.input.id << ' ' << request.timeoutAtMs << '\n';
    }
    for (const auto& answered : answeredReplies)
    {
        auto* entry = new juce::DynamicObject();
        entry->setProperty ("input", answered.inputId);
        entry->setProperty ("reply", answered.fingerprint);
        entry->setProperty ("until", until (answered.atMs + answeredReplyGraceMs));
        entries.add (juce::var (entry));
        signature << answered.inputId << ' ' << answered.fingerprint << ' ' << answered.atMs << '\n';
    }

    if (signature == publishedRequests)
        return;
    if (entries.isEmpty())
    {
        // Kept until it is gone (a reader can hold it open on Windows): the timer runs until then.
        if (publishedRequestsFile.deleteFile())
            publishedRequests = {};
        return;
    }
    if (publishedRequestsFile == juce::File())
        publishedRequestsFile = pendingRequestsDirectory().getChildFile (
            processToken() + "-" + juce::Uuid().toString().substring (0, 12) + ".json");
    // replaceWithText writes beside it and renames: a reader sees the old file or the new one.
    if (pendingRequestsDirectory().createDirectory()
        && publishedRequestsFile.replaceWithText (juce::JSON::toString (juce::var (entries), true)))
        publishedRequests = signature;
}

bool DeviceProfileService::anotherProcessAwaitsReply (const juce::String& inputId, const juce::String& hex)
{
    const auto directory = pendingRequestsDirectory();
    if (! directory.isDirectory())
        return false;

    const auto wallNow = (double) juce::Time::currentTimeMillis();
    juce::String fingerprint;
    for (const auto& file : directory.findChildFiles (juce::File::findFiles, false, "*.json"))
    {
        if (file.getFileName().startsWith (processToken() + "-"))
            continue;
        bool live = false;
        const auto entries = juce::JSON::parse (file.loadFileAsString());
        if (auto* list = entries.getArray())
            for (const auto& entry : *list)
            {
                if ((double) entry.getProperty ("until", 0.0) < wallNow)
                    continue;
                live = true;
                if (entry.getProperty ("input", {}).toString() != inputId)
                    continue;

                if (entry.hasProperty ("reply"))
                {
                    if (fingerprint.isEmpty())
                        fingerprint = fingerprintOf (hex);
                    if (entry["reply"].toString() == fingerprint)
                        return true;
                    continue;
                }
                // A request, read with the requester's profile when this process has it (the
                // same panel does). Without it, only the answer's entry, once there, can tell.
                const auto profile = entry.getProperty ("profile", {}).toString();
                if (profile.isEmpty() || profiles.find (profile) == profiles.end())
                    continue;
                if (auto* engine = resolveEngine (profile, {}))
                    if (answersRequest (*engine, entry.getProperty ("kind", "dump").toString(),
                                        entry.getProperty ("dump", {}).toString(), hex))
                        return true;
            }
        // Everything in it lapsed a while ago: a process that ended without tidying up.
        if (! live && file.getLastModificationTime() < juce::Time::getCurrentTime() - juce::RelativeTime::minutes (1))
            file.deleteFile();
    }
    return false;
}

/*  Two instances in one process listening to one MIDI input — two copies of a panel in a DAW, or
    two panels on one synth — both receive every message the synth sends. A dump one of them
    requested used to be applied by both: the other instance's panel changed to a patch nobody had
    asked it for. So a reply is left to the instance waiting for it, when this one is not waiting
    for it too. Anything nobody asked for (a dump sent from the synth's front panel, a knob turned
    on it) still reaches every instance, as before: they are all following that synth.

    The two handle the one message in either order. If the instance that asked goes first, its
    request is resolved and gone by the time the other looks, so what it was answered with is
    remembered for answeredReplyGraceMs, by the message's bytes: the same bytes arriving again
    unasked within that time — the synth sending the very patch it just sent — are the one thing
    this holds back that it should not, and they change nothing in the instance that asked. */
bool DeviceProfileService::replyBelongsToAnotherInstance (const juce::String& role, const juce::String& hex)
{
    auto mapping = roleMappings.find (role);
    if (mapping == roleMappings.end() || mapping->second.input.type != "hardwareInput"
        || mapping->second.input.id.isEmpty())
        return false;

    const auto inputId = mapping->second.input.id;
    if (awaitsReply (inputId, hex))
    {
        // This instance asked for it, and maybe another did as well.
        answeredReplies.push_back ({ inputId, fingerprintOf (hex), nowMs() });
        return false;
    }

    {
        // Held while asking the others, so none can be destroyed mid-question (the destructor
        // takes itself off the list first).
        const std::scoped_lock lock (liveServices().lock);
        for (auto* other : liveServices().all)
            if (other != this && (other->awaitsReply (inputId, hex) || other->wasAnsweredWith (inputId, hex)))
                return true;
    }
    return anotherProcessAwaitsReply (inputId, hex);
}

}
