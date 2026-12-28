#pragma once

#include <cb/Files.h>
#include <cb/Text.h>
#include <cv/Value.h>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// SysexHandshake — how a hardware part's synth answers the system-exclusive it is sent.
//
// Total recall sends a captured patch back one message per tick and never listens, which is
// right for most synths and wrong for the ones that talk back. Some answer every message and
// expect the next one to wait for that answer (the AMYboard acknowledges each control frame with
// `AK` and wants the next frame held until it has); some answer a whole dump with "loaded" or
// "load error" (Korg's DATA LOAD COMPLETED / DATA LOAD ERROR); the MIDI Sample Dump Standard has
// ACK, NAK and WAIT. Sent blind, the fast ones are fine, the slow ones drop the tail, and a
// refusal is indistinguishable from success.
//
// A handshake is three lists of patterns and three rules:
//   ack      — the synth took the message: send the next one now.
//   refuse   — it did not: send it again (up to `retries`), then stop or carry on (`onRefuse`).
//   wait     — it is busy: start the timeout again.
//   timeoutMs, onTimeout — how long to wait for any of them, and what silence means.
//
// A pattern is hex bytes separated by spaces. `??` is any one byte, a `?` in place of one hex
// digit is any value of that digit (`3?` is 30-3F: Korg's "3g", the channel in the low nibble),
// and `*` is any run of bytes, empty included (a model id whose length varies, a traceback).
// The whole message must match: "F0 00 03 45 41 4B F7" is that message and nothing longer.
//
// Two more things a synth can need, both optional:
//   dumpRequest — the bytes that ask it for its patch, sent when a capture is armed, so nobody has
//                 to find the synth's own "send" button. `dumpEnd` patterns say when it is done.
//   loadFormat  — how a captured dump becomes the messages that load it, for a synth whose dump
//                 is not its load format. Empty is "send it back as captured", which is right for
//                 nearly every synth. "amyboard" is the one so far (see toLoadMessages).
//
// Like the patch itself, none of this is understood: a match is a match. Which synth needs which
// handshake is the one thing that has to be known, so a few are named (`presets()`), one of them
// recognised by its port name, and anything else can be written by hand.
//
// Plain data and text, so a plain test executable can prove it.

namespace conspire::handshake
{

/** One compiled pattern. Each element is a (mask, value) byte, or a star. */
class Pattern
{
public:
    /** Parses `text`; on failure returns nullopt and names the token in `error`. */
    static std::optional<Pattern> parse (const std::string& text, std::string& error)
    {
        Pattern pattern;
        pattern.source = txt::trim (text);
        const auto tokens = txt::tokens (pattern.source, " ,\t");
        for (auto token : tokens)
        {
            token = txt::toUpperCase (txt::trim (token));
            if (token.empty())
                continue;
            if (token == "*")
            {
                if (pattern.elements.empty() || ! pattern.elements.back().star)
                    pattern.elements.push_back ({ 0, 0, true });
                continue;
            }
            if (token.length() != 2)
            {
                error = "\"" + token + "\" is not a byte: write two hex digits, ?? or *.";
                return std::nullopt;
            }
            Element element;
            for (int i = 0; i < 2; ++i)
            {
                const auto c = token[(std::size_t) i];
                const auto shift = i == 0 ? 4 : 0;
                if (c == '?')
                    continue;
                const auto digit = c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
                if (digit < 0)
                {
                    error = "\"" + token + "\" is not a byte: write two hex digits, ?? or *.";
                    return std::nullopt;
                }
                element.mask  = (std::uint8_t) (element.mask  | (0x0f << shift));
                element.value = (std::uint8_t) (element.value | (digit << shift));
            }
            pattern.elements.push_back (element);
        }
        if (pattern.elements.empty())
        {
            error = "An empty pattern would match nothing.";
            return std::nullopt;
        }
        return pattern;
    }

    bool matches (const std::uint8_t* data, size_t size) const noexcept
    {
        return matchFrom (0, data, size);
    }

    const std::string& text() const noexcept { return source; }

private:
    struct Element
    {
        std::uint8_t mask = 0, value = 0;
        bool star = false;
    };

