#include "MidiCi.h"
#include <cv/Json.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <map>
#include <optional>
#include <random>
#include <tuple>

namespace conspire::device
{
namespace
{
using wire::Byte;
using wire::Bytes;
using View = std::span<const Byte>;

constexpr std::uint32_t broadcast = 0x0fffffff;
constexpr Byte ciVersion = 0x02, wholeBlock = 0x7f, propertyExchangeBit = 0x08;
constexpr std::size_t ownMaxSysex = 512;
constexpr double defaultTimeoutMs = 3000.0;

enum : Byte
{
    discoveryAsk = 0x70, discoveryReply = 0x71, endpointInquiry = 0x72, endpointReply = 0x73, invalidateMuid = 0x7e,
    profileInquiry = 0x20, profileReply = 0x21, profileOn = 0x22, profileOff = 0x23,
    profileEnabled = 0x24, profileDisabled = 0x25, profileAdded = 0x26, profileRemoved = 0x27,
    capabilityInquiry = 0x30, capabilityReply = 0x31, getInquiry = 0x34, getReply = 0x35,
    setInquiry = 0x36, setReply = 0x37, subscription = 0x38, subscriptionReply = 0x39, notify = 0x3f
};

void put7 (Bytes& out, std::uint32_t value, int count)
{
    for (int i = 0; i < count; ++i) out.push_back (Byte ((value >> (7 * i)) & 0x7f));
}

std::uint32_t read7 (View bytes, std::size_t at, int count)
{
    std::uint32_t value = 0;
    for (int i = 0; i < count; ++i) value |= std::uint32_t (bytes[at + std::size_t (i)] & 0x7f) << (7 * i);
    return value;
}

// F0 7E <device> 0D <sub-ID#2> <version> <source MUID> <destination MUID>
Bytes opening (Byte device, Byte sub, std::uint32_t from, std::uint32_t to)
{
    Bytes m { 0xf0, 0x7e, device, 0x0d, sub, ciVersion };
    put7 (m, from, 4);
    put7 (m, to, 4);
    return m;
}

Bytes finished (Bytes m)
{
    m.push_back (0xf7);
    return m;
}

std::string hexOf (View bytes)
{
    constexpr auto digits = "0123456789ABCDEF";
    std::string out;
    for (auto b : bytes)
    {
        if (! out.empty()) out += ' ';
        out += digits[b >> 4];
        out += digits[b & 15];
    }
    return out;
}

// Mcoded7: each run of seven bytes goes after a byte holding their top bits, the first byte's in bit 6.
Bytes mcoded7 (View in)
{
    Bytes out;
    for (std::size_t i = 0; i < in.size(); i += 7)
    {
        const auto n = std::min<std::size_t> (7, in.size() - i);
        Byte high = 0;
        for (std::size_t j = 0; j < n; ++j)
            if (in[i + j] & 0x80) high |= Byte (1 << (6 - j));
        out.push_back (high);
        for (std::size_t j = 0; j < n; ++j) out.push_back (in[i + j] & 0x7f);
    }
    return out;
}

Bytes uncoded7 (View in)
{
    Bytes out;
    for (std::size_t i = 0; i < in.size(); i += 8)
    {
        const auto high = in[i];
        for (std::size_t j = 1; j < 8 && i + j < in.size(); ++j)
            out.push_back (Byte ((in[i + j] & 0x7f) | (((high >> (7 - j)) & 1) << 7)));
    }
    return out;
}

// JSON as 7-bit text: written compact, and anything past ASCII as \u escapes (lower case, as before).
std::string sevenBit (const cv::Value& value)
{
    const auto text = cv::write (value);
    std::string out;
    const auto escape = [&out] (unsigned unit)
    {
        char buffer[8];
        std::snprintf (buffer, sizeof buffer, "\\u%04x", unit);
        out += buffer;
    };
    for (std::size_t i = 0; i < text.size();)
    {
        const auto c = static_cast<unsigned char> (text[i]);
        if (c < 0x80) { out += char (c); ++i; continue; }
        const std::size_t length = c >= 0xf0 ? 4 : c >= 0xe0 ? 3 : 2;
        std::uint32_t point = c & (0x7f >> length);
        for (std::size_t k = 1; k < length && i + k < text.size(); ++k)
            point = (point << 6) | (static_cast<unsigned char> (text[i + k]) & 0x3f);
        i += length;
        if (point >= 0x10000)
        {
            point -= 0x10000;
            escape (0xd800 + (point >> 10));
            escape (0xdc00 + (point & 0x3ff));
        }
        else escape (point);
    }
    return out;
}

Bytes bytesOf (std::string_view text) { return { text.begin(), text.end() }; }

bool startsWithNoCase (std::string_view text, std::string_view start)
{
    return text.size() >= start.size()
        && std::equal (start.begin(), start.end(), text.begin(), [] (char a, char b) { return std::tolower (a) == std::tolower (b); });
}

bool containsNoCase (std::string_view text, std::string_view part)
{
    for (std::size_t i = 0; i + part.size() <= text.size(); ++i)
        if (startsWithNoCase (text.substr (i), part)) return true;
    return false;
}

std::string textOf (const cv::Object& o, std::string_view key, std::string fallback = {})
{
    auto* v = o.find (key);
    if (v == nullptr || v->isNull()) return fallback;
    return v->isString() ? v->asString() : cv::write (*v);
}

const cv::Object& objectOf (const cv::Value& v)
{
    static const cv::Object empty;
    return v.isObject() ? v.asObject() : empty;
}

// The header of a request: "resource" first, then the rest in alphabetical order, defaults left out.
std::string requestHeader (const std::string& resource, const cv::Value& opts, std::map<std::string, cv::Value> rest)
{
    auto& o = objectOf (opts);
    if (auto id = textOf (o, "resId"); ! id.empty()) rest["resId"] = id;
    if (auto* offset = o.find ("offset"); offset != nullptr && offset->isNumber()) rest["offset"] = std::int64_t (offset->asNumber());
    if (auto* limit = o.find ("limit"); limit != nullptr && limit->isNumber()) rest["limit"] = std::int64_t (limit->asNumber());
    cv::Object header { { "resource", resource } };
    for (auto& [key, value] : rest) header.set (key, value);
    return sevenBit (header);
}

// A subscription's header: every key in alphabetical order.
std::string subscriptionHeader (std::map<std::string, cv::Value> fields)
{
    cv::Object header;
    for (auto& [key, value] : fields) header.set (key, value);
    return sevenBit (header);
}

double timeoutOf (const cv::Value& opts)
{
    auto* t = objectOf (opts).find ("timeoutMs");
    return t != nullptr && t->isNumber() && t->asNumber() > 0 ? t->asNumber() : defaultTimeoutMs;
}

cv::Value answer (bool ok, std::int64_t status, const std::string& message)
{
    return cv::Object { { "ok", ok }, { "status", status }, { "message", message } };
}

/** A body as a script works with it: JSON as a value, text as text, anything else as bytes. */
cv::Value bodyFor (const Bytes& bytes, const std::string& mediaType)
{
    const std::string text (bytes.begin(), bytes.end());
    if (mediaType.empty() || containsNoCase (mediaType, "json"))
    {
        try { return cv::parse (text); }
        catch (const std::exception&) { return text; }
    }
    if (startsWithNoCase (mediaType, "text/")) return text;
    cv::Array out;
    for (auto b : bytes) out.emplace_back (int (b));
    return out;
}

// Messages of property exchange, in as many chunks as the receiver takes: its largest SysEx, counted
// without F0 and F7, less 22 bytes of fixed fields, less the header in the first chunk.
std::vector<Bytes> chunked (Byte sub, std::uint32_t from, std::uint32_t to, Byte requestId,
                            const std::string& header, View body, std::size_t maxSysex)
{
    constexpr std::size_t fixed = 22;
    const auto firstRoom = maxSysex > fixed + header.size() + 1 ? maxSysex - fixed - header.size() : 1;
    const auto room = maxSysex > fixed + 1 ? maxSysex - fixed : 1;
    std::vector<View> pieces;
    if (body.empty()) pieces.push_back (body);
    for (std::size_t at = 0; at < body.size();)
    {
        const auto take = std::min (pieces.empty() ? firstRoom : room, body.size() - at);
        pieces.push_back (body.subspan (at, take));
        at += take;
    }
    std::vector<Bytes> out;
    for (std::size_t i = 0; i < pieces.size(); ++i)
    {
        auto m = opening (wholeBlock, sub, from, to);
        m.push_back (requestId);
        const auto h = i == 0 ? std::string_view (header) : std::string_view();
        put7 (m, std::uint32_t (h.size()), 2);
        m.insert (m.end(), h.begin(), h.end());
        put7 (m, std::uint32_t (pieces.size()), 2);
        put7 (m, std::uint32_t (i + 1), 2);
        put7 (m, std::uint32_t (pieces[i].size()), 2);
        m.insert (m.end(), pieces[i].begin(), pieces[i].end());
        out.push_back (finished (std::move (m)));
    }
    return out;
}

struct Chunk
{
    Byte requestId;
    View header;
    std::uint32_t count, number;
    View data;
};

std::optional<Chunk> readChunk (View b)
{
    if (b.size() < 24) return {};
    const auto headerLength = read7 (b, 15, 2);
    std::size_t at = 17 + headerLength;
    if (at + 6 > b.size() - 1) return {};
    Chunk c { b[14], b.subspan (17, headerLength), read7 (b, at, 2), read7 (b, at + 2, 2), {} };
    const auto length = read7 (b, at + 4, 2);
    at += 6;
    if (at + length > b.size() - 1) return {};
    c.data = b.subspan (at, length);
    return c;
}

int channelNumber (int address) { return address < 16 ? address + 1 : 0; }

Bytes profileBytes (const std::string& hex)
{
    Bytes p (5, 0);
    Bytes parsed;
    try { parsed = wire::parseHex (hex); }
    catch (const std::exception&) {}
    for (std::size_t i = 0; i < p.size() && i < parsed.size(); ++i) p[i] = parsed[i] & 0x7f;
    return p;
}
}

struct MidiCiSession::Impl
{
    struct Profile
    {
        std::string id;
        bool enabled = false;
    };
    struct Device
    {
        Bytes identity;                 // manufacturer 3, family 2, model 2, revision 4, as sent
        Byte category = 0;
        std::size_t maxSysex = ownMaxSysex;
        int limit = 1;
        cv::Value info, channels;
        std::map<std::string, cv::Value> fetched;
        std::map<int, std::vector<Profile>> profiles;   // by device id: 0-15 a channel, 7F the whole device
        int describing = 0;
    };
    struct Reply
    {
        bool failed = false;
        std::string error;
        cv::Object header;
        Bytes body;
    };
    using Done = std::function<void (const Reply&)>;
    struct Request
    {
        std::uint32_t muid = 0;
        Byte sub = getInquiry;
        std::string header;
        Bytes body;
        Done done;
        double deadline = 0;
        int id = -1;        // the request ID once sent
    };
    struct Subscription
    {
        std::uint32_t muid = 0;
        Answer update;
        std::string subscribeId;
        bool accepted = false;
    };
    struct Assembly
    {
        cv::Object header;
        Bytes body;
        std::uint32_t next = 1;
    };

