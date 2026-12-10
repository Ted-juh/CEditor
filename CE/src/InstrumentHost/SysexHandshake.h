#pragma once

#include <juce_core/juce_core.h>
#include <optional>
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
// Like the patch itself, none of this is understood: a match is a match. Which synth needs which
// handshake is the one thing that has to be known, so a few are named (`presets()`), one of them
// recognised by its port name, and anything else can be written by hand.
//
// juce_core only, so a plain test executable can prove it.

namespace ceditor::host::handshake
{

/** One compiled pattern. Each element is a (mask, value) byte, or a star. */
class Pattern
{
public:
    /** Parses `text`; on failure returns nullopt and names the token in `error`. */
    static std::optional<Pattern> parse (const juce::String& text, juce::String& error)
    {
        Pattern pattern;
        pattern.source = text.trim();
        const auto tokens = juce::StringArray::fromTokens (pattern.source, " ,\t", {});
        for (auto token : tokens)
        {
            token = token.trim().toUpperCase();
            if (token.isEmpty())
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
                const auto c = token[i];
                const auto shift = i == 0 ? 4 : 0;
                if (c == '?')
                    continue;
                const auto digit = juce::CharacterFunctions::getHexDigitValue (c);
                if (digit < 0)
                {
                    error = "\"" + token + "\" is not a byte: write two hex digits, ?? or *.";
                    return std::nullopt;
                }
                element.mask  = (juce::uint8) (element.mask  | (0x0f << shift));
                element.value = (juce::uint8) (element.value | (digit << shift));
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

    bool matches (const juce::uint8* data, size_t size) const noexcept
    {
        return matchFrom (0, data, size);
    }

    const juce::String& text() const noexcept { return source; }

private:
    struct Element
    {
        juce::uint8 mask = 0, value = 0;
        bool star = false;
    };

    bool matchFrom (size_t index, const juce::uint8* data, size_t size) const noexcept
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

    juce::String source;
    std::vector<Element> elements;
};

/** What a hardware part asks for. Stored with the part; `mode` decides where the rules come
    from: "auto" (a preset recognised by the port's name, else none), "none", a preset's id,
    or "custom" (the fields below). */
struct Setting
{
    juce::String mode { "auto" };
    juce::StringArray ack, refuse, wait;
    int timeoutMs = 1000;
    juce::String onTimeout { "continue" };   // "continue" | "stop"
    juce::String onRefuse  { "stop" };       // "stop" | "continue"
    int retries = 0;

    bool isAuto() const noexcept { return mode.isEmpty() || mode == "auto"; }

    juce::var toVar() const
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty ("mode", isAuto() ? juce::String ("auto") : mode);
        if (mode == "custom")
        {
            const auto list = [] (const juce::StringArray& items)
            {
                juce::Array<juce::var> out;
                for (const auto& item : items)
                    out.add (item);
                return juce::var (out);
            };
            obj->setProperty ("ack", list (ack));
            obj->setProperty ("refuse", list (refuse));
            obj->setProperty ("wait", list (wait));
            obj->setProperty ("timeoutMs", timeoutMs);
            obj->setProperty ("onTimeout", onTimeout);
            obj->setProperty ("onRefuse", onRefuse);
            obj->setProperty ("retries", retries);
        }
        return juce::var (obj);
    }

    /** Reads what toVar wrote. Anything absent or unknown reads as its default, so a session
        from before handshakes existed is "auto". */
    static Setting fromVar (const juce::var& v)
    {
        Setting setting;
        if (! v.isObject())
            return setting;
        const auto mode = v.getProperty ("mode", {}).toString().trim();
        setting.mode = mode.isEmpty() ? juce::String ("auto") : mode;
        const auto list = [] (const juce::var& items)
        {
            juce::StringArray out;
            if (const auto* array = items.getArray())
                for (const auto& item : *array)
                    if (item.toString().trim().isNotEmpty())
                        out.add (item.toString().trim());
            return out;
        };
        setting.ack = list (v.getProperty ("ack", {}));
        setting.refuse = list (v.getProperty ("refuse", {}));
        setting.wait = list (v.getProperty ("wait", {}));
        setting.timeoutMs = juce::jlimit (10, 60000, (int) v.getProperty ("timeoutMs", 1000));
        setting.onTimeout = v.getProperty ("onTimeout", {}).toString() == "stop" ? "stop" : "continue";
        setting.onRefuse = v.getProperty ("onRefuse", {}).toString() == "continue" ? "continue" : "stop";
        setting.retries = juce::jlimit (0, 10, (int) v.getProperty ("retries", 0));
        return setting;
    }
};

/** A named handshake. `portHints` are lower-case pieces of a MIDI port's name that are enough
    to recognise the synth; only a preset that has them is ever chosen without being asked for. */
struct Preset
{
    juce::String id, name, note;
    juce::StringArray portHints;
    juce::StringArray ack, refuse, wait;
    int timeoutMs = 1000;
    juce::String onTimeout { "continue" };
    juce::String onRefuse { "stop" };
    int retries = 0;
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
        amy.note = "Waits for AK after every frame; a sketch error (X) is reported.";
        amy.portHints = { "amyboard" };
        amy.ack = { "F0 00 03 45 41 4B F7" };
        amy.refuse = { "F0 00 03 45 58 * F7" };
        amy.timeoutMs = 5000;
        amy.onRefuse = "continue";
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

inline const Preset* findPreset (const juce::String& id)
{
    for (const auto& preset : presets())
        if (preset.id == id)
            return &preset;
    return nullptr;
}

/** The preset a port's name gives away, if any. */
inline const Preset* recognise (const juce::String& portName)
{
    const auto name = portName.toLowerCase();
    if (name.isEmpty())
        return nullptr;
    for (const auto& preset : presets())
        for (const auto& hint : preset.portHints)
            if (name.contains (hint))
                return &preset;
    return nullptr;
}

/** The rules a send follows, compiled. Inactive is "send blind, one message per tick", which
    is what every hardware part did before handshakes existed. */
struct Rules
{
    bool active = false;
    juce::String id;        // preset id, "custom", or empty
    juce::String name;      // what the UI calls it
    juce::String source;    // "auto" | "chosen" | "custom" | "none"
    std::vector<Pattern> ack, refuse, wait;
    int timeoutMs = 1000;
    bool stopOnTimeout = false;
    bool stopOnRefuse = true;
    int retries = 0;

