// Licence.h — CONspire's own licence: Free or Pro (Michael, 2026-12-29), checked offline against
// the public key the release is built with (cl/LicenceStore.h, as HoSTage does).
//
// A build made without CONSPIRE_LICENCE_PUBLIC_KEY (a checkout, a test) has no key to check a code
// against, so it asks for none and counts as Pro: a licence only means something in a build that
// can verify one.
//
//   licenceStatus                  -> licenceStatus { required, edition, editionLabel, state, detail,
//                                                     licensee, orderId, updatesUntil, error? }
//   installLicence { code }        -> licenceStatus (with error when it was refused)
//   removeLicence                  -> licenceStatus
//
// What an export carries (exportStamp): Pro exports carry the order number of the code that made
// them and show nothing; Free exports show "Made with CONspire" each time they open, and are for
// non-commercial use (Michael, 2026-12-29).

#pragma once

#include "Bridge.h"
#include "cl/LicenceStore.h"
#include "cv/Value.h"

#include <filesystem>
#include <memory>
#include <string>

namespace conspire
{

// CONspire's product id in its licence codes. Never changes: every code issued names it.
inline constexpr const char* conspireProductId = "3F888CA7-418D-4AAE-A2B0-AACAB25AF2DA";

class Licence
{
public:
    // `publicKey` empty: a build that checks nothing, and is Pro.
    Licence (Bridge& bridge, std::filesystem::path folder, std::string publicKey);

    bool required() const { return store != nullptr; }
    bool pro() const;
    // { edition: "free"|"pro", order: "<order id>" }: what an export is stamped with.
    cv::Value exportStamp() const;
    cv::Value statusValue() const;

private:
    Bridge& bridge;
    std::unique_ptr<cl::LicenceStore> store;

    void emitStatus (const std::string& error = {});
};

} // namespace conspire