    Send send;
    std::uint32_t own;
    Bytes productId;
    Events events;
    std::function<double()> clock = []
    {
        return std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now().time_since_epoch()).count();
    };
    std::map<std::uint32_t, Device> devices;
    std::vector<std::shared_ptr<Request>> requests;   // in the order asked
    std::map<int, Subscription> subscriptions;
    std::map<std::uint32_t, std::vector<Answer>> profileWaiters;
    std::map<std::tuple<std::uint32_t, Byte, Byte>, Assembly> assemblies;
    int nextId = 1;

    Impl (Send s, std::uint32_t muid) : send (std::move (s))
    {
        std::random_device random;
        own = muid != 0 ? muid & broadcast : 0;
        while (own == 0 || own >= 0x0fffff00) own = random() & broadcast;
        for (int i = 0; i < 16; ++i) productId.push_back (Byte (0x21 + random() % 94));
    }

    void out (const Bytes& m) { if (send) send (m); }

    bool hasPropertyExchange (std::uint32_t muid) const
    {
        auto it = devices.find (muid);
        return it != devices.end() && (it->second.category & propertyExchangeBit) != 0;
    }

    int inFlight (std::uint32_t muid) const
    {
        int n = 0;
        for (auto& r : requests) if (r->muid == muid && r->id >= 0) ++n;
        return n;
    }