    bool matchFrom (size_t index, const std::uint8_t* data, size_t size) const noexcept
    {
        for (; index < elements.size(); ++index)
        {
            const auto& element = elements[index];
            if (element.star)
            {
                // A trailing star takes the rest; otherwise try every split. Patterns are a few
                // bytes long and replies a few hundred, so the backtracking stays small.
                if (index + 1 == elements.size())
                    return true;
                for (size_t skip = 0; skip <= size; ++skip)
                    if (matchFrom (index + 1, data + skip, size - skip))
                        return true;
                return false;
            }
            if (size == 0 || (data[0] & element.mask) != element.value)
                return false;
            ++data;
            --size;
        }
        return size == 0;
    }

    std::string source;
    std::vector<Element> elements;
};

/** What a hardware part asks for. Stored with the part; `mode` decides where the rules come
    from: "auto" (a preset recognised by the port's name, else none), "none", a preset's id,
    or "custom" (the fields below). */
struct Setting
{
    std::string mode { "auto" };
    std::vector<std::string> ack, refuse, wait;
    int timeoutMs = 1000;
    std::string onTimeout { "continue" };   // "continue" | "stop"
    std::string onRefuse  { "stop" };       // "stop" | "continue"
    int retries = 0;
    std::string dumpRequest;                // hex, F0 … F7, one or more messages; custom only

    bool isAuto() const noexcept { return mode.empty() || mode == "auto"; }

    cv::Value toVar() const
    {
        cv::Object obj;
        obj.set ("mode", isAuto() ? std::string ("auto") : mode);
        if (mode == "custom")
        {
            const auto list = [] (const std::vector<std::string>& items)
            {
                cv::Array out;
                for (const auto& item : items)
                    out.emplace_back (item);
                return cv::Value (std::move (out));
            };
            obj.set ("ack", list (ack));
            obj.set ("refuse", list (refuse));
            obj.set ("wait", list (wait));
            obj.set ("timeoutMs", timeoutMs);
            obj.set ("onTimeout", onTimeout);
            obj.set ("onRefuse", onRefuse);
            obj.set ("retries", retries);
            obj.set ("dumpRequest", dumpRequest);
        }
        return cv::Value (std::move (obj));
    }

