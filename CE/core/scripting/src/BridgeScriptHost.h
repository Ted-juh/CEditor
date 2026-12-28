#pragma once
//
// BridgeScriptHost — the concrete ScriptHostApi the app installs. It forwards each API call to an
// app-supplied callback, and computes the transmit-by-default (Q2) from the ScriptRuntime's origin
// state. The app wires the callbacks to ValueTreeBridge (values) + DeviceProfileService (MIDI/dumps)
// with the real schemas — keeping the schema knowledge in the app, not guessed here.
//
// Wiring order (see Scripting/README.md):
//   BridgeScriptHost host { callbacks };
//   ScriptRuntime runtime { host };
//   host.attachRuntime (&runtime);   // so setValue can read the transmit default
//
// THREADING: all calls happen on the message thread, inside a dispatch.

#include "ScriptRuntime.h"
#include "ScriptColours.h"
#include <cmath>
#include <map>
#include <set>

namespace conspire::scripting
{

// Hex text is read a token at a time, and a token is one byte: one or two hex digits, with or
// without 0x. A longer token was read as ONE number and the low byte kept, so "F0411000" went out
// as F0 00 F7 (the WebView runtime clamped it and sent F0 FF F7), and neither said anything. These
// find the token that is not one byte and say so, in the same words as scriptBytes in the WebView
// runtime (panelRuntime.js). Splits on the same separators in every runtime: space, tab, the line
// breaks, form feed, vertical tab and the comma (Lua's %s, and not JavaScript's \s, which would also
// take a no-break space).
inline StringList hexTextTokens (const std::string& text)
{
    auto tokens = txt::tokens (text, " ,\t\r\n\f\v");
    txt::removeEmptyStrings (tokens);
    return tokens;
}

/** One hex byte's value, or -1 when the text is not one byte. */
inline int hexTextByte (const std::string& token)
{
    const auto digits = txt::startsWithIgnoreCase (token, "0x") ? txt::substring (token, 2) : token;
    if (digits.empty() || digits.length() > 2 || ! txt::containsOnly (digits, "0123456789abcdefABCDEF")) return -1;
    return txt::hexValue32 (digits);
}

/** The first token of `bytes`' hex text that is not one byte, or empty when it is all bytes (or not
 *  text at all: a list of numbers is never refused here). */
inline std::string firstTokenNotOneByte (const cv::Value& bytes)
{
    if (! bytes.isString()) return {};
    for (const auto& token : hexTextTokens (textOf (bytes)))
        if (hexTextByte (token) < 0) return token;
    return {};
}

/** How a refusal shows a value a script passed, in the same words as the WebView runtime's
 *  shownValue and the preludes' __shownValue, whichever engine it came from: "nothing", NaN and
 *  Infinity as JavaScript writes them, a whole number without ".0", text in quotes, "a list". */
inline std::string shownScriptValue (const cv::Value& v)
{
    if (v.isNull() || v.isNull()) return "nothing";
    if (v.isBool()) return boolOf (v) ? "true" : "false";
    if (v.isInt() || v.isInt()) return txt::of (int64Of (v));
    if (v.isDouble())
    {
        const double d = v.asDouble();
        if (std::isnan (d)) return "NaN";
        if (std::isinf (d)) return d > 0 ? "Infinity" : "-Infinity";
        if (d == std::floor (d) && std::abs (d) < 9007199254740992.0) return txt::of (int64Of (d));
        return txt::of (d);
    }
    if (v.isString()) return "\"" + textOf (v) + "\"";
    if (false) return "a function";
    return "a list";
}

/** Text that is a decimal number, as the WebView runtime's realNumber reads it ("64", " -1.5 ",
 *  "2e3"), into `out`; false for anything else, hex and "inf" included. */
inline bool decimalTextValue (const std::string& text, double& out)
{
    const auto t = txt::trim (text);
    int i = 0, digits = 0;
    if (t[i] == '+' || t[i] == '-') ++i;
    while (txt::isDigit (t[i])) { ++i; ++digits; }
    if (t[i] == '.') { ++i; while (txt::isDigit (t[i])) { ++i; ++digits; } }
    if (digits == 0) return false;
    if (t[i] == 'e' || t[i] == 'E')
    {
        ++i;
        if (t[i] == '+' || t[i] == '-') ++i;
        if (! txt::isDigit (t[i])) return false;
        while (txt::isDigit (t[i])) ++i;
    }
    if (i != t.length()) return false;
    out = txt::doubleValue (t);
    return std::isfinite (out);
}

/** ce.device.setVariable / setTiming's value, as the editor's runtime reads it (deviceWords.js,
 *  deviceOverrideValue): a number, or text that is one, as the nearest whole number from lo to hi.
 *  `refused` is the sentence for a value that is no number, `said` the one for a number not used as
 *  given; test/deviceOverrides.test.js holds the two runtimes to the same words. */
struct DeviceOverrideValue { bool ok = false; int value = 0; std::string refused, said; };
inline DeviceOverrideValue deviceOverrideValue (const std::string& label, const std::string& name,
                                                const cv::Value& v, int lo, int hi)
{
    DeviceOverrideValue out;
    const auto call = "ce.device." + label + "(\"" + name + "\", " + shownScriptValue (v) + ")";
    double d = 0.0;
    const bool number = (v.isInt() || v.isInt() || v.isDouble()) ? std::isfinite (d = doubleOf (v))
                                                                   : v.isString() && decimalTextValue (textOf (v), d);
    if (! number)
    {
        out.refused = call + ": " + shownScriptValue (v) + " is not a number, so nothing was changed.";
        return out;
    }
    const auto whole = std::floor (d + 0.5);
    out.ok = true;
    out.value = intOf (clampTo (doubleOf (lo), doubleOf (hi), whole));
    if (doubleOf (out.value) != whole)
        out.said = call + ": " + shownScriptValue (v) + " is outside " + txt::of (lo) + " to " + txt::of (hi)
                 + ", so " + txt::of (out.value) + " was used.";
    else if (whole != d)
        out.said = call + ": " + shownScriptValue (v) + " is not a whole number, so " + txt::of (out.value) + " was used.";
    return out;
}

/** A script's value for a control bound to a host parameter, as the parameter takes it, or why it
 *  cannot, in the editor's words (deviceDefinitions.js, numberFor): a number is the parameter's own
 *  value, text that is one is read as one, and true and false are 1 and 0; a choice is also matched
 *  by its name, in any case, as its index; a switch reads "on", "off", "true" or "false" too.
 *  `refused` follows `set("…"): `. The plug-in sent a bound control's text as 0, a choice's name
 *  included (the noticed items, at the owner's word). `kind` and `choices` are PanelParameter's
 *  valueKind and choiceLabels. */
struct ScriptParameterValue { bool ok = false; float value = 0.0f; std::string refused; };
inline ScriptParameterValue scriptParameterValue (const std::string& kind, const StringList& choices,
                                                  const cv::Value& v)
{
    ScriptParameterValue out;
    const auto take = [&out] (double d) { out.ok = true; out.value = static_cast<float> (d); return out; };
    double d = 0.0;
    const bool number = (v.isInt() || v.isInt() || v.isDouble()) ? std::isfinite (d = doubleOf (v))
                                                                   : v.isString() && decimalTextValue (textOf (v), d);
    if (v.isBool()) return take (boolOf (v) ? 1.0 : 0.0);
    if (kind == "bool")
    {
        if (number) return take (d != 0.0 ? 1.0 : 0.0);
        const auto word = v.isString() ? txt::toLowerCase (textOf (v)) : std::string();
        if (word == "on" || word == "true") return take (1.0);
        if (word == "off" || word == "false") return take (0.0);
        out.refused = shownScriptValue (v) + " is not on or off, so nothing was sent. Write true or false, a number "
                      "(0 is off, any other number is on), or \"on\", \"off\", \"true\" or \"false\".";
        return out;
    }
    if (kind == "choice" && v.isString() && ! number)
    {
        auto at = txt::indexOf (choices, textOf (v));
        if (at < 0) at = txt::indexOfIgnoreCase (choices, textOf (v));
        if (at >= 0) return take (at);
        StringList quoted;
        for (const auto& c : choices) quoted.push_back ("\"" + c + "\"");
        const auto list = quoted.empty() ? txt::of ("It has no choices.")
                        : quoted.size() == 1 ? "The only choice is " + quoted[0] + "."
                        : "The choices are " + txt::join (quoted, ", ", 0, quoted.size() - 1) + " and "
                              + quoted[quoted.size() - 1] + ".";
        out.refused = shownScriptValue (v) + " is not one of its choices, so nothing was sent. " + list;
        return out;
    }
    if (! number)
    {
        out.refused = shownScriptValue (v) + " is not a number, so nothing was sent.";
        return out;
    }
    return take (d);
}

/** One item of a script's list of bytes: a whole number from 0 to 255, or text that is one hex
 *  byte. -1 when it is neither. */
inline int scriptListByte (const cv::Value& v)
{
    if (v.isInt() || v.isInt())
    {
        const auto n = int64Of (v);
        return n >= 0 && n <= 255 ? intOf (n) : -1;
    }
    if (v.isDouble())
    {
        const double d = v.asDouble();
        return d >= 0.0 && d <= 255.0 && d == std::floor (d) ? intOf (d) : -1;
    }
    return v.isString() ? hexTextByte (textOf (v)) : -1;
}

/** "sendSysex: "F0411000" is not one byte, so nothing was sent. Put a space between …" */
inline std::string notOneByteMessage (const std::string& verb, const std::string& token, const std::string& outcome)
{
    auto message = verb + ": \"" + token + "\" is not one byte, so " + outcome + ". ";
    if (txt::containsOnly (token, "0123456789abcdefABCDEF") && token.length() % 2 == 0)
    {
        StringList pairs;
        for (int i = 0; i < token.length(); i += 2) pairs.push_back (txt::substring (token, i, i + 2));
        return message + "Put a space between the bytes: \"" + txt::join (pairs, " ") + "\".";
    }
    return message + "Each byte is one or two hex digits, with spaces between the bytes: \"F0 41 10 F7\".";
}

class BridgeScriptHost final : public ScriptHostApi
{
public:
    struct Callbacks
    {
        // Values (path = "control.value" style; form = value|normalizedValue|midiValue).
        std::function<cv::Value (const std::string& path, const std::string& form)> getValue;
        // Why a read that answered nothing found nothing, as the line to write, or empty when the
        // answer is simply nothing (PanelValueModel::whyNoAnswer). Optional: unset, get() of a
        // control that is not there says nothing, which is what it always did.
        std::function<std::string (const std::string& path)> whyNoValue;
        // `form` is the value representation the script asked for: "value" (default) or
        // "normalizedValue". The app maps it, because only the app knows the control's range.
        std::function<void (const std::string& path, const cv::Value& value, bool transmit,
                            const std::string& form)> setValue;
        // What a write stores in the colour properties it reaches, by the editor's rule
        // (ScriptColours.h; PanelValueModel::colourWrites): CSS's short forms written out, and a
        // refusal line for each colour the panel cannot read, in which case nothing is written.
        // `call` begins each line: set("<path as the script wrote it>"). Asked before setValue, for
        // every engine's set(), Lua's self.set and a native handler's set alike. Unset: every value
        // is written as it was given, which is all a host with no panel document can do.
        std::function<colours::Writes (const std::string& call, const std::string& path,
                                       const cv::Value& value, const std::string& form)> colourWrites;
        // Whether a path is a colour property, which ce.anim refuses to move (isColourProperty).
        // Unset: nothing is, as before.
        std::function<bool (const std::string& path)> isColourProperty;
        // Whether a path names a control the panel does not have, which ce.anim refuses to move
        // (namesMissingControl). Unset: none does, as before.
        std::function<bool (const std::string& path)> namesMissingControl;
        // Whether a write to a path has to be a number: a range control's own value, or a
        // .normalizedValue (PanelValueModel::writeNeedsNumber). Unset: none has, as before.
        std::function<bool (const std::string& path, const std::string& form)> writeNeedsNumber;
        // Whether a transmitting write to `path` would reach the synth at all — the path is bound to
        // a device parameter. Only those writes spend the MIDI flood budget. Unset: every
        // transmitting write counts, which is how every set() was counted before this existed.
        std::function<bool (const std::string& path)> transmitsTo;
        // Device / MIDI.
        std::function<void (int ch, int cc, const cv::Value& value)> sendCC;
        std::function<void (int ch, int msb, int lsb, const cv::Value& value)> sendNRPN;
        std::function<void (const cv::Value& bytes)> sendSysex;
        std::function<void (const cv::Value& bytes)> sendMidi;   // raw bytes, no wrapping
        // routeMidi(role, fn) blocks and feedMidi(bytes). Left unset by a host that has neither,
        // in which case the verbs report rather than pretending — see the overrides below.
        std::function<void (const std::string& role)> beginRoute;
        std::function<void()> endRoute;
        std::function<void (const cv::Value& bytes)> feedMidi;
        std::function<void (const std::string& kind)> requestDump;
        std::function<void (const cv::Value& bytes)> applyDump;   // host should run inside an InboundScope
        std::function<void (const std::string& kind)> sendDump;
        std::function<cv::Value (const std::string& kind)> buildDump;
        // Reads against the device profile — what the synth IS and what parameters it has.
        // Unset means "no device host": the members report that rather than returning a quiet
        // nothing, which is the rule requiresDeviceHost has followed since it was introduced.
        std::function<cv::Value (const std::string& kind, const cv::Value& payload)> deviceQuery;
        std::function<cv::Value (const std::string& kind, const cv::Value& payload)> panelQuery;
        std::function<bool (const std::string& parameterId, const cv::Value& value,
                            const std::string& role)> deviceWrite;
        // ce.device.setVariable / setTiming. A write like deviceWrite, not a question like
        // deviceQuery — and it lands on the PROJECT's role mapping rather than the device
        // profile, because a profile is shared and two panels driving two units of the same
        // synth must be able to disagree about a device id without editing it.
        std::function<bool (const std::string& kind, const std::string& name,
                            const cv::Value& value, const std::string& role)> deviceSet;
        // The transport snapshot behind tempo() / isPlaying() / transportInfo(). Unset means
        // nothing is reporting one, and the prelude reports valid=false rather than guessing.
        std::function<cv::Value()> transportState;
        // ce.ui — unset in the shipped plugin, which has no surface to show anything on.
        std::function<void (const std::string& message, const cv::Value& opts)> uiNotify;
        std::function<void (const std::string& message)> uiStatus;
        // Flow / debug. runAction and emitEvent are OPTIONAL: left unset, they fall through to the
        // ScriptRuntime, which resolves them against the loaded script set. That is the right
        // default — cross-script calls need the script set, not app state — so only override them
        // if the app has actions of its own to expose.
        std::function<cv::Value (const std::string& target, const cv::Value& args)> runAction;
        std::function<void (const std::string& name, const cv::Value& data)> emitEvent;
        std::function<void (const std::string& message, const cv::Value& value)> log;
        // Timers.
        std::function<void (const std::string& id, int intervalMs)> startTimer;
        std::function<void (const std::string& id)> stopTimer;
        // Settings that outlive the session (ce.storage). Optional: unset means the panel simply
        // has nowhere to persist, and loadSetting always returns the fallback.
        // `store` is "panel" or "local" — see ScriptHostApi. A host that only has one of them
        // ignores the argument, and settingsAvailable reports which is real.
        std::function<void (const std::string& key, const cv::Value& value, const std::string& store)> saveSetting;
        std::function<cv::Value (const std::string& key, const std::string& store)> loadSetting;
        // The other two thirds of the interface. Without these, ce.storage.settings() and .forget()
        // are dead in the player — and so are all(), clear() and info(), which are listSettings on
        // top of loadSetting.
        std::function<cv::Value (const std::string& store)> listSettings;
        std::function<bool (const std::string& key, const std::string& store)> forgetSetting;
        // Optional: unset means "whatever saveSetting being wired implies", which is right for a
        // host with one store. A host with a panel store but no machine-local one sets this.
        std::function<bool (const std::string& store)> settingsAvailable;
    };