    int freeId() const
    {
        for (int id = 0; id < 128; ++id)
            if (std::none_of (requests.begin(), requests.end(), [id] (auto& r) { return r->id == id; })) return id;
        return -1;
    }

    void ask (std::uint32_t muid, Byte sub, std::string header, Bytes body, Done done, double timeoutMs)
    {
        auto r = std::make_shared<Request>();
        r->muid = muid;
        r->sub = sub;
        r->header = std::move (header);
        r->body = std::move (body);
        r->done = std::move (done);
        r->deadline = clock() + timeoutMs;
        requests.push_back (r);
        startWaiting();
    }

    /** Send what waits, keeping each device's limit on requests at once. */
    void startWaiting()
    {
        for (auto& r : std::vector<std::shared_ptr<Request>> (requests))
        {
            if (r->id >= 0) continue;
            auto d = devices.find (r->muid);
            if (d == devices.end() || inFlight (r->muid) >= std::max (1, d->second.limit)) continue;
            const auto id = freeId();
            if (id < 0) return;
            r->id = id;
            for (auto& m : chunked (r->sub, own, r->muid, Byte (id), r->header, r->body, d->second.maxSysex)) out (m);
        }
    }

    /** Take a request out of the list and answer it. Out first, so an answer that asks again is safe. */
    void finish (const std::shared_ptr<Request>& r, const Reply& reply)
    {
        auto it = std::find (requests.begin(), requests.end(), r);
        if (it == requests.end()) return;
        requests.erase (it);
        if (r->done) r->done (reply);
    }