    /** Reads what toVar wrote. Anything absent or unknown reads as its default, so a session
        from before handshakes existed is "auto". */
    static Setting fromVar (const cv::Value& v)
    {
        Setting setting;
        if (! v.isObject())
            return setting;
        const auto text = [&v] (const char* key)
        {
            const auto* field = v.find (key);
            if (field == nullptr || field->isNull()) return std::string();
            if (field->isString()) return field->asString();
            if (field->isInt()) return std::to_string (field->asInt());
            if (field->isBool()) return std::string (field->asBool() ? "1" : "0");
            if (field->isDouble()) return txt::fromDouble (field->asDouble());
            return std::string();
        };
        const auto number = [&v] (const char* key, int fallback)
        {
            const auto* field = v.find (key);
            if (field == nullptr || field->isNull()) return fallback;
            if (field->isInt()) return (int) field->asInt();
            if (field->isDouble()) return (int) field->asDouble();
            if (field->isBool()) return field->asBool() ? 1 : 0;
            if (field->isString()) return txt::intValue (field->asString());
            return 0;
        };
        const auto mode = txt::trim (text ("mode"));
        setting.mode = mode.empty() ? std::string ("auto") : mode;
        const auto list = [&v] (const char* key)
        {
            std::vector<std::string> out;
            const auto* items = v.find (key);
            if (items != nullptr && items->isArray())
                for (const auto& item : items->asArray())
                    if (item.isString() && ! txt::trim (item.asString()).empty())
                        out.push_back (txt::trim (item.asString()));
            return out;
        };
        setting.ack = list ("ack");
        setting.refuse = list ("refuse");
        setting.wait = list ("wait");
        setting.timeoutMs = std::clamp (number ("timeoutMs", 1000), 10, 60000);
        setting.onTimeout = text ("onTimeout") == "stop" ? "stop" : "continue";
        setting.onRefuse = text ("onRefuse") == "continue" ? "continue" : "stop";
        setting.retries = std::clamp (number ("retries", 0), 0, 10);
        setting.dumpRequest = txt::trim (text ("dumpRequest"));
        return setting;
    }
};

/** A named handshake. `portHints` are lower-case pieces of a MIDI port's name that are enough
    to recognise the synth; only a preset that has them is ever chosen without being asked for. */
struct Preset
{
    std::string id, name, note;
    std::vector<std::string> portHints;
    std::vector<std::string> ack, refuse, wait;
    int timeoutMs = 1000;
    std::string onTimeout { "continue" };
    std::string onRefuse { "stop" };
    int retries = 0;
    std::string dumpRequest;
    std::vector<std::string> dumpEnd;
    std::string loadFormat;
};

inline const std::vector<Preset>& presets()
{
    static const std::vector<Preset> list = []
    {
        std::vector<Preset> out;

        // docs/amyboard/control_api.md: `AK` after every control frame, fully processed; the
        // web editor waits 5 s and then goes on. The only failure it reports is a sketch's
        // traceback (`X`), which can come from the running sketch rather than the frame just
        // sent, so it is counted and shown, not treated as a refusal that stops the send.
        Preset amy;
        amy.id = "amyboard";
        amy.name = "AMYboard";
        amy.note = "Asks for the patch on capture, waits for AK after every frame, reports a sketch error (X).";
        amy.portHints = { "amyboard" };
        amy.ack = { "F0 00 03 45 41 4B F7" };
        amy.refuse = { "F0 00 03 45 58 * F7" };
        amy.timeoutMs = 5000;
        amy.onRefuse = "continue";
        // zDZ dumps the whole live synth state; the reply is base64 in '0' (one frame) or
        // 'C' … 'E' frames, and the text inside is wire commands, which is what loads it.
        amy.dumpRequest = "F0 00 03 45 7A 44 5A F7";
        amy.dumpEnd = { "F0 00 03 45 30 * F7", "F0 00 03 45 45 * F7" };
        amy.loadFormat = "amyboard";
        out.push_back (amy);

        // Korg's MIDI implementations answer a received dump with DATA LOAD COMPLETED (23) or
        // DATA LOAD ERROR (24), and a write with WRITE COMPLETED (21) or WRITE ERROR (22):
        // F0 42 3g <model id> <function> F7. The model id is one byte on older instruments and
        // several on newer ones, hence the star. Not recognised by port name: plenty of Korg
        // gear never answers, and waiting for it would only be slow.
        Preset korg;
        korg.id = "korg";
        korg.name = "Korg (data load completed / error)";
        korg.note = "Waits for DATA LOAD COMPLETED or WRITE COMPLETED; stops on an error.";
        korg.ack = { "F0 42 3? * 23 F7", "F0 42 3? * 21 F7" };
        korg.refuse = { "F0 42 3? * 24 F7", "F0 42 3? * 22 F7" };
        korg.timeoutMs = 2000;
        out.push_back (korg);

        // Universal non-real-time handshake (MIDI Sample Dump Standard; File Dump uses the
        // same): F0 7E <channel> 7F|7E|7C <packet> F7 — ACK, NAK, WAIT.
        Preset universal;
        universal.id = "universal";
        universal.name = "Universal ACK / NAK / WAIT";
        universal.note = "MIDI Sample Dump and File Dump handshake; a NAK resends the message.";
        universal.ack = { "F0 7E ?? 7F ?? F7" };
        universal.refuse = { "F0 7E ?? 7E ?? F7" };
        universal.wait = { "F0 7E ?? 7C ?? F7" };
        universal.timeoutMs = 200;
        universal.retries = 3;
        out.push_back (universal);

        return out;
    }();
    return list;
}

inline const Preset* findPreset (const std::string& id)
{
    for (const auto& preset : presets())
        if (preset.id == id)
            return &preset;
    return nullptr;
}

/** The preset a port's name gives away, if any. */
inline const Preset* recognise (const std::string& portName)
{
    const auto name = txt::toLowerCase (portName);
    if (name.empty())
        return nullptr;
    for (const auto& preset : presets())
        for (const auto& hint : preset.portHints)
            if (txt::contains (name, hint))
                return &preset;
    return nullptr;
}

/** Literal system-exclusive written as hex ("F0 00 03 45 7A 44 5A F7", or several messages one
    after another). Every message must open with F0 and close with F7, with data bytes below 80
    between: this goes to a synth as it is, so a typo is refused here rather than sent. */
inline bool parseMessages (const std::string& text, std::vector<std::uint8_t>& out, std::string& error)
{
    out.clear();
    bool inside = false;
    for (auto token : txt::tokens (txt::trim (text), " ,\t"))
    {
        token = txt::toUpperCase (txt::trim (token));
        if (token.empty())
            continue;
        if (token.length() != 2 || ! txt::containsOnly (token, "0123456789ABCDEF"))
        {
            error = "\"" + token + "\" is not a byte: write two hex digits.";
            return false;
        }
        const auto byte = (std::uint8_t) txt::hexValue32 (token);
        if (byte == 0xF0)
        {
            if (inside)
            {
                error = "A message starts (F0) before the last one ended (F7).";
                return false;
            }
            inside = true;
        }
        else if (byte == 0xF7)
        {
            if (! inside)
            {
                error = "F7 ends a message that never started.";
                return false;
            }
            inside = false;
        }
        else if (! inside)
        {
            error = "Every message has to start with F0.";
            return false;
        }
        else if (byte >= 0x80)
        {
            error = "\"" + token + "\" cannot appear inside a message: data bytes are 00-7F.";
            return false;
        }
        out.push_back (byte);
    }
    if (inside)
    {
        error = "The last message is missing its F7.";
        return false;
    }
    return true;
}

/** The rules a send follows, compiled. Inactive is "send blind, one message per tick", which
    is what every hardware part did before handshakes existed. */
struct Rules
{
    bool active = false;
    std::string id;        // preset id, "custom", or empty
    std::string name;      // what the UI calls it
    std::string source;    // "auto" | "chosen" | "custom" | "none"
    std::vector<Pattern> ack, refuse, wait;
    int timeoutMs = 1000;
    bool stopOnTimeout = false;
    bool stopOnRefuse = true;
    int retries = 0;
    std::vector<std::uint8_t> dumpRequest;   // empty: wait for the synth's own send button
    std::vector<Pattern> dumpEnd;           // the reply that says the dump is complete
    std::string loadFormat;                // empty: send back as captured