    explicit BridgeScriptHost (Callbacks cb) : callbacks (std::move (cb)) {}

    void attachRuntime (ScriptRuntime* r) { runtime = r; }

    // The script currently running — exposed so callbacks can resolve scope-relative paths if needed.
    const ScriptContext& currentScript() const { return context; }

    /** Split a trailing value accessor off a path. The accessor may be a SUFFIX
        ("cutoff.normalizedValue") or an explicit `form` ARGUMENT — both spellings are documented,
        and an explicit argument wins. `.value` is left on the path: it is the shorthand that
        already resolves to the value, so stripping it would leave nothing to resolve. */
    static std::pair<std::string, std::string> splitAccessor (const std::string& path,
                                                                const std::string& explicitForm)
    {
        const auto form = formWord (explicitForm);
        const bool explicitIsDerived = form == "normalizedValue" || form == "midiValue";
        const auto tail = txt::containsChar (path, '.') ? formWord (txt::fromLastOccurrenceOf (path, ".", false, false)) : std::string();
        if (tail == "normalizedValue" || tail == "midiValue")
            return { txt::upToLastOccurrenceOf (path, ".", false, false), explicitIsDerived ? form : tail };
        return { path, explicitIsDerived ? form : txt::of ("value") };
    }

    /** A form in any case and with spaces around it, as it is spelled, or empty: "NormalizedValue"
        is normalizedValue, as the WebView's formWord reads it. "normalised" is still not a form. */
    static std::string formWord (const std::string& text)
    {
        const auto written = txt::trim (text);
        for (const auto* form : { "value", "normalizedValue", "midiValue" })
            if (txt::equalsIgnoreCase (written, form)) return form;
        return {};
    }