    static Reply failure (std::string why)
    {
        Reply r;
        r.failed = true;
        r.error = std::move (why);
        return r;
    }

    static std::int64_t statusOf (const Reply& r)
    {
        auto* s = r.header.find ("status");
        return s != nullptr && s->isNumber() ? std::int64_t (s->asNumber()) : 200;
    }

    static Bytes bodyOf (const Reply& r)
    {
        const auto encoding = textOf (r.header, "mutualEncoding", "ASCII");
        return encoding == "ASCII" ? r.body : uncoded7 (r.body);
    }

    static cv::Value answerOf (const Reply& r)
    {
        if (r.failed) return answer (false, 0, r.error);
        const auto status = statusOf (r);
        auto result = answer (status >= 200 && status < 300, status, textOf (r.header, "message"));
        const auto mediaType = textOf (r.header, "mediaType", "application/json");
        result.asObject().set ("mediaType", mediaType);
        const auto body = bodyOf (r);
        if (! body.empty()) result.asObject().set ("body", bodyFor (body, mediaType));
        return result;
    }

    static std::optional<cv::Value> jsonOf (const Reply& r)
    {
        if (r.failed || statusOf (r) < 200 || statusOf (r) >= 300) return {};
        const auto body = bodyOf (r);
        try { return cv::parse (std::string (body.begin(), body.end())); }
        catch (const std::exception&) { return {}; }
    }

    void fetch (std::uint32_t muid, const std::string& resource, std::function<void (std::optional<cv::Value>)> then)
    {
        ask (muid, getInquiry, requestHeader (resource, {}, {}), {},
             [then] (const Reply& r) { if (then) then (jsonOf (r)); }, defaultTimeoutMs);
    }

    void describedOne (std::uint32_t muid)
    {
        auto d = devices.find (muid);
        if (d == devices.end() || d->second.describing <= 0) return;
        if (--d->second.describing == 0 && events.described) events.described (muid);
    }

    // After its capabilities: what it offers, then its DeviceInfo and ChannelList when it offers them.
    void describe (std::uint32_t muid)
    {
        devices[muid].describing = 1;
        fetch (muid, "ResourceList", [this, muid] (std::optional<cv::Value> list)
        {
            auto d = devices.find (muid);
            if (d == devices.end()) return;
            if (list && list->isArray())
                for (auto& entry : list->asArray())
                {
                    const auto name = textOf (objectOf (entry), "resource");
                    if (name != "DeviceInfo" && name != "ChannelList") continue;
                    ++d->second.describing;
                    fetch (muid, name, [this, muid, name] (std::optional<cv::Value> value)
                    {
                        auto device = devices.find (muid);
                        if (device == devices.end()) return;
                        if (value) (name == "DeviceInfo" ? device->second.info : device->second.channels) = *value;
                        describedOne (muid);
                    });
                }
            describedOne (muid);
        });
    }

    void endDevice (std::uint32_t muid, const std::string& why)
    {
        for (auto& r : std::vector<std::shared_ptr<Request>> (requests))
            if (r->muid == muid) finish (r, failure (why));
        for (auto it = subscriptions.begin(); it != subscriptions.end();)
        {
            if (it->second.muid != muid) { ++it; continue; }
            auto update = std::move (it->second.update);
            it = subscriptions.erase (it);
            if (update) update (cv::Object { { "command", "end" }, { "ok", true }, { "message", why } });
        }
        profileWaiters.erase (muid);
        std::erase_if (assemblies, [muid] (auto& a) { return std::get<0> (a.first) == muid; });
    }

