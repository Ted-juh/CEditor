#include "cl/Licence.h"
#include "cl/Rsa.h"

#include <cb/Files.h>
#include <cv/Json.h>
#include <cv/Value.h>

#include <algorithm>
#include <chrono>
#include <cstdio>

namespace cl
{

namespace
{
    constexpr std::string_view codePrefix = "MO1.";

    std::string toBase64Url (std::string_view bytes)
    {
        auto text = cb::toBase64 (bytes);
        while (! text.empty() && text.back() == '=')
            text.pop_back();
        std::replace (text.begin(), text.end(), '+', '-');
        std::replace (text.begin(), text.end(), '/', '_');
        return text;
    }

    std::optional<std::string> fromBase64Url (std::string_view text)
    {
        std::string standard (text);
        if (standard.find_first_of ("+/=") != std::string::npos)
            return std::nullopt;
        std::replace (standard.begin(), standard.end(), '-', '+');
        std::replace (standard.begin(), standard.end(), '_', '/');
        if (standard.size() % 4 == 1)
            return std::nullopt;
        while (standard.size() % 4 != 0)
            standard += '=';
        return cb::fromBase64 (standard);
    }

    std::string stringField (const cv::Value& object, std::string_view key)
    {
        const auto* v = object.find (key);
        return v != nullptr && v->isString() ? v->asString() : std::string();
    }