    /** The form `text` is another way of writing (other capitals, the label's leading dot, or
        "normalised"/"normalise"/"normalize" for "normalized"), or empty. Mirrors formMeant in
        panelRuntime.js, regular expression and all: the first normali[sz]e?d? becomes normalized. */
    static std::string formMeant (const std::string& text)
    {
        auto canonical = txt::toLowerCase (txt::trim (text));
        if (txt::startsWith (canonical, '.')) canonical = txt::substring (canonical, 1);
        const int s = txt::indexOf (canonical, "normalis"), z = txt::indexOf (canonical, "normaliz");
        if (const int at = (s < 0 || (z >= 0 && z < s)) ? z : s; at >= 0)
        {
            int end = at + 8;
            if (end < canonical.length() && canonical[end] == 'e') ++end;
            if (end < canonical.length() && canonical[end] == 'd') ++end;
            canonical = txt::substring (canonical, 0, at) + "normalized" + txt::substring (canonical, end);
        }
        for (const char* form : { "value", "normalizedValue", "midiValue" })
            if (canonical == txt::toLowerCase (txt::of (form))) return form;
        return {};
    }

    /** The console's line refusing an explicit `form` that is not one of a value's three, or empty
        when it is one or none was given. A form that was not one used to be dropped here without a
        word, so get("cutoff", "normalisedValue") answered the raw value and set("cutoff", 0.5,
        "normalisedValue") wrote 0.5 into a 0..200 control. The WebView runtime refuses the same
        calls in the same words (formRefusal in panelRuntime.js; scriptGetReports.test.js). */
    static std::string formRefusal (const std::string& call, const std::string& outcome, const std::string& form)
    {
        if (form.empty() || ! formWord (form).empty()) return {};
        const auto meant = formMeant (form);
        return call + ": \"" + form + "\" is not a value form, so " + outcome
             + ". The forms are value, normalizedValue and midiValue." + (! meant.empty() ? " Write " + meant + "." : std::string());
    }