    cv::Value profilesOf (std::uint32_t muid) const
    {
        cv::Array out;
        auto d = devices.find (muid);
        if (d == devices.end()) return out;
        std::vector<int> addresses { wholeBlock };
        for (int c = 0; c < 16; ++c) addresses.push_back (c);
        for (auto address : addresses)
        {
            auto states = d->second.profiles.find (address);
            if (states == d->second.profiles.end()) continue;
            const auto channel = channelNumber (address);
            for (bool enabled : { true, false })
                for (auto& p : states->second)
                    if (p.enabled == enabled)
                        out.emplace_back (cv::Object { { "id", p.id }, { "address", channel == 0 ? cv::Value ("device") : cv::Value (channel) },
                                                       { "enabled", enabled } });
        }
        return out;
    }

    void receiveProperty (Byte sub, std::uint32_t from, View b)
    {
        auto chunk = readChunk (b);
        if (! chunk) return;
        const auto key = std::make_tuple (from, sub, chunk->requestId);
        auto request = std::find_if (requests.begin(), requests.end(), [&] (auto& r)
        {
            return r->muid == from && r->id == chunk->requestId && r->sub + 1 == sub;
        });
        auto asked = request != requests.end() ? *request : nullptr;
        if (chunk->number == 1)
        {
            Assembly a;
            try { a.header = objectOf (cv::parse (std::string (chunk->header.begin(), chunk->header.end()))); }
            catch (const std::exception&) {}
            assemblies[key] = std::move (a);
        }
        auto a = assemblies.find (key);
        if (a == assemblies.end() || a->second.next != chunk->number)
        {
            if (a != assemblies.end()) assemblies.erase (a);
            if (asked) finish (asked, failure ("the device ended the reply before it was whole"));
            return;
        }
        a->second.body.insert (a->second.body.end(), chunk->data.begin(), chunk->data.end());
        ++a->second.next;
        if (chunk->number < chunk->count) return;
        Reply reply;
        reply.header = std::move (a->second.header);
        reply.body = std::move (a->second.body);
        assemblies.erase (a);

        if (sub == subscription)
        {
            // An update from the device: answered, then handed to whoever follows it.
            auto known = devices.find (from);
            out (chunked (subscriptionReply, own, from, chunk->requestId, R"({"status":200})", {},
                          known != devices.end() ? known->second.maxSysex : ownMaxSysex).front());
            const auto command = textOf (reply.header, "command");
            const auto id = textOf (reply.header, "subscribeId");
            for (auto it = subscriptions.begin(); it != subscriptions.end(); ++it)
            {
                if (it->second.muid != from || ! it->second.accepted || it->second.subscribeId != id) continue;
                cv::Object update { { "command", command }, { "ok", true } };
                const auto body = bodyOf (reply);
                if (! body.empty()) update.set ("body", bodyFor (body, textOf (reply.header, "mediaType", "application/json")));
                auto follow = it->second.update;
                if (command == "end") subscriptions.erase (it);
                if (follow) follow (update);
                return;
            }
            return;
        }
        if (sub == notify)
        {
            for (auto& r : std::vector<std::shared_ptr<Request>> (requests))
                if (r->muid == from && r->id == chunk->requestId) finish (r, failure ("the device cancelled the request"));
            return;
        }
        if (asked) finish (asked, reply);
    }

    void receiveProfile (Byte sub, std::uint32_t from, int address, View b)
    {
        auto d = devices.find (from);
        if (d == devices.end()) return;
        auto& list = d->second.profiles[address];
        if (sub == profileReply)
        {
            list.clear();
            std::size_t at = 14;
            for (bool enabled : { true, false })
            {
                if (at + 2 > b.size() - 1) return;
                const auto count = read7 (b, at, 2);
                at += 2;
                for (std::uint32_t i = 0; i < count && at + 5 <= b.size() - 1; ++i, at += 5)
                    list.push_back ({ hexOf (b.subspan (at, 5)), enabled });
            }
            if (address != wholeBlock) return;
            auto waiting = profileWaiters.find (from);
            if (waiting == profileWaiters.end()) return;
            auto answers = std::move (waiting->second);
            profileWaiters.erase (waiting);
            const auto all = profilesOf (from);
            for (auto& done : answers) if (done) done (all);
            return;
        }
        if (b.size() < 20) return;
        const auto id = hexOf (b.subspan (14, 5));
        auto entry = std::find_if (list.begin(), list.end(), [&] (auto& p) { return p.id == id; });
        if (sub == profileRemoved) { if (entry != list.end()) list.erase (entry); return; }
        if (sub == profileAdded) { if (entry == list.end()) list.push_back ({ id, false }); return; }
        const bool enabled = sub == profileEnabled;
        if (entry == list.end()) list.push_back ({ id, enabled });
        else entry->enabled = enabled;
        if (events.profileChanged) events.profileChanged (from, id, channelNumber (address), enabled);
    }

