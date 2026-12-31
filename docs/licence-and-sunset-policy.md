# Licence, updates and the sunset promise

This is the policy the software actually implements. Every promise below is matched by code and
by a test, and where a test enforces a promise this document says which one — a policy nobody
can check is a intention, not a commitment.

If this document and the code ever disagree, the code is right and the document is a bug.

---

## What you buy

A **perpetual licence**. You own the version you bought and every version covered by your update
entitlement, and you keep them.

| Edition | Price | What it is |
|---|---:|---|
| Free | — | The whole keyboard: hardware detection, control testing, the display, control pages, mappings, MIDI routing, preset browsing and diagnostics. One plug-in loaded at a time. |
| HoSTage Pro | €29.99 | Everything above with no limit on how many plug-ins you load, plus the pattern engine and clips, scenes and setlists, return buses and extra outputs, and script actions. |
| CONspire Pro | €39.99 | The editor with no splash on exports, and the right to sell them (the export terms). |

There are two editions, in CONspire and in HoSTage alike: Core and Founder were dropped on
2026-12-29. A Founder code reads as Pro. The prices are Michael's (2026-12-29): €29.99 for
HoSTage Pro and €39.99 for CONspire Pro, each bought once, sold through Payhip
([selling.md](selling.md)).

**Basic hardware integration is never a paid feature.** The display, the control pages, the
mappings, the splits and layers, VST3 hosting, preset browsing and saving and recalling your
setups work on every edition including the free one. You should not have to pay to use the
defining controls of your own keyboard.

That is not a slogan. The list lives in the code as `neverGated()` in
`CE/src/Licensing/Entitlements.h`, it is shown in the product's Licence panel, and
`LicensingTests` walks it against every edition. If somebody ever moves one of those behind a
paid tier, the build fails.

---

## Activation

**Offline.** Your licence is a signed file. The product verifies the signature itself, against a
key built into it. It does not contact anything, at first launch or ever, and there is no code in
the licensing sources that could.

**Your licence covers three machines** (the number is written into your licence, so a different
arrangement is a different number rather than a special case). Installing it on a machine records
that machine; releasing it frees the record and hands you a receipt with the machine, the date and
your order number on it.

**What that count really is, plainly.** Each install records the machines *it* has seen. Two
separate installs on two different machines cannot see each other's records, because that would
need a server and there is no server. So the number is an honest statement of what you bought and
a way to keep track, not a lock somebody is enforcing from a distance. We would rather tell you
that than claim an enforcement that does not exist.

**Your machine's identity never leaves your machine.** The activation record holds a hash, not
your hardware addresses, and the support bundle carries only its first eight characters.

---

## Updates

Your purchase includes updates published up to the date on your licence. All 1.x releases are
included with the initial purchase; a future major version may be an optional paid upgrade.

A version released after that date is not part of the purchase: with your licence it runs as
the free edition, and says so. Every version released up to the date stays fully licensed, on
any day, for good. What counts is the day a version was released, which is built into it; the
clock on your computer plays no part, so nothing changes on the day the date passes.

**When your update entitlement runs out, nothing happens to your installation.**

- It keeps running.
- It keeps every feature of the edition you bought.
- Your projects, presets and mappings keep opening.
- There is nothing to renew in order to go on using what you have.

The product tells you: a licence past its update date reads "Licensed — updates lapsed", and the
panel says *this version keeps working for good* in as many words.

In the code, `LicenceStatus::runnable()` is a compile-time constant rather than a computation.
That is deliberate: the way to guarantee something never happens is to leave nowhere in the
program where it could. A test installs a licence whose updates lapsed years ago and then uses
the Pro features to prove none of them went with it.

A release build is given its day with `-DCONSPIRE_RELEASE_DATE=YYYY-MM-DD`, which the packaging
scripts set to the day they run; a build without one is included in every licence. Tests:
"a build released after the update date is free with this code, and still runs" and "a build
released before the update date stays pro long after it" (`CE/core/licensing/tests`).

Every ambiguity resolves in your favour. An entitlement date the software cannot read counts as
no limit. A release date it cannot read counts as included. An edition name from a newer version
than yours reads as the free edition rather than as a lockout.

---

## What this software will never do

These are commitments, and each one is an absence in the code rather than a promise on top of it.

- **No subscription.** There is nothing to keep paying.
- **No online check at launch, or at any other time.** The licensing code contains no network
  calls and links nothing that could make one.
- **No single-computer lock.**
- **No features removed when an entitlement lapses.**
- **No cloud-only storage.** Your presets, racks and sessions are files on your disk in a
  documented JSON format.
- **No licence server.** There is nothing that can go down, and nothing whose shutdown you need
  to worry about.

---

## The sunset promise

Software outlives companies. The failure this audience has already lived through is a product
that stopped being available and took a keyboard's workflow with it.

**If this software is ever discontinued, a sunset key will be published.**

The sunset key is a licence file, signed with the same key as every other, with one difference:
it is issued for every product rather than one, and it licenses every edition on every machine,
permanently. Install it and the software is fully licensed, for good, with no seat count and
nothing that can expire.

Publishing it needs no server, no website that must stay up and nothing running anywhere. It is a
few kilobytes of text. Once it is published it cannot be withdrawn, because verifying it is
something your own copy does offline.

The mechanism exists **now**, not as a plan for later:

- `LicenceDocument::sunset` and the `"*"` product id, in `CE/src/Licensing/Licence.h`.
- The verification path in `verifyLicenceFile`, which recognises it before any product check.
- `HoSTageLicenceTool sunset`, which is how it gets signed.
- Tests in `CE/tests/LicensingTests.cpp` covering that it unlocks every product, that it reports
  no seat limit, that it cannot expire — and that an *unsigned* claim of sunset is worth nothing,
  so the promise cannot be forged either.

It is deliberately not a back door. It is signed like any licence, which means only the key
holder can issue it, which is what makes it a promise rather than a hole.

---

## If something goes wrong

The product exports a support bundle: your version, your machine's OS and architecture, the audio
and MIDI devices it can see, the plug-in scan results, and your rack manifest. It shows you the
exact list before writing anything.

It is gathered by an allowlist — nothing travels unless it is named in the code — so licence
files, tokens and unrelated documents that happen to sit in the same folder cannot be in it. Your
plug-ins' own saved sounds are left out by default; the bundle carries their size and a checksum
instead, which is enough to diagnose almost anything without shipping your work.

See [the reliability record](design/instrument-host-reliability.md) for the whole of that.

---

## One thing this policy cannot decide on its own

The prices above are the owner's (2026-12-29). The programs are proprietary (2026-12-29): the terms are
[the EULA](legal/EULA.md) and, for plug-ins exported with CONspire,
[the export terms](legal/EXPORT-TERMS.md): Pro exports may be sold and show no
notice, Free exports say "Made with CONspire" and are non-commercial. Both are
drafts until a lawyer has read them. Third-party parts keep their own licences,
and their notices ship with every program and export.

## Where this comes from

The approved implementation baseline, §19 ("Trust"), §20, §26.2, §26.3 and §27. §27's list of
things to avoid is quoted in the source files that implement each one, so the reason a
prohibition exists sits next to the code that honours it.
