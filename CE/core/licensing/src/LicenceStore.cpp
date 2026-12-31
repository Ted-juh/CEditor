#include "cl/LicenceStore.h"
#include "cl/Sha256.h"

#include <cb/Files.h>
#include <cv/Json.h>
#include <cv/Value.h>

#include <algorithm>

#if defined (_WIN32)
 #define WIN32_LEAN_AND_MEAN
 #define NOMINMAX
 #include <windows.h>
#else
 #include <unistd.h>
 #if defined (__APPLE__)
  #include <sys/sysctl.h>
 #endif
#endif

namespace cl
{

namespace
{
#if defined (_WIN32)
    std::string utf8FromWide (const wchar_t* text, int length)
    {
        const int size = WideCharToMultiByte (CP_UTF8, 0, text, length, nullptr, 0, nullptr, nullptr);
        if (size <= 0)
            return {};
        std::string out (static_cast<std::size_t> (size), '\0');
        WideCharToMultiByte (CP_UTF8, 0, text, length, out.data(), size, nullptr, nullptr);
        return out;
    }
#endif

    std::string computerName()
    {
#if defined (_WIN32)
        wchar_t name[MAX_COMPUTERNAME_LENGTH + 1] = {};
        DWORD size = MAX_COMPUTERNAME_LENGTH + 1;
        if (GetComputerNameW (name, &size))
            return utf8FromWide (name, static_cast<int> (size));
        return {};
#else
        char name[256] = {};
        if (gethostname (name, sizeof (name) - 1) == 0)
            return name;
        return {};
#endif
    }

    // The id the system keeps for this installation of itself.
    std::string systemMachineId()
    {
#if defined (_WIN32)
        wchar_t guid[64] = {};
        DWORD size = sizeof (guid);
        if (RegGetValueW (HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Cryptography", L"MachineGuid",
                          RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, nullptr, guid, &size) == ERROR_SUCCESS)
            return utf8FromWide (guid, -1);
        return {};
#elif defined (__APPLE__)
        char uuid[64] = {};
        std::size_t size = sizeof (uuid);
        if (sysctlbyname ("kern.uuid", uuid, &size, nullptr, 0) == 0)
            return uuid;
        return {};
#else
        for (const char* path : { "/etc/machine-id", "/var/lib/dbus/machine-id" })
            if (auto text = cb::readFile (path); text && ! text->empty())
            {
                while (! text->empty() && (text->back() == '\n' || text->back() == '\r'))
                    text->pop_back();
                return *text;
            }
        return {};
#endif
    }