    void receive (View b)
    {
        if (b.size() < 15 || b[0] != 0xf0 || b[1] != 0x7e || b[3] != 0x0d || b.back() != 0xf7) return;
        const auto sub = b[4];
        const auto from = read7 (b, 6, 4), to = read7 (b, 10, 4);
        if (from == own || (to != own && to != broadcast)) return;
        switch (sub)
        {
            case discoveryAsk:
            {
                auto m = opening (wholeBlock, discoveryReply, own, from);
                for (Byte b0 : { 0x7d, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }) m.push_back (b0);
                m.push_back (propertyExchangeBit);
                put7 (m, ownMaxSysex, 4);
                m.push_back (0);            // output path
                m.push_back (0x7f);         // no function block
                out (finished (std::move (m)));
                return;
            }
            case discoveryReply:
            {
                if (b.size() < 31) return;
                const bool known = devices.contains (from);
                auto& d = devices[from];
                d.identity.assign (b.begin() + 14, b.begin() + 25);
                d.category = b[25];
                d.maxSysex = std::max<std::size_t> (128, read7 (b, 26, 4));
                if (known) return;
                if (d.category & propertyExchangeBit)
                    out (finished ([&] { auto m = opening (wholeBlock, capabilityInquiry, own, from); m.push_back (0x7f); m.push_back (0); m.push_back (0); return m; }()));
                out (finished ([&] { auto m = opening (wholeBlock, endpointInquiry, own, from); m.push_back (0); return m; }()));
                if (events.added) events.added (from);
                return;
            }
            case endpointInquiry:
            {
                auto m = opening (wholeBlock, endpointReply, own, from);
                m.push_back (b[14]);
                const bool product = b[14] == 0;
                put7 (m, product ? std::uint32_t (productId.size()) : 0, 2);
                if (product) m.insert (m.end(), productId.begin(), productId.end());
                out (finished (std::move (m)));
                return;
            }
            case invalidateMuid:
            {
                if (b.size() < 19) return;
                const auto gone = read7 (b, 14, 4);
                if (! devices.contains (gone)) return;
                endDevice (gone, "the device is gone");
                devices.erase (gone);
                if (events.removed) events.removed (gone);
                return;
            }
            case capabilityReply:
            {
                auto d = devices.find (from);
                if (d == devices.end() || b.size() < 16) return;
                d->second.limit = std::max (1, int (b[14]));
                describe (from);
                return;
            }
            case getReply: case setReply: case subscriptionReply: case subscription: case notify:
                receiveProperty (sub, from, b);
                startWaiting();
                return;
            case profileReply: case profileEnabled: case profileDisabled: case profileAdded: case profileRemoved:
                receiveProfile (sub, from, b[2], b);
                return;
            default:
                return;
        }
    }
};

MidiCiSession::MidiCiSession (Send send, std::uint32_t muid) : impl (std::make_unique<Impl> (std::move (send), muid)) {}

MidiCiSession::~MidiCiSession()
{
    auto m = opening (wholeBlock, invalidateMuid, impl->own, broadcast);
    put7 (m, impl->own, 4);
    impl->out (finished (std::move (m)));
}

void MidiCiSession::setEvents (Events e) { impl->events = std::move (e); }
void MidiCiSession::setClock (std::function<double()> c) { impl->clock = std::move (c); }

Bytes MidiCiSession::discoveryInquiry (std::uint32_t muid)
{
    auto m = opening (wholeBlock, discoveryAsk, muid, broadcast);
    // Who we are: 7D (non-commercial) 00 00, family, model and revision all zero.
    for (Byte b : { 0x7d, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }) m.push_back (b);
    m.push_back (propertyExchangeBit);
    put7 (m, ownMaxSysex, 4);
    m.push_back (0);            // output path
    return finished (std::move (m));
}