    static bool anyMatch (const std::vector<Pattern>& patterns, const juce::uint8* data, size_t size)
    {
        for (const auto& pattern : patterns)
            if (pattern.matches (data, size))
                return true;
        return false;
    }

    bool isAck (const juce::uint8* d, size_t n) const     { return anyMatch (ack, d, n); }
    bool isRefusal (const juce::uint8* d, size_t n) const { return anyMatch (refuse, d, n); }
    bool isWait (const juce::uint8* d, size_t n) const    { return anyMatch (wait, d, n); }
    /** A reply of any of the three kinds: what a capture leaves out of the patch. */
    bool isReply (const juce::uint8* d, size_t n) const   { return isAck (d, n) || isRefusal (d, n) || isWait (d, n); }

    juce::var toVar() const
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty ("active", active);
        obj->setProperty ("id", id);
        obj->setProperty ("name", name);
        obj->setProperty ("source", source);
        return juce::var (obj);
    }
};

/** Compiles a list of pattern texts; the first one that does not parse is named in `error`. */
inline bool compile (const juce::StringArray& texts, std::vector<Pattern>& out, juce::String& error)
{
    out.clear();
    for (const auto& text : texts)
    {
        juce::String why;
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
inline Rules resolve (const Setting& setting, const juce::String& portName)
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
        juce::String error;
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

    juce::String error;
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
    return rules;
}

/** The presets, for the UI's picker. */
inline juce::var presetsVar()
{
    juce::Array<juce::var> out;
    for (const auto& preset : presets())
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty ("id", preset.id);
        obj->setProperty ("name", preset.name);
        obj->setProperty ("note", preset.note);
        obj->setProperty ("recognised", ! preset.portHints.isEmpty());
        out.add (juce::var (obj));
    }
    return juce::var (out);
}

} // namespace ceditor::host::handshake