    /** Does this path write a read-only property of the panel document? Mirrors
        PANEL_READONLY_PROPERTIES in panelApi.js — panelApiParity.test.js checks the two agree. */
    static bool isPanelReadOnlyPath (const std::string& path)
    {
        if (! txt::equalsIgnoreCase (txt::upToFirstOccurrenceOf (path, ".", false, false), "panel")) return false;
        const auto property = txt::upToFirstOccurrenceOf (txt::fromFirstOccurrenceOf (path, ".", false, false),
                                                          ".", false, false);
        static const char* readOnly[] = { "id", "panelGuid", "scriptId", "filePath", "controls", "scripts" };
        for (auto* r : readOnly) if (txt::equalsIgnoreCase (property, r)) return true;
        return false;
    }

    // -- ScriptHostApi --
    void enterScript (const ScriptContext& c) override { context = c; }
    void exitScript() override { context = {}; }
    void beginTransmitOverride (bool transmit) override { if (runtime) runtime->pushTransmit (transmit); }
    void endTransmitOverride() override { if (runtime) runtime->popTransmit(); }

    cv::Value getValue (const std::string& path, const std::string& form) override
    {
        if (const auto refusal = formRefusal ("get(\"" + path + "\")", "there is no answer", form); ! refusal.empty())
        {
            logAt ("error", refusal, cv::Value());
            return {};
        }
        const auto addressed = splitAccessor (path, form);
        if (addressed.second == "midiValue")
        {
            reportNeedsDeviceHost ("get(.midiValue)", addressed.first);
            return {};
        }
        return callbacks.getValue ? callbacks.getValue (addressed.first, addressed.second) : cv::Value();
    }

    // set() reports a control it cannot find; get() returned nothing, the same nothing an unset value
    // is. The app says why (PanelValueModel::whyNoAnswer), in the editor's words, of the path with
    // its accessor taken off, as getValue hands it over. .midiValue has its own message already.
    std::string whyNoValue (const std::string& path, const std::string& form) override
    {
        // A form that is not one has been refused by getValue, in words of its own.
        if (! formRefusal ({}, {}, form).empty()) return {};
        const auto addressed = splitAccessor (path, form);
        if (addressed.second == "midiValue" || ! callbacks.whyNoValue) return {};
        return callbacks.whyNoValue (addressed.first);
    }