    // Reads `count` digits at `pos`, moving past them.
    std::optional<int> digits (std::string_view text, std::size_t& pos, int count)
    {
        int value = 0;
        for (int i = 0; i < count; ++i, ++pos)
        {
            if (pos >= text.size() || text[pos] < '0' || text[pos] > '9')
                return std::nullopt;
            value = value * 10 + (text[pos] - '0');
        }
        return value;
    }
}

std::string editionName (Edition edition)
{
    switch (edition)
    {
        case Edition::founder: return "founder";
        case Edition::core:    return "core";
        case Edition::pro:     return "pro";
        case Edition::free:    break;
    }
    return "free";
}

Edition editionFromName (std::string_view name)
{
    if (name == "founder") return Edition::founder;
    if (name == "core")    return Edition::core;
    if (name == "pro")     return Edition::pro;
    return Edition::free; // an edition this build does not know is a working product, not a lockout
}

int editionRank (Edition edition)
{
    switch (edition)
    {
        case Edition::free:    return 0;
        case Edition::founder: return 1; // core at a founder's price
        case Edition::core:    return 1;
        case Edition::pro:     return 2;
    }
    return 0;
}

std::int64_t nowMillis()
{
    using namespace std::chrono;
    return duration_cast<milliseconds> (system_clock::now().time_since_epoch()).count();
}

std::optional<std::int64_t> parseIsoTime (std::string_view text)
{
    using namespace std::chrono;
    std::size_t pos = 0;
    const auto y = digits (text, pos, 4);
    if (! y || pos >= text.size() || text[pos++] != '-') return std::nullopt;
    const auto mo = digits (text, pos, 2);
    if (! mo || pos >= text.size() || text[pos++] != '-') return std::nullopt;
    const auto d = digits (text, pos, 2);
    if (! d) return std::nullopt;

    const year_month_day date { year (*y), month (static_cast<unsigned> (*mo)), day (static_cast<unsigned> (*d)) };
    if (! date.ok())
        return std::nullopt;

    std::int64_t ms = 0;
    if (pos < text.size() && (text[pos] == 'T' || text[pos] == ' '))
    {
        ++pos;
        const auto h = digits (text, pos, 2);
        if (! h || pos >= text.size() || text[pos++] != ':') return std::nullopt;
        const auto mi = digits (text, pos, 2);
        if (! mi || *h > 23 || *mi > 59) return std::nullopt;
        int s = 0;
        if (pos < text.size() && text[pos] == ':')
        {
            ++pos;
            const auto sec = digits (text, pos, 2);
            if (! sec || *sec > 60) return std::nullopt;
            s = *sec;
        }
        int fraction = 0;
        if (pos < text.size() && text[pos] == '.')
        {
            ++pos;
            int count = 0;
            while (pos < text.size() && text[pos] >= '0' && text[pos] <= '9')
            {
                if (count < 3)
                    fraction = fraction * 10 + (text[pos] - '0');
                ++count;
                ++pos;
            }
            if (count == 0) return std::nullopt;
            for (; count < 3; ++count)
                fraction *= 10;
        }
        ms = ((std::int64_t (*h) * 60 + *mi) * 60 + s) * 1000 + fraction;

        if (pos < text.size() && text[pos] == 'Z')
            ++pos;
        else if (pos < text.size() && (text[pos] == '+' || text[pos] == '-'))
        {
            const int sign = text[pos++] == '+' ? 1 : -1;
            const auto oh = digits (text, pos, 2);
            if (! oh) return std::nullopt;
            if (pos < text.size() && text[pos] == ':') ++pos;
            const auto om = digits (text, pos, 2);
            if (! om) return std::nullopt;
            ms -= sign * (std::int64_t (*oh) * 60 + *om) * 60000;
        }
    }
    if (pos != text.size())
        return std::nullopt;

    const auto days = sys_days (date).time_since_epoch().count();
    return std::int64_t (days) * 86400000 + ms;
}

std::string isoTime (std::int64_t millis)
{
    using namespace std::chrono;
    const sys_time<milliseconds> t { milliseconds (millis) };
    const auto dayStart = floor<days> (t);
    const year_month_day date (dayStart);
    const hh_mm_ss<milliseconds> time (t - dayStart);
    char buffer[40];
    std::snprintf (buffer, sizeof (buffer), "%04d-%02u-%02uT%02d:%02d:%02d.%03dZ", int (date.year()),
                   unsigned (date.month()), unsigned (date.day()), int (time.hours().count()),
                   int (time.minutes().count()), int (time.seconds().count()),
                   int (time.subseconds().count()));
    return buffer;
}

std::string longDate (std::int64_t millis)
{
    using namespace std::chrono;
    static constexpr const char* months[] = { "January", "February", "March", "April", "May", "June", "July",
                                              "August", "September", "October", "November", "December" };
    const year_month_day date (floor<days> (sys_time<milliseconds> { milliseconds (millis) }));
    return std::to_string (unsigned (date.day())) + " " + months[unsigned (date.month()) - 1] + " "
           + std::to_string (int (date.year()));
}

cv::Value LicenceDocument::toValue() const
{
    cv::Object o;
    o.set ("productId", productId);
    o.set ("licensee", licensee);
    o.set ("email", email);
    o.set ("orderId", orderId);
    o.set ("edition", editionName (edition));
    o.set ("activations", activations);
    o.set ("issuedAt", issuedAt);
    o.set ("updatesUntil", updatesUntil);
    o.set ("sunset", sunset);
    return cv::Value (std::move (o));
}

LicenceDocument LicenceDocument::fromValue (const cv::Value& value)
{
    LicenceDocument document;
    if (! value.isObject())
        return document;
    document.productId = stringField (value, "productId");
    document.licensee = stringField (value, "licensee");
    document.email = stringField (value, "email");
    document.orderId = stringField (value, "orderId");
    document.edition = editionFromName (stringField (value, "edition"));
    if (const auto* a = value.find ("activations"); a != nullptr && a->isInt())
        document.activations = int (std::clamp<std::int64_t> (a->asInt(), 1, 100));
    document.issuedAt = stringField (value, "issuedAt");
    document.updatesUntil = stringField (value, "updatesUntil");
    if (const auto* s = value.find ("sunset"); s != nullptr && s->isBool())
        document.sunset = s->asBool();
    return document;
}

std::string issueCode (const LicenceDocument& document, std::string_view privateKey)
{
    const auto signedText = std::string (codePrefix) + toBase64Url (cv::write (document.toValue()));
    const auto signature = sign (signedText, privateKey);
    if (! signature)
        return {};
    return signedText + "." + toBase64Url (*signature);
}

LicenceStatus verifyCode (std::string_view codeText, std::string_view publicKey,
                          std::string_view expectedProductId, std::int64_t now)
{
    LicenceStatus status;

    std::string code;
    for (char c : codeText)
        if (c != ' ' && c != '\n' && c != '\r' && c != '\t')
            code += c;

    const auto lastDot = code.rfind ('.');
    if (code.rfind (codePrefix, 0) != 0 || lastDot < codePrefix.size())
    {
        status.detail = "This is not a licence code.";
        return status;
    }

    const auto signedText = std::string_view (code).substr (0, lastDot);
    const auto documentBytes = fromBase64Url (signedText.substr (codePrefix.size()));
    const auto signature = fromBase64Url (std::string_view (code).substr (lastDot + 1));

    LicenceDocument document;
    if (documentBytes)
    {
        try
        {
            document = LicenceDocument::fromValue (cv::parse (*documentBytes));
        }
        catch (const std::exception&)
        {
        }
    }

    if (document.productId.empty() || ! signature || signature->empty())
    {
        status.detail = "This is not a licence code.";
        return status;
    }

    status.document = document;

    if (! isKey (publicKey))
    {
        // The build's fault, not the code's, so it says so rather than calling every code forged.
        status.detail = "This build carries no licence key, so nothing can be verified.";
        return status;
    }

    if (! verify (signedText, *signature, publicKey))
    {
        status.state = LicenceStatus::State::tampered;
        status.detail = "This licence does not match its signature: it has been edited, or it "
                        "was not issued for this product.";
        return status;
    }

    // The sunset code is for no product, so it comes before the product check.
    if (document.sunset && document.productId == "*")
    {
        status.state = LicenceStatus::State::sunsetUnlocked;
        status.detail = "Unlocked by the published sunset key. This install is licensed "
                        "permanently and needs nothing further.";
        return status;
    }

    if (! expectedProductId.empty() && document.productId != expectedProductId)
    {
        status.state = LicenceStatus::State::wrongProduct;
        status.detail = "This is a genuine licence for " + document.productId + ", which is not this product.";
        return status;
    }

    if (! document.updatesUntil.empty())
    {
        // A date that cannot be read is no limit rather than an expiry: a typo in a licence must
        // not take away what somebody paid for.
        if (const auto until = parseIsoTime (document.updatesUntil); until && now > *until)
        {
            status.state = LicenceStatus::State::updatesExpired;
            status.detail = "Licensed. Updates released after " + longDate (*until)
                            + " are not included; this version keeps working for good.";
            return status;
        }
    }

    status.state = LicenceStatus::State::licensed;
    status.detail = "Licensed to " + (document.licensee.empty() ? document.email : document.licensee) + ".";
    return status;
}

Edition LicenceStatus::edition() const
{
    if (state == State::sunsetUnlocked)
        return Edition::pro;
    return verified() ? document.edition : Edition::free;
}

bool LicenceStatus::updatesIncluded() const
{
    return state == State::sunsetUnlocked || state == State::licensed;
}

} // namespace cl