void MidiCiSession::startDiscovery() { impl->out (discoveryInquiry (impl->own)); }
void MidiCiSession::receive (std::span<const std::uint8_t> sysex) { impl->receive (sysex); }
std::uint32_t MidiCiSession::muid() const { return impl->own; }

std::vector<std::uint32_t> MidiCiSession::devices() const
{
    std::vector<std::uint32_t> out;
    for (auto& [muid, d] : impl->devices) out.push_back (muid);
    return out;
}

cv::Value MidiCiSession::describe (std::uint32_t muid) const
{
    auto it = impl->devices.find (muid);
    if (it == impl->devices.end()) return {};
    auto& id = it->second.identity;
    const View all (id);
    // A one-byte manufacturer ID is { id, 0, 0 }; a three-byte one, 00 H L.
    cv::Object o { { "muid", std::int64_t (muid) },
                   { "manufacturer", hexOf (all.subspan (0, id[0] != 0 ? 1 : 3)) },
                   { "family", hexOf (all.subspan (3, 2)) },
                   { "model", hexOf (all.subspan (5, 2)) },
                   { "version", hexOf (all.subspan (7, 4)) },
                   { "propertyExchange", (it->second.category & propertyExchangeBit) != 0 },
                   { "profiles", (it->second.category & 0x04) != 0 } };
    if (it->second.info.isObject())
    {
        cv::Object words;
        for (auto key : { "manufacturer", "family", "model", "version" })
            if (auto* v = it->second.info.asObject().find (key)) words.set (key, *v);
        o.set ("names", words);
    }
    return o;
}

cv::Value MidiCiSession::deviceInfo (std::uint32_t muid) const
{
    auto it = impl->devices.find (muid);
    return it != impl->devices.end() ? it->second.info : cv::Value();
}

cv::Value MidiCiSession::channelList (std::uint32_t muid) const
{
    auto it = impl->devices.find (muid);
    return it != impl->devices.end() ? it->second.channels : cv::Value();
}

void MidiCiSession::fetch (std::uint32_t muid, const std::string& resource)
{
    if (! impl->devices.contains (muid)) return;
    impl->fetch (muid, resource, [i = impl.get(), muid, resource] (std::optional<cv::Value> value)
    {
        auto d = i->devices.find (muid);
        if (value && d != i->devices.end()) d->second.fetched[resource] = *value;
    });
}

cv::Value MidiCiSession::fetched (std::uint32_t muid, const std::string& resource) const
{
    auto d = impl->devices.find (muid);
    if (d == impl->devices.end()) return {};
    auto f = d->second.fetched.find (resource);
    return f != d->second.fetched.end() ? f->second : cv::Value();
}

bool MidiCiSession::get (std::uint32_t muid, const std::string& resource, const cv::Value& opts, Answer done)
{
    if (! impl->hasPropertyExchange (muid)) return false;
    impl->ask (muid, getInquiry, requestHeader (resource, opts, {}), {},
               [done] (const Impl::Reply& r) { if (done) done (Impl::answerOf (r)); }, timeoutOf (opts));
    return true;
}

bool MidiCiSession::set (std::uint32_t muid, const std::string& resource, const cv::Value& body, const cv::Value& opts, Answer done)
{
    if (! impl->hasPropertyExchange (muid)) return false;
    auto& o = objectOf (opts);
    std::map<std::string, cv::Value> rest;
    if (auto* partial = o.find ("partial"); partial != nullptr && partial->isBool() && partial->asBool()) rest["setPartial"] = true;
    const auto mediaType = textOf (o, "mediaType");
    Bytes bytes;
    if (body.isString() && (mediaType.empty() || startsWithNoCase (mediaType, "text/")))
    {
        rest["mediaType"] = mediaType.empty() ? std::string ("text/plain") : mediaType;
        rest["mutualEncoding"] = "Mcoded7";
        bytes = mcoded7 (bytesOf (body.asString()));
    }
    else if (body.isArray() && ! mediaType.empty() && ! containsNoCase (mediaType, "json"))
    {
        rest["mediaType"] = mediaType;
        rest["mutualEncoding"] = "Mcoded7";
        Bytes raw;
        for (auto& b : body.asArray()) raw.push_back (Byte (b.isNumber() ? std::int64_t (b.asNumber()) : 0));
        bytes = mcoded7 (raw);
    }
    else bytes = bytesOf (sevenBit (body));
    impl->ask (muid, setInquiry, requestHeader (resource, opts, std::move (rest)), std::move (bytes),
               [done] (const Impl::Reply& r) { if (done) done (Impl::answerOf (r)); }, timeoutOf (opts));
    return true;
}

