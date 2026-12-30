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
    // `publicKey` and `productId` come from the build, and so does `released`, the day the build
    // was released (cl/Licence.h, verifyCode; 0: not known).
    LicenceStore (std::filesystem::path dataFolder, std::string publicKey, std::string productId,
                  std::int64_t released = buildReleased());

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

    // What install() did. An empty message is a licence installed. `kept` with a message is news,
    // not a failure: the code was stored, and the message says why this version runs free. Any
    // other message is the reason nothing was changed, and is shown as an error.
    struct InstallResult
    {
        std::string message;
        bool kept = false;

        bool failed() const { return ! message.empty() && ! kept; }
    };

    // Installs a code. A code that does not verify is never written, so it cannot replace a
    // good one.
    //
    // A genuine code that this build is too new for (notIncluded) IS written, so the customer
    // keeps it and a version it includes finds it there; the answer is `kept`, with the sentence
    // that says this version runs as the free edition. It never replaces a different licence
    // that works here: that is refused, and the working one stays with its seat record.
    InstallResult install (std::string_view code, std::int64_t now = nowMillis());

    // Takes the licence off this install. The code the customer was sent still works elsewhere.
    void remove();

    // Records this machine against the licence if there is a seat. Empty on success. A build the
    // licence does not include takes no seat, and says why.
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
    std::int64_t released = 0;
    LicenceStatus currentStatus;
    std::vector<Activation> activationList;
};

} // namespace cl