    // The third argument is set()'s options table, or, as text, the value form, as the WebView
    // runtime reads it: set("cutoff", 0.5, "normalizedValue") is the form-argument spelling of
    // set("cutoff.normalizedValue", 0.5). Text was dropped here, so that spelling wrote 0.5 as it was.
    void setValue (const std::string& path, const cv::Value& value, const cv::Value& options) override
    {
        // A value left out is refused, where it was written as nothing: set("Cutoff.value") cleared
        // the knob's value. The editor's set() says the same (scriptSet in panelRuntime.js). A colour
        // property says it in its own words, with the forms a colour takes (colourWrites, below).
        if ((value.isNull() || value.isNull())
            && ! (callbacks.isColourProperty
                  && callbacks.isColourProperty (splitAccessor (path, options.isString() ? textOf (options) : std::string()).first)))
        {
            logAt ("error", "set(\"" + path + "\"): no value was given, so nothing was set.", cv::Value());
            return;
        }
        const auto form = options.isString() ? textOf (options) : std::string();
        if (const auto refusal = formRefusal ("set(\"" + path + "\")", "nothing was set", form); ! refusal.empty())
        {
            logAt ("error", refusal, cv::Value());
            return;
        }
        const auto addressed = splitAccessor (path, form);
        if (addressed.second == "midiValue")
        {
            reportNeedsDeviceHost ("set(.midiValue)", addressed.first);
            return;
        }
        // `panel` is a reserved first segment addressing the document; a few of its properties are
        // its identity or its structure and writing them would detach the document from itself.
        // The refusal is REPORTED here rather than swallowed by the value model, because the web
        // runtime explains it and a script must get the same answer from both.
        if (isPanelReadOnlyPath (addressed.first))
        {
            const auto property = txt::fromFirstOccurrenceOf (addressed.first, ".", false, false);
            if (callbacks.log)
                callbacks.log ("set(\"panel." + property + "\", …) is read-only — it is the panel's identity or its "
                               "structure, and writing it would detach the document from itself.", cv::Value());
            return;
        }

        // A colour the panel cannot read used to be stored as written: "red", "#000", a number, a
        // name ce.anim had swept into a number. Read as the editor's set() reads it, after any
        // intercept() filter has answered (the engines run those first) and before anything is
        // written or sent: the short forms are written out, and what has no one reading is refused,
        // a line for each colour, in the editor's sentence, with nothing written.
        cv::Value toWrite = value;
        if (callbacks.colourWrites)
        {
            const auto read = callbacks.colourWrites ("set(\"" + path + "\")", addressed.first, value, addressed.second);
            if (read.refused)
            {
                for (const auto& line : read.lines) logAt ("error", line, cv::Value());
                return;
            }
            toWrite = read.value;
        }

        // A range control's value and a .normalizedValue are numbers: text that is one is read as
        // one, and anything else is refused, where "x" was written as given. One bound to a device
        // parameter is the binding's to read. The editor's set() says the same (setNumber in
        // panelRuntime.js).
        if (callbacks.writeNeedsNumber && callbacks.writeNeedsNumber (addressed.first, addressed.second))
        {
            double d = 0.0;
            const bool number = (toWrite.isInt() || toWrite.isInt() || toWrite.isDouble())
                                    ? std::isfinite (d = doubleOf (toWrite))
                                    : toWrite.isString() && decimalTextValue (textOf (toWrite), d);
            if (! number)
            {
                logAt ("error", "set(\"" + path + "\"): " + shownScriptValue (toWrite) + " is not a number, so nothing was set.",
                       cv::Value());
                return;
            }
            // Stored as a whole number where it is one, as a script's own 100 is, so a Lua get() reads
            // 100 back and not 100.0.
            if (toWrite.isString())
                toWrite = (d == std::floor (d) && std::abs (d) < 9007199254740992.0) ? cv::Value (int64Of (d))
                                                                                     : cv::Value (d);
        }

        bool transmit = runtime ? runtime->defaultTransmit() : true;
        if (auto* o = objectOf (options))
            if (hasProp (o, "transmit")) transmit = boolOf (prop (o, "transmit"));
        // Under a MIDI flood the value still applies locally — only the synth send is dropped. A write
        // that could never send (a label's text, a colour, a tooltip) spends nothing: the GAIA's
        // preset list paints ~1,500 of those on load, which counted as 1,500 MIDI sends, tripped the
        // guard, and silently dropped the MIDI of any BOUND control set in the rest of that second.
        const bool wouldSend = ! callbacks.transmitsTo || callbacks.transmitsTo (addressed.first);
        if (transmit && wouldSend && ! midiSendAllowed())
            transmit = false;
        if (callbacks.setValue) callbacks.setValue (addressed.first, toWrite, transmit, addressed.second);
    }

    // The Lua, JavaScript and Python preludes check a CC's numbers before they get here (__midiArg);
    // a native handler's sendCC does not pass through a prelude, so the same check is made here, in
    // the same words: an address outside its range, or a value that is not a number, is refused,
    // and a value is rounded half up and clamped. A script's call arrives already checked.
    void sendCC (int ch, int cc, const cv::Value& v) override
    {
        cv::Value value;
        if (! midiAddress ("sendCC", ch, 1, 16, "a channel", "A channel is a whole number from 1 to 16.")
            || ! midiAddress ("sendCC", cc, 0, 127, "a controller number", "A controller number is a whole number from 0 to 127.")
            || ! midiValue ("sendCC", v, 127, "A value is a number from 0 to 127.", value))
            return;
        if (callbacks.sendCC && midiSendAllowed()) callbacks.sendCC (ch, cc, value);
    }
    void sendNRPN (int ch, int msb, int lsb, const cv::Value& v) override
    {
        cv::Value value;
        if (! midiAddress ("sendNRPN", ch, 1, 16, "a channel", "A channel is a whole number from 1 to 16.")
            || ! midiAddress ("sendNRPN", msb, 0, 127, "an MSB", "An MSB is a whole number from 0 to 127.")
            || ! midiAddress ("sendNRPN", lsb, 0, 127, "an LSB", "An LSB is a whole number from 0 to 127.")
            || ! midiValue ("sendNRPN", v, 16383, "A value is a number from 0 to 16383.", value))
            return;
        if (callbacks.sendNRPN && midiSendAllowed()) callbacks.sendNRPN (ch, msb, lsb, value);
    }
    void sendSysex (const cv::Value& bytes) override
    {
        auto message = bytes;
        if (! bytesFromScript ("sendSysex", "nothing was sent", message) || ! hasBytes ("sendSysex", message)) return;
        if (callbacks.sendSysex && midiSendAllowed()) callbacks.sendSysex (message);
    }
    void sendMidi (const cv::Value& bytes) override
    {
        auto message = bytes;
        if (! bytesFromScript ("sendMidi", "nothing was sent", message) || ! hasBytes ("sendMidi", message)) return;
        if (callbacks.sendMidi && midiSendAllowed()) callbacks.sendMidi (message);
    }
    // routeMidi / feedMidi. A host that wires neither gets the honest failure rather than the quiet
    // one: the block still RUNS (its sends go to the default device, which is what they did before
    // routing existed), and feedMidi says it could not. Silence here is exactly the defect the
    // window-closed audit kept finding — an API that reads as working and does nothing.
    void beginRouteOverride (const std::string& role) override
    {
        if (callbacks.beginRoute) { callbacks.beginRoute (role); routeWired = true; return; }
        routeWired = false;
        logAt ("warn", "routeMidi(\"" + role + "\"): this host has no MIDI routing, so the block's sends "
                       "go to the default device.", cv::Value());
    }
    void endRouteOverride() override { if (routeWired && callbacks.endRoute) callbacks.endRoute(); }