    static bool anyMatch (const std::vector<Pattern>& patterns, const std::uint8_t* data, size_t size)
    {
        for (const auto& pattern : patterns)
            if (pattern.matches (data, size))
                return true;
        return false;
    }

    bool isAck (const std::uint8_t* d, size_t n) const     { return anyMatch (ack, d, n); }
    bool isRefusal (const std::uint8_t* d, size_t n) const { return anyMatch (refuse, d, n); }
    bool isWait (const std::uint8_t* d, size_t n) const    { return anyMatch (wait, d, n); }
    /** A reply of any of the three kinds: what a capture leaves out of the patch. */
    bool isReply (const std::uint8_t* d, size_t n) const   { return isAck (d, n) || isRefusal (d, n) || isWait (d, n); }

    cv::Value toVar() const
    {
        return cv::Object {
            { "active", active },
            { "id", id },
            { "name", name },
            { "source", source },
            { "asksForPatch", ! dumpRequest.empty() },
            { "converts", ! loadFormat.empty() },
        };
    }
};

/** Compiles a list of pattern texts; the first one that does not parse is named in `error`. */
inline bool compile (const std::vector<std::string>& texts, std::vector<Pattern>& out, std::string& error)
{
    out.clear();
    for (const auto& text : texts)
    {
        std::string why;
        auto pattern = Pattern::parse (text, why);
        if (! pattern)
        {
            error = why;
            return false;
        }
        out.push_back (std::move (*pattern));
    }
    return true;
}

/** What `setting` means for a synth on `portName`. Patterns in a stored custom setting were
    checked when they were set; one that no longer parses leaves the part blind rather than
    half-handshaking. */
inline Rules resolve (const Setting& setting, const std::string& portName)
{
    Rules rules;
    const Preset* preset = nullptr;
    if (setting.isAuto())
    {
        preset = recognise (portName);
        rules.source = preset != nullptr ? "auto" : "none";
    }
    else if (setting.mode == "none")
    {
        rules.source = "none";
        return rules;
    }
    else if (setting.mode == "custom")
    {
        std::string error;
        rules.source = "custom";
        rules.id = "custom";
        rules.name = "Custom";
        if (! compile (setting.ack, rules.ack, error) || ! compile (setting.refuse, rules.refuse, error)
            || ! compile (setting.wait, rules.wait, error))
            return Rules {};
        rules.timeoutMs = setting.timeoutMs;
        rules.stopOnTimeout = setting.onTimeout == "stop";
        rules.stopOnRefuse = setting.onRefuse != "continue";
        rules.retries = setting.retries;
        if (! setting.dumpRequest.empty() && ! parseMessages (setting.dumpRequest, rules.dumpRequest, error))
            rules.dumpRequest.clear();
        // Without an ack there is nothing to wait for; refusals alone are still worth hearing.
        rules.active = ! rules.ack.empty() || ! rules.refuse.empty();
        return rules;
    }
    else
    {
        preset = findPreset (setting.mode);
        rules.source = preset != nullptr ? "chosen" : "none";
    }

    if (preset == nullptr)
        return rules;

    std::string error;
    compile (preset->ack, rules.ack, error);
    compile (preset->refuse, rules.refuse, error);
    compile (preset->wait, rules.wait, error);
    rules.active = true;
    rules.id = preset->id;
    rules.name = preset->name;
    rules.timeoutMs = preset->timeoutMs;
    rules.stopOnTimeout = preset->onTimeout == "stop";
    rules.stopOnRefuse = preset->onRefuse != "continue";
    rules.retries = preset->retries;
    if (! preset->dumpRequest.empty())
        parseMessages (preset->dumpRequest, rules.dumpRequest, error);
    compile (preset->dumpEnd, rules.dumpEnd, error);
    rules.loadFormat = preset->loadFormat;
    return rules;
}

using Message = std::vector<std::uint8_t>;

/** The AMYboard's dump, made into the messages that load it.

    A `zDZ` reply is base64 in tagged frames, F0 00 03 45 <tag> <base64> F7: '0' is a whole dump
    in one frame, 'C' a chunk with more to follow, 'E' the last chunk. Each frame's base64 is
    decoded on its own and the pieces joined in order; a '0' starts over, as the board's own
    client does (tools/amyboardctl in tulipcc). The text is newline-separated AMY wire commands,
    and a wire command sent as a frame's whole payload is how the board takes one, so each line
    becomes F0 00 03 45 <line> F7. The board is reset first (`amy.reset()`, the way its own
    loader starts), because the dump is the whole state and replaying it over another one would
    layer the two.

    Returns nothing when the capture holds no dump frames at all, so a patch captured some other
    way goes back as it came. */
inline std::optional<std::vector<Message>> amyboardLoadMessages (const std::vector<Message>& captured)
{
    const auto isSpss = [] (const Message& m)
    {
        return m.size() >= 6 && m[0] == 0xF0 && m[1] == 0x00 && m[2] == 0x03 && m[3] == 0x45 && m.back() == 0xF7;
    };

    std::string text;
    bool sawDump = false;
    for (const auto& message : captured)
    {
        if (! isSpss (message))
            continue;
        const auto tag = message[4];
        if (tag != 0x30 && tag != 0x43 && tag != 0x45)
            continue;
        // Base64 is ASCII, so reading it as UTF-8 is exact.
        const std::string base64 ((const char*) message.data() + 5, message.size() - 6);
        const auto chunk = cb::fromBase64 (base64);
        if (! chunk)
            continue;
        if (tag == 0x30)
            text.clear();
        text += *chunk;
        sawDump = true;
    }
    if (! sawDump)
        return std::nullopt;

    std::vector<Message> out;
    const auto frame = [] (const std::string& payload)
    {
        Message m { 0xF0, 0x00, 0x03, 0x45 };
        for (const unsigned char c : payload)
            if (c > 0 && c < 0x80)
                m.push_back ((std::uint8_t) c);
        m.push_back (0xF7);
        return m;
    };
    out.push_back (frame ("zPimport amy; amy.reset()Z"));
    for (auto line : txt::lines (text))
    {
        line = txt::trim (line);
        if (line.empty())
            continue;
        // A wire command ends with Z; the board waits for it.
        if (! txt::endsWith (line, 'Z'))
            line += "Z";
        out.push_back (frame (line));
    }
    return out;
}

/** `captured` made into what loads it, for `loadFormat`; nothing when it goes back as it came. */
inline std::optional<std::vector<Message>> toLoadMessages (const std::string& loadFormat,
                                                           const std::vector<Message>& captured)
{
    if (loadFormat == "amyboard")
        return amyboardLoadMessages (captured);
    return std::nullopt;
}

/** The presets, for the UI's picker. */
inline cv::Value presetsVar()
{
    cv::Array out;
    for (const auto& preset : presets())
        out.emplace_back (cv::Object {
            { "id", preset.id },
            { "name", preset.name },
            { "note", preset.note },
            { "recognised", ! preset.portHints.empty() },
            { "asksForPatch", ! preset.dumpRequest.empty() },
        });
    return cv::Value (std::move (out));
}

} // namespace conspire::handshake
