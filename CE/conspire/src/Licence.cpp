// Licence.cpp — see Licence.h.

#include "Licence.h"

#include "cl/Entitlements.h"

namespace conspire
{
namespace
{
const char* stateName (cl::LicenceStatus::State state)
{
    using State = cl::LicenceStatus::State;
    switch (state)
    {
        case State::licensed:       return "licensed";
        case State::updatesExpired: return "updatesExpired";
        case State::notIncluded:    return "notIncluded";
        case State::sunsetUnlocked: return "sunsetUnlocked";
        case State::wrongProduct:   return "wrongProduct";
        case State::tampered:       return "tampered";
        case State::unlicensed:     break;
    }
    return "unlicensed";
}

std::string textOf (const cv::Value& payload, const char* key)
{
    const auto* v = payload.find (key);
    return v != nullptr && v->isString() ? v->asString() : std::string();
}
} // namespace

Licence::Licence (Bridge& b, std::filesystem::path folder, std::string publicKey) : bridge (b)
{
    if (! publicKey.empty())
        store = std::make_unique<cl::LicenceStore> (std::move (folder), std::move (publicKey), conspireProductId);

    bridge.on ("licenceStatus", [this] (const cv::Value&) { emitStatus(); });
    bridge.on ("installLicence", [this] (const cv::Value& payload)
    {
        if (store == nullptr) return emitStatus ("This build of CONspire needs no licence.");
        const auto result = store->install (textOf (payload, "code"));
        // A genuine licence that does not include this version is kept, and the status says why.
        // Anything else that comes back with a message was refused, whatever is stored.
        if (result.kept) return emitStatus();
        auto error = result.message;
        if (error.empty() && ! store->activatedHere()) error = store->activateHere();
        emitStatus (error);
    });
    bridge.on ("removeLicence", [this] (const cv::Value&)
    {
        if (store != nullptr) store->remove();
        emitStatus();
    });
}

bool Licence::pro() const
{
    return store == nullptr || cl::hasPro (store->status().edition());
}

cv::Value Licence::exportStamp() const
{
    cv::Object stamp;
    stamp.set ("edition", pro() ? "pro" : "free");
    if (store != nullptr && pro())
        stamp.set ("order", store->status().document.orderId);
    return cv::Value (std::move (stamp));
}

cv::Value Licence::statusValue() const
{
    cv::Object out;
    out.set ("required", required());
    out.set ("edition", pro() ? "pro" : "free");
    out.set ("editionLabel", pro() ? "Pro" : "Free");
    if (store != nullptr)
    {
        const auto& status = store->status();
        out.set ("state", stateName (status.state));
        out.set ("detail", status.detail);
        out.set ("licensee", status.document.licensee);
        out.set ("orderId", status.document.orderId);
        out.set ("updatesUntil", status.document.updatesUntil);
    }
    else
    {
        out.set ("state", "licensed");
        out.set ("detail", "This build of CONspire checks no licence.");
    }
    return cv::Value (std::move (out));
}

void Licence::emitStatus (const std::string& error)
{
    auto value = statusValue();
    if (! error.empty()) value.asObject().set ("error", error);
    bridge.emit ("licenceStatus", std::move (value));
}

} // namespace conspire