    void feedMidi (const cv::Value& bytes) override
    {
        auto message = bytes;
        if (! bytesFromScript ("feedMidi", "nothing was fed", message) || ! hasBytes ("feedMidi", message)) return;
        if (callbacks.feedMidi) { callbacks.feedMidi (message); return; }
        logAt ("error", "feedMidi(): this host has no MIDI input to inject into — nothing was fed.", cv::Value());
    }
    // A layout the SCRIPT declared carries its own request bytes, so asking for it is a raw send
    // and needs no profile at all — which is the case defineDump exists for. Checked BEFORE the
    // host callback, so a declaration can also stand in for a profile request the host gets wrong.
    void requestDump (const std::string& kind) override
    {
        if (runtime != nullptr && runtime->hasDeviceDump (defaultDeviceRole, kind))
        {
            const auto bytes = runtime->deviceDumpRequest (defaultDeviceRole, kind);
            if (auto* arr = arrayOf (bytes); arr != nullptr && ! arr->empty())
            {
                sendMidi (bytes);
                return;
            }
            logAt ("error", "requestDump(\"" + kind + "\"): the declared layout has no request bytes, so there "
                            "is nothing to send. Add `request` to defineDump, or wait for the synth to send it "
                            "unasked.", cv::Value());
            return;
        }
        if (unknownDumpKind ("requestDump", kind, true)) return;
        if (callbacks.requestDump) callbacks.requestDump (kind);
    }
    void applyDump (const cv::Value& bytes) override
    {
        auto dump = bytes;
        // A decoded { parameter: value } map is not bytes, and goes to the callback as it is.
        const bool decodedMap = objectOf (dump) != nullptr && ! dump.isArray();
        if (! decodedMap && ! bytesFromScript ("applyDump", "nothing was decoded", dump)) return;
        if (callbacks.applyDump) callbacks.applyDump (dump);
    }
    void sendDump (const std::string& kind) override
    {
        if (runtime == nullptr || ! runtime->hasDeviceDump (defaultDeviceRole, kind))
            if (unknownDumpKind ("sendDump", kind, false)) return;
        if (callbacks.sendDump) callbacks.sendDump (kind);
    }
    // A kind the main synth's profile has no dump by (nor, for requestDump, request) went to the
    // service, which refused it where no script could see. Refused here, in the editor's words
    // (deviceWords.js, dumpKindUnknownWords), while the profile's document is there to say so: the
    // host's "dumps" query is void when there is none.
    bool unknownDumpKind (const std::string& verb, const std::string& kind, bool requests,
                          const std::string& outcome = "nothing was sent")
    {
        if (kind.empty() || ! callbacks.deviceQuery) return false;
        cv::Object q;
        q.set ("role", defaultDeviceRole);
        const cv::Value payload (std::move (q));
        const auto dumpList = callbacks.deviceQuery ("dumps", payload);
        auto* dumps = arrayOf (dumpList);
        if (dumps == nullptr) return false;
        StringList ids;
        for (const auto& id : *dumps) ids.push_back (textOf (id));
        if (txt::contains (ids, kind)) return false;
        if (requests)
        {
            const auto requestList = callbacks.deviceQuery ("requests", payload);
            if (auto* known = arrayOf (requestList))
                for (const auto& id : *known)
                    if (textOf (id) == kind) return false;
        }
        logAt ("error", verb + "(\"" + kind + "\"): the " + defaultDeviceRole + " profile has no dump called \"" + kind
                        + "\", so " + outcome + "." + (ids.empty() ? txt::of (" It defines none.")
                                                                      : " One of: " + txt::join (ids, ", ") + "."),
               cv::Value());
        return true;
    }
    cv::Value buildDump (const std::string& kind) override
    {
        if (runtime == nullptr || ! runtime->hasDeviceDump (defaultDeviceRole, kind))
            if (unknownDumpKind ("buildDump", kind, false, "nothing was built")) return {};
        return callbacks.buildDump ? callbacks.buildDump (kind) : cv::Value();
    }

    /**
     * The reads, with the script's own declarations folded in.
     *
     * The merge lives here rather than in each prelude for the reason the preludes exist at all:
     * three copies of "profile first, declarations last" is three chances for one engine to answer
     * a different question. Declarations come LAST so a declared id overrides a profile one, which
     * is what lets a script correct a single wrong parameter without redeclaring the rest.
     */
    cv::Value deviceQuery (const std::string& kind, const cv::Value& payload) override
    {
        const auto fromHost = callbacks.deviceQuery ? callbacks.deviceQuery (kind, payload) : cv::Value();
        if (runtime == nullptr || (kind != "parameters" && kind != "parameter")) return fromHost;

        auto* p = objectOf (payload);
        auto role = p != nullptr ? textOf (prop (p, "role")) : std::string();
        if (role.empty()) role = defaultDeviceRole;

        if (kind == "parameter")
        {
            const auto id = p != nullptr ? textOf (prop (p, "id")) : std::string();
            const auto declared = runtime->declaredDeviceParameter (role, id);
            return declared.isNull() ? fromHost : declared;
        }

        const auto declared = runtime->declaredDeviceParameters (role);
        auto* declaredArr = arrayOf (declared);
        if (declaredArr == nullptr || declaredArr->empty()) return fromHost;

        cv::Array merged;
        if (auto* hostArr = arrayOf (fromHost))
            for (const auto& item : *hostArr)
            {
                bool overridden = false;
                if (auto* o = objectOf (item))
                    for (const auto& d : *declaredArr)
                        if (auto* dObj = objectOf (d))
                            if (textOf (prop (dObj, "id")) == textOf (prop (o, "id")))
                            { overridden = true; break; }
                if (! overridden) merged.push_back (item);
            }
        appendAll (merged, *declaredArr);
        return cv::Value (merged);
    }

    /** The role rides INSIDE the spec, the way it rides inside deviceQuery's payload — so adding a
        role did not add a fourth argument to an ABI slot every engine has to match. */
    bool deviceDefine (const std::string& what, const std::string& id, const cv::Value& spec) override
    {
        if (runtime == nullptr) return false;
        std::string role = defaultDeviceRole;
        if (auto* o = objectOf (spec))
            if (! textOf (prop (o, "role")).empty()) role = textOf (prop (o, "role"));
        if (what == "parameter") return runtime->defineDeviceParameter (role, id, spec);
        if (what == "dump")      return runtime->defineDeviceDump (role, id, spec);
        return false;
    }

    cv::Value panelQuery (const std::string& kind, const cv::Value& payload) override
    { return callbacks.panelQuery ? callbacks.panelQuery (kind, payload) : cv::Value(); }