int MidiCiSession::subscribe (std::uint32_t muid, const std::string& resource, const cv::Value& opts, Answer update)
{
    if (! impl->hasPropertyExchange (muid)) return 0;
    const auto id = impl->nextId++;
    impl->subscriptions[id] = { muid, std::move (update), {}, false };
    std::map<std::string, cv::Value> fields { { "command", "start" }, { "resource", resource } };
    if (auto resId = textOf (objectOf (opts), "resId"); ! resId.empty()) fields["resId"] = resId;
    impl->ask (muid, subscription, subscriptionHeader (fields), {}, [i = impl.get(), id] (const Impl::Reply& r)
    {
        auto it = i->subscriptions.find (id);
        if (it == i->subscriptions.end()) return;
        const auto status = r.failed ? 0 : Impl::statusOf (r);
        if (status >= 200 && status < 300 && r.header.contains ("subscribeId"))
        {
            it->second.accepted = true;
            it->second.subscribeId = textOf (r.header, "subscribeId");
            return;
        }
        auto follow = std::move (it->second.update);
        i->subscriptions.erase (it);
        if (follow) follow (cv::Object { { "command", "end" }, { "ok", false }, { "message", "the device did not take the subscription" } });
    }, timeoutOf (opts));
    return id;
}

bool MidiCiSession::unsubscribe (int id)
{
    auto it = impl->subscriptions.find (id);
    if (it == impl->subscriptions.end()) return false;
    auto sub = std::move (it->second);
    impl->subscriptions.erase (it);
    if (sub.accepted)
        impl->ask (sub.muid, subscription, subscriptionHeader ({ { "command", "end" }, { "subscribeId", sub.subscribeId } }), {}, {}, defaultTimeoutMs);
    return true;
}

cv::Value MidiCiSession::profiles (std::uint32_t muid) const { return impl->profilesOf (muid); }

cv::Value MidiCiSession::blockProfiles (std::uint32_t muid) const
{
    cv::Array out;
    auto d = impl->devices.find (muid);
    if (d == impl->devices.end()) return out;
    auto states = d->second.profiles.find (wholeBlock);
    if (states == d->second.profiles.end()) return out;
    for (bool active : { true, false })
        for (auto& p : states->second)
            if (p.enabled == active) out.emplace_back (cv::Object { { "id", p.id }, { "active", active } });
    return out;
}

void MidiCiSession::inquireProfiles (std::uint32_t muid, Answer done)
{
    if (done) impl->profileWaiters[muid].push_back (std::move (done));
    impl->out (finished (opening (wholeBlock, profileInquiry, impl->own, muid)));
}

void MidiCiSession::setProfile (std::uint32_t muid, const std::string& profileHex, bool on, int channel)
{
    const bool oneChannel = channel >= 1 && channel <= 16;
    auto m = opening (oneChannel ? Byte (channel - 1) : wholeBlock, on ? profileOn : profileOff, impl->own, muid);
    auto id = profileBytes (profileHex);
    m.insert (m.end(), id.begin(), id.end());
    put7 (m, on && oneChannel ? 1 : 0, 2);    // channels asked for: one on a channel, none for the whole device
    impl->out (finished (std::move (m)));
}

bool MidiCiSession::tick()
{
    const auto now = impl->clock();
    for (auto& r : std::vector<std::shared_ptr<Impl::Request>> (impl->requests))
    {
        if (r->deadline > now) continue;
        if (r->id >= 0)
        {
            // Told the request is given up on: a Notify with status 144.
            auto d = impl->devices.find (r->muid);
            impl->out (chunked (notify, impl->own, r->muid, Byte (r->id), R"({"status":144})", {},
                                d != impl->devices.end() ? d->second.maxSysex : ownMaxSysex).front());
        }
        impl->finish (r, Impl::failure ("no reply in time"));
    }
    impl->startWaiting();
    return busy();
}

bool MidiCiSession::busy() const
{
    return ! impl->requests.empty() || ! impl->subscriptions.empty() || ! impl->profileWaiters.empty();
}
}