    std::string stringField (const cv::Value& object, std::string_view key)
    {
        const auto* v = object.find (key);
        return v != nullptr && v->isString() ? v->asString() : std::string();
    }
}

LicenceStore::LicenceStore (std::filesystem::path dataFolderToUse, std::string publicKeyToUse, std::string productIdToUse,
                            std::int64_t releasedToUse)
    : dataFolder (std::move (dataFolderToUse)),
      publicKey (std::move (publicKeyToUse)),
      productId (std::move (productIdToUse)),
      released (releasedToUse)
{
    loadActivations();
    refresh();
}

std::string LicenceStore::machineFingerprint()
{
    // Hashed, never stored as it is: a support bundle must not carry the machine's own ids.
    return sha256Hex (computerName() + "|" + systemMachineId()).substr (0, 32);
}

std::string LicenceStore::machineDisplayName()
{
    const auto name = computerName();
    return name.empty() ? std::string ("this machine") : name;
}

void LicenceStore::refresh (std::int64_t now)
{
    currentStatus = {};
    const auto code = cb::readFile (licenceFile());
    if (! code)
    {
        currentStatus.detail = "No licence installed. Everything the keyboard does works; one "
                               "plug-in can be loaded at a time.";
        return;
    }
    currentStatus = verifyCode (*code, publicKey, productId, now, released);
}

int LicenceStore::seatsAllowed() const
{
    // The sunset unlock covers every machine, so it has no seat count.
    if (currentStatus.state == LicenceStatus::State::sunsetUnlocked)
        return 0;
    // A licence this build is too new for is still the customer's, with the seats they bought:
    // the machines an earlier version recorded are counted against those, not against none.
    const bool genuine = currentStatus.verified() || currentStatus.state == LicenceStatus::State::notIncluded;
    return genuine ? currentStatus.document.activations : 0;
}

bool LicenceStore::activatedHere() const
{
    const auto fingerprint = machineFingerprint();
    return std::any_of (activationList.begin(), activationList.end(),
                        [&] (const Activation& a) { return a.fingerprint == fingerprint; });
}

LicenceStore::InstallResult LicenceStore::install (std::string_view code, std::int64_t now)
{
    const auto candidate = verifyCode (code, publicKey, productId, now, released);
    const bool notIncluded = candidate.state == LicenceStatus::State::notIncluded;
    if (! candidate.verified() && ! notIncluded)
        return { candidate.detail.empty() ? std::string ("This licence could not be verified.") : candidate.detail, false };

    std::string trimmed;
    for (char c : code)
        if (c != ' ' && c != '\n' && c != '\r' && c != '\t')
            trimmed += c;

    const auto cannotWrite = [this]
    {
        return InstallResult { "The licence could not be written to " + cb::utf8FromPath (licenceFile()), false };
    };

    // A genuine code this build is too new for is kept all the same: it is the customer's, and
    // a version it includes reads it from here. The machines that version recorded stay with
    // it; only another licence starts the record again. This build takes no seat.
    if (notIncluded)
    {
        const auto stored = cb::readFile (licenceFile());
        const bool sameCode = stored && *stored == trimmed + "\n";

        // But not in place of a different licence that works in this build: that one and the
        // machines recorded against it would be lost for a code that unlocks nothing here.
        if (! sameCode && stored && verifyCode (*stored, publicKey, productId, now, released).verified())
            return { candidate.detail + " The licence already installed here works with this version and was kept.", false };

        if (! sameCode && ! cb::writeFileAtomically (licenceFile(), trimmed + "\n"))
            return cannotWrite();
        if (! sameCode)
        {
            activationList.clear();
            saveActivations();
        }
        refresh (now);
        return { candidate.detail, true };
    }

    if (! cb::writeFileAtomically (licenceFile(), trimmed + "\n"))
        return cannotWrite();

    // A new licence starts a new seat record: the machines that used the old one did not buy this.
    activationList.clear();
    saveActivations();

    refresh (now);
    activateHere (now);
    return {};
}

void LicenceStore::remove()
{
    std::error_code ignored;
    std::filesystem::remove (licenceFile(), ignored);
    activationList.clear();
    saveActivations();
    refresh();
}

std::string LicenceStore::activateHere (std::int64_t now)
{
    if (currentStatus.state == LicenceStatus::State::notIncluded)
        return currentStatus.detail;
    if (! currentStatus.verified())
        return "There is no licence to activate.";
    if (currentStatus.state == LicenceStatus::State::sunsetUnlocked)
        return {};

    const auto fingerprint = machineFingerprint();
    const auto stamp = isoTime (now);

    for (auto& activation : activationList)
        if (activation.fingerprint == fingerprint)
        {
            activation.lastSeen = stamp;
            saveActivations();
            return {};
        }

    if (seatsUsed() >= seatsAllowed())
        return "This licence covers " + std::to_string (seatsAllowed())
               + " machines and this install has already recorded that many. Release one "
                 "below, or write to support with your order number.";

    activationList.push_back ({ fingerprint, machineDisplayName(), stamp, stamp, true });
    saveActivations();
    return {};
}

std::string LicenceStore::deactivateHere (std::int64_t now)
{
    const auto fingerprint = machineFingerprint();
    const auto found = std::find_if (activationList.begin(), activationList.end(),
                                     [&] (const Activation& a) { return a.fingerprint == fingerprint; });
    if (found == activationList.end())
        return {};

    activationList.erase (found);
    saveActivations();

    // Not proof to anybody: something to paste into an email to support.
    const auto stamp = isoTime (now);
    return "Released " + machineDisplayName() + " (" + fingerprint.substr (0, 8) + ") on " + longDate (now)
           + " at " + stamp.substr (11, 5) + " UTC"
           + (currentStatus.document.orderId.empty() ? std::string() : ", order " + currentStatus.document.orderId);
}

void LicenceStore::loadActivations()
{
    activationList.clear();
    const auto text = cb::readFile (activationsFile());
    if (! text)
        return;

    cv::Value stored;
    try
    {
        stored = cv::parse (*text);
    }
    catch (const std::exception&)
    {
        return;
    }

    const auto* entries = stored.find ("activations");
    if (entries == nullptr || ! entries->isArray())
        return;

    const auto here = machineFingerprint();
    for (const auto& entry : entries->asArray())
    {
        Activation activation;
        activation.fingerprint = stringField (entry, "fingerprint");
        activation.machineName = stringField (entry, "machineName");
        activation.firstSeen = stringField (entry, "firstSeen");
        activation.lastSeen = stringField (entry, "lastSeen");
        activation.isThisMachine = activation.fingerprint == here;
        if (! activation.fingerprint.empty())
            activationList.push_back (std::move (activation));
    }
}

void LicenceStore::saveActivations() const
{
    cv::Array entries;
    for (const auto& activation : activationList)
    {
        cv::Object o;
        o.set ("fingerprint", activation.fingerprint);
        o.set ("machineName", activation.machineName);
        o.set ("firstSeen", activation.firstSeen);
        o.set ("lastSeen", activation.lastSeen);
        entries.push_back (cv::Value (std::move (o)));
    }
    cv::Object root;
    root.set ("activations", cv::Value (std::move (entries)));

    cv::WriteOptions options;
    options.pretty = true;
    (void) cb::writeFileAtomically (activationsFile(), cv::write (cv::Value (std::move (root)), options));
}

} // namespace cl
