#pragma once

#include <cstdint>
#include <string>
#include <functional>
#include <vector>

// SurfaceProfile — how a controller family joins Hostage.
//
// The baseline's rule for new hardware is a process, not a feature: capture the protocol, add
// a transport only if the device needs one, define a profile and a page renderer, run
// conformance, then map the EXISTING neutral pages, focus and library/Performance commands.
// The sentence that matters is the last one — "No new controller gets a private parameter or
// preset system." This file is that rule made structural: a profile describes what a surface
// can do and how to render a page onto it, and everything it drives is the Stage 2 parameter
// model, the Stage 3 pages and the Stage 6 performance surface that already exist.
//
// So adding the Advance or the VX49 is: fill one of these in, register it, pass conformance.
// It is deliberately NOT possible to register a profile that carries its own parameter store —
// there is nowhere to put one.
//
// The standard library only: a profile is data plus two render callbacks, so the registry is testable
// without a device attached, which is the only way any of this can be verified off Windows.

namespace conspire::ctrl49
{

/** What a surface can physically do. A page compiler consults this instead of assuming: a
    controller with no display still gets pages, it just cannot show their names. */
struct SurfaceCapabilities
{
    int encoders = 0;         // relative encoders (the neutral page's slots map onto these)
    int faders = 0;
    int pads = 0;
    int padBanks = 1;
    bool hasDisplay = false;
    int displayColumns = 0;   // characters per label, 0 when there is no display
    bool hasTransportButtons = false;
    bool relativeEncoders = true;   // absolute-only surfaces need value feedback to avoid jumps
};

/** One physical control, where it sits on the box and whether the runtime can address it.

    Positions are normalised 0..1 against the unit's own bounding box, so the drawing scales to
    whatever space it is given and no pixel size is ever baked in.

    `index` is the load-bearing field. A surface has controls CONspire cannot map — faders that
    speak a protocol we do not, buttons the firmware keeps for itself — and drawing them is
    still right, because the picture is of the instrument in front of you, not of the subset we
    happen to drive. -1 means exactly that: drawn, labelled, and honestly inert. Anything else
    is what the runtime calls this control (encoders 0..7 as Ctrl49Reducer reports them, pads
    1..8 as buildPadRgb addresses them), which is what makes clicking the picture reach the
    right knob rather than the one that looks right. */
struct SurfaceControl
{
    std::string controlId;   // stable within the profile: "encoder-1", "pad-3", "fader-master"
    std::string kind;        // "encoder" | "pad" | "fader" | "button" | "wheel" | "keys" | "display"
    std::string label;
    float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;   // 0..1 of the unit's bounding box
    int index = -1;           // what the runtime calls it; -1 = drawn but not addressable
};

/** Where everything is. Optional: a profile without one still works, and the UI falls back to
    a generic drawing built from the capability counts — a row of N encoders, a grid of N pads.
    That fallback is the point. A picture hardcoded to one controller in the UI would undo the
    reason this registry exists, so the layout is DATA a profile supplies, or nothing. */
struct SurfaceLayout
{
    float aspect = 0.0f;      // width / height of the unit, so proportions survive any size
    std::vector<SurfaceControl> controls;

    bool isEmpty() const      { return controls.empty(); }

    /** Controls of one kind that the runtime can actually address. The capability counts must
        agree with this, never with the raw control count — see the conformance check. */
    int addressableCount (const std::string& kind) const;
};

/** The two payloads a surface needs to show a page, built from views the host already has.
    A profile that cannot display anything leaves both null and still works. */
struct SurfaceRenderers
{
    // The neutral control page (Stage 3): labels and knob positions.
    std::function<std::vector<std::uint8_t> (const std::string& title,
                                             const std::vector<std::string>& labels)> renderLabels;
    // The performance page (Stage 6): transport line, clip names, phases and lit states.
    std::function<std::vector<std::uint8_t> (const std::string& title,
                                             const std::vector<std::string>& labels,
                                             const std::vector<float>& values,
                                             const std::vector<bool>& lit)> renderState;
};

/** A drawing for a controller nobody authored a profile for.

    THE POINT, because it is easy to miss: control was never the thing a profile unlocked. MIDI
    learn binds whatever controller moves, from any device, and always has — so every keyboard
    on earth could already drive CONspire's slots. What an authored profile adds is a picture, a
    page size, and the device's own screen and LEDs. Only the last of those genuinely needs
    per-device work, and most controllers have nothing to talk to anyway.

    So a controller CONspire has never heard of does not need somebody to author it. It needs
    counts — eight knobs, nine faders, sixteen pads — and those the owner can simply say, or
    CONspire can count while they sweep everything they want to use. This builds the rest.

    The result is deliberately schematic and does not pretend to be a photograph of anything.
    It is a map of what you have and what each one currently does, which is the job. Controls
    are indexed 0..n-1 per family, so everything downstream — assignment on the drawing, live
    feedback, page generation — works exactly as it does for an authored profile.

    A curated list of supported devices is the cage the product this succeeds was locked in.
    This is the way out of it. */
SurfaceLayout buildGenericLayout (const SurfaceCapabilities& capabilities);

struct SurfaceProfile
{
    std::string profileId;      // stable identity, e.g. "akai-ctrl49"
    std::string displayName;
    std::string vendor;
    SurfaceCapabilities capabilities;
    SurfaceLayout layout;        // optional; empty means "draw it generically from the counts"
    SurfaceRenderers renderers;
    /** How to recognise the controller when it is plugged in: pieces of its MIDI port names,
        matched without regard to case ("CTRL49" matches "CTRL49 USB" and "2- CTRL49 USB").
        Empty means the profile is only ever chosen by hand. */
    std::vector<std::string> portNameHints;
    /** Conformance: the checks this profile must pass before support is CLAIMED (§18.9.5's
        step 4, and §18.9.10's refusal to promise controllers on paper). Returns the failures;
        empty means conformant. */
    std::function<std::vector<std::string>()> conformance;
};

/** The registry. A process-wide list, populated at startup; lookups are by profileId so a
    saved Performance can name the surface it was authored on without embedding its bytes. */
class SurfaceProfileRegistry
{
public:
    static SurfaceProfileRegistry& instance();

    void registerProfile (SurfaceProfile profile);
    const SurfaceProfile* find (const std::string& profileId) const;
    /** The first profile whose portNameHints match one of these MIDI port names, or null. */
    const SurfaceProfile* findForPorts (const std::vector<std::string>& portNames) const;
    std::vector<std::string> profileIds() const;
    int size() const { return (int) profiles.size(); }

    /** Runs every registered profile's conformance and reports what failed, profile by
        profile. A profile with no conformance function is reported as unverified rather than
        as passing — "it compiles" is not support (§18.9.7's phrasing, applied to hardware). */
    std::vector<std::string> runConformance() const;

    /** Structural checks on a profile's layout, if it has one: ids unique, every control
        inside the unit box, no two controls of a kind claiming the same runtime index, and the
        capability counts agreeing with what the drawing says it can ADDRESS. Public and static
        so a profile can be checked before it is ever registered. */
    static std::vector<std::string> checkLayout (const SurfaceProfile& profile);

private:
    SurfaceProfileRegistry() = default;
    std::vector<SurfaceProfile> profiles;
};

/** Registers the CTRL49 profile. Called once at startup; safe to call twice. */
void registerCtrl49Profile();

} // namespace conspire::ctrl49