    /** A parameter the SCRIPT declared carries its own wire format, so it is compiled here and sent
        as raw bytes. That is the whole reason defineParameter exists: this path needs no profile,
        and so it works on a synth the app has never heard of. */
    bool deviceWrite (const std::string& parameterId, const cv::Value& value,
                      const std::string& role) override
    {
        if (runtime != nullptr)
        {
            const auto& r = role.empty() ? defaultDeviceRole : role;
            const auto bytes = runtime->encodeDeviceParameter (r, parameterId, value);
            if (auto* arr = arrayOf (bytes); arr != nullptr && ! arr->empty())
            {
                sendMidi (bytes);
                return true;
            }
            // A parameter the script declared, whose write the runtime refused (and said why), is
            // finished here. Falling through handed the same id to the device profile, which sent
            // whatever its own parameter of that name means, or nothing.
            if (runtime->hasDeviceParameter (r, parameterId)) return false;
        }
        return callbacks.deviceWrite && callbacks.deviceWrite (parameterId, value, role);
    }
    // Unset means no device host, and the base returns false for exactly that reason: the verb
    // reports that it did nothing rather than returning a quiet success. Same shape as
    // deviceWrite's tail above.
    bool deviceSet (const std::string& kind, const std::string& name,
                    const cv::Value& value, const std::string& role) override
    { return callbacks.deviceSet && callbacks.deviceSet (kind, name, value, role); }
    cv::Value transportState() override
    { return callbacks.transportState ? callbacks.transportState() : cv::Value(); }
    // ce.anim routes to the runtime, never to a callback: the animation list has to live in ONE
    // place or two hosts would each run their own copy of the same sweep.
    bool startAnimation (const std::string& kind, const cv::Value& path,
                         double target, const cv::Value& opts) override
    { return runtime && runtime->startAnimation (kind, path, target, opts); }
    void stopAnimation (const std::string& path) override
    { if (runtime) runtime->stopAnimation (path); }
    bool isColourProperty (const std::string& path) override
    { return callbacks.isColourProperty && callbacks.isColourProperty (path); }
    bool namesMissingControl (const std::string& path) override
    { return callbacks.namesMissingControl && callbacks.namesMissingControl (path); }
    bool animationRunning (const std::string& path) override
    { return runtime && runtime->animationRunning (path); }
    cv::Value animationValue (const std::string& path) override
    { return runtime ? runtime->animationValue (path) : cv::Value(); }
    cv::Value animationList() override
    { return runtime ? runtime->animationList() : cv::Value(); }
    bool animationPause (const std::string& path) override
    { return runtime && runtime->animationPause (path); }
    bool animationResume (const std::string& path) override
    { return runtime && runtime->animationResume (path); }
    bool animationReverse (const std::string& path) override
    { return runtime && runtime->animationReverse (path); }
    bool animationFinish (const std::string& path) override
    { return runtime && runtime->animationFinish (path); }
    // ce.ui is panel-view only; a host with a surface supplies these, the shipped plugin does not.
    void uiNotify (const std::string& message, const cv::Value& opts) override
    { if (callbacks.uiNotify) callbacks.uiNotify (message, opts); }
    void uiStatus (const std::string& message) override
    { if (callbacks.uiStatus) callbacks.uiStatus (message); }
    cv::Value runAction (const std::string& target, const cv::Value& args) override
    {
        if (callbacks.runAction) return callbacks.runAction (target, args);
        return runtime ? runtime->runAction (target, args) : cv::Value();
    }

    void emitEvent (const std::string& name, const cv::Value& data) override
    {
        if (callbacks.emitEvent) { callbacks.emitEvent (name, data); return; }
        // A custom event is just an event: it reaches on(name, …) listeners and any script whose
        // handler is named for it. dispatchEvent carries the loop backstop.
        if (runtime) runtime->dispatchEvent (name, std::string(), data);
    }
    void log (const std::string& message, const cv::Value& value) override { if (callbacks.log) callbacks.log (message, value); }
    void startTimer (const std::string& id, int intervalMs) override { if (callbacks.startTimer) callbacks.startTimer (id, intervalMs); }
    void stopTimer  (const std::string& id) override { if (callbacks.stopTimer) callbacks.stopTimer (id); }
    void saveSetting (const std::string& key, const cv::Value& value,
                      const std::string& store) override
    { if (callbacks.saveSetting) callbacks.saveSetting (key, value, store); }
    cv::Value loadSetting (const std::string& key, const std::string& store) override
    { return callbacks.loadSetting ? callbacks.loadSetting (key, store) : cv::Value(); }
    cv::Value listSettings (const std::string& store) override
    {
        if (callbacks.listSettings) return callbacks.listSettings (store);
        return cv::Value (cv::Array());
    }
    bool forgetSetting (const std::string& key, const std::string& store) override
    { return callbacks.forgetSetting ? callbacks.forgetSetting (key, store) : false; }
    bool settingsAvailable (const std::string& store) override
    {
        if (callbacks.settingsAvailable) return callbacks.settingsAvailable (store);
        return callbacks.saveSetting != nullptr;
    }

private:
    // The role every device verb means when a script does not name one. Matches DEFAULT_DEVICE_ROLE
    // in the web runtime; panelApiParity keeps the spelling honest.
    static constexpr const char* defaultDeviceRole = "mainSynth";

    // Whether the host actually wired routing, so endRouteOverride does not unbalance a host
    // that never began one.
    bool routeWired = false;
    std::set<std::string> edgeWarned;   // the commands that have said a value was past its end

    // Scope (Q7) is NOT enforced here, and that is a decision rather than an omission. The
    // Device/MIDI verbs used to declare device/panel/project scope; enforcing that list denied a
    // COMPONENT script — a per-control script — the ability to send a CC, which is the ordinary
    // thing a panel control does. The list was aspirational, so panelApi.js now declares those
    // verbs 'any' and the only genuinely scoped members left are the panel-component verbs, which
    // need a component to exist. Those are webview-only: the C++ engines define them as stubs that
    // explain themselves, which is the enforcement. scriptValidate flags the misuse at edit time.

