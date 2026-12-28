// cl/LicenceStore.h — installing a licence code, recording the machines it is used on, and never
// contacting anything.
//
// The code lives in <data folder>/licence.code, the machines in <data folder>/activations.json.
// Nothing here uses the network. The seat count is what this install can see: two installs on
// two machines cannot see each other's records without a server, and there is no server, so the
// count stops one install from collecting machines and is otherwise a plain statement of what was
// bought.

#pragma once

#include "Entitlements.h"

#include <filesystem>
#include <string>
#include <vector>

namespace cl
{

class LicenceStore
{
public:
    // `publicKey` and `productId` come from the build.
    LicenceStore (std::filesystem::path dataFolder, std::string publicKey, std::string productId);

    struct Activation
    {
        std::string fingerprint;
        std::string machineName;
        std::string firstSeen; // ISO 8601
        std::string lastSeen;
        bool isThisMachine = false;
    };

    // Reads the stored code again and checks it.
    void refresh (std::int64_t now = nowMillis());

    const LicenceStatus& status() const              { return currentStatus; }
    Entitlements entitlements() const                { return entitlementsFor (currentStatus.edition()); }
    const std::vector<Activation>& activations() const { return activationList; }

    bool activatedHere() const;
    int seatsUsed() const { return static_cast<int> (activationList.size()); }
    int seatsAllowed() const;

    // Installs a code. Empty on success, otherwise the reason it was refused. A code that does
    // not verify is never written, so it cannot replace a good one.
    std::string install (std::string_view code, std::int64_t now = nowMillis());

    // Takes the licence off this install. The code the customer was sent still works elsewhere.
    void remove();

    // Records this machine against the licence if there is a seat. Empty on success.
    std::string activateHere (std::int64_t now = nowMillis());
    // Releases this machine's seat and returns a line for the customer to keep.
    std::string deactivateHere (std::int64_t now = nowMillis());

    std::filesystem::path licenceFile() const     { return dataFolder / "licence.code"; }
    std::filesystem::path activationsFile() const { return dataFolder / "activations.json"; }

    // A stable id for this machine that names nothing: the first 32 hex digits of the SHA-256 of
    // its name and the system's own machine id.
    static std::string machineFingerprint();
    static std::string machineDisplayName();

private:
    void loadActivations();
    void saveActivations() const;

    std::filesystem::path dataFolder;
    std::string publicKey;
    std::string productId;
    LicenceStatus currentStatus;
    std::vector<Activation> activationList;
};

} // namespace cl