    // A script's bytes as the app's callbacks take them. Every engine's sendSysex, sendMidi, feedMidi
    // and applyDump comes through here, so this is the one place the player reads a script's hex
    // text: refused when a token is not one byte (see firstTokenNotOneByte above), in the WebView
    // runtime's words, and otherwise turned into the list of numbers the callback is handed. The
    // app's callbacks never parse text of their own, so they cannot split it differently. Text was
    // the editor's alone until now for every verb but sendSysex: the player's sendMidi took a list
    // and dropped text without a word.
    //
    // A list is read here too, by the same rule as the WebView runtime's scriptBytes: each item a
    // whole number from 0 to 255, or text that is one hex byte. The callbacks clamped what they were
    // handed, so 300 went out as FF, a System Reset in the middle of a SysEx, and "41" was read as
    // decimal. An object is read as its values, the way the editor reads a Lua table, which is also
    // what QuickJS makes of a Uint8Array; it used to be "no bytes given". Nothing given becomes the
    // empty list, for hasBytes to report.
    bool bytesFromScript (const std::string& verb, const std::string& outcome, cv::Value& bytes)
    {
        cv::Array list;
        if (bytes.isNull() || bytes.isNull()) { bytes = cv::Value (list); return true; }
        if (bytes.isString())
        {
            if (const auto token = firstTokenNotOneByte (bytes); ! token.empty())
            {
                logAt ("error", notOneByteMessage (verb, token, outcome), cv::Value());
                return false;
            }
            for (const auto& token : hexTextTokens (textOf (bytes)))
                list.push_back (hexTextByte (token));
            bytes = cv::Value (list);
            return true;
        }
        cv::Array items;
        if (auto* array = arrayOf (bytes)) items = *array;
        else if (auto* object = objectOf (bytes))
            for (const auto& property : *object) items.push_back (property.second);
        else
        {
            logAt ("error", verb + ": " + shownScriptValue (bytes) + " is not a list of bytes, so " + outcome + ".", cv::Value());
            return false;
        }
        for (int i = 0; i < items.size(); ++i)
        {
            const int b = scriptListByte (items[(size_t) (i)]);
            if (b < 0)
            {
                logAt ("error", verb + ": " + shownScriptValue (items[(size_t) (i)]) + " at position " + txt::of (i)
                                    + " is not a byte, so " + outcome
                                    + ". A byte is a whole number from 0 to 255, or one or two hex digits such as \"F7\".",
                       cv::Value());
                return false;
            }
            list.push_back (b);
        }
        bytes = cv::Value (list);
        return true;
    }

    bool midiAddress (const std::string& verb, int v, int lo, int hi, const char* aNoun, const char* hint)
    {
        if (v >= lo && v <= hi) return true;
        logAt ("error", verb + ": " + txt::of (v) + " is not " + aNoun + ", so nothing was sent. " + hint, cv::Value());
        return false;
    }
    bool midiValue (const std::string& verb, const cv::Value& v, int hi, const char* hint, cv::Value& out)
    {
        if (v.isNull() || v.isNull())
        {
            logAt ("error", verb + ": no value given, so nothing was sent.", cv::Value());
            return false;
        }
        double d = 0.0;   // text that is a number ("64") is read as one, as the preludes read it
        const bool number = (v.isInt() || v.isInt() || v.isDouble()) ? std::isfinite (d = doubleOf (v))
                                                                       : v.isString() && decimalTextValue (textOf (v), d);
        if (! number)
        {
            logAt ("error", verb + ": " + shownScriptValue (v) + " is not a value, so nothing was sent. " + hint, cv::Value());
            return false;
        }
        const int n = intOf (std::floor (d + 0.5));
        out = clampTo (0, hi, n);
        // Past the end is sent as the nearest end, and said once per command, in the preludes' words.
        if (n != intOf (out) && edgeWarned.insert (verb).second)
            logAt ("warn", verb + ": the value " + shownScriptValue (v) + " is outside 0 to " + txt::of (hi) + ", so "
                               + txt::of (intOf (out)) + " was sent. This is said only the first time.", cv::Value());
        return true;
    }

    // Whether there is anything to send. The editor's sendMidi, sendSysex and feedMidi say "no bytes
    // given" for empty text, an empty list or nothing at all; the player handed its callback the
    // empty list, which sent nothing without a word. Same words now, and an empty call no longer
    // spends the flood budget either.
    bool hasBytes (const std::string& verb, const cv::Value& bytes)
    {
        if (auto* list = arrayOf (bytes); list != nullptr && ! list->empty()) return true;
        logAt ("error", verb + ": no bytes given", cv::Value());
        return false;
    }

    // `.midiValue` is what the DPD codec would put on the wire, and the codec is the device host's,
    // not the panel's. Say so once and clearly rather than returning a quiet nothing and leaving the
    // author to work out which of several things went wrong.
    void reportNeedsDeviceHost (const std::string& member, const std::string& path)
    {
        if (callbacks.log)
            callbacks.log (member + " on '" + path + "' needs the device host — the MIDI encoding belongs to the "
                           "device profile, not the panel. Use .value or .normalizedValue.", cv::Value());
    }

    // Anti-flood backstop (scripting-redesign §7 keep-list): scripts may not push
    // more than this many MIDI messages (CC/NRPN/sysex + transmitting setValues)
    // per rolling second. Excess sends are dropped — local value writes still
    // apply — and one notice per burst goes to the log so the author finds out.
    // Generous by design: a dump→panel pass sends a few hundred messages; only a
    // runaway send loop hits this.
    static constexpr int maxMidiSendsPerSecond = 1000;

    bool midiSendAllowed()
    {
        const double now = monotonicMs();
        if (now - floodWindowStartMs >= 1000.0)
        {
            floodWindowStartMs = now;
            floodSendsInWindow = 0;
            floodNoticeSent = false;
        }
        if (++floodSendsInWindow <= maxMidiSendsPerSecond)
            return true;
        if (! floodNoticeSent)
        {
            floodNoticeSent = true;
            if (callbacks.log)
                callbacks.log ("[guard] MIDI flood from script '" + (! context.id.empty() ? context.id : txt::of ("<unknown>"))
                               + "': over " + txt::of (maxMidiSendsPerSecond)
                               + " sends/second — dropping further sends this second", cv::Value());
        }
        return false;
    }

    Callbacks callbacks;
    ScriptRuntime* runtime = nullptr;
    ScriptContext context;

    double floodWindowStartMs = 0.0;
    int    floodSendsInWindow = 0;
    bool   floodNoticeSent = false;
};

} // namespace conspire::scripting
