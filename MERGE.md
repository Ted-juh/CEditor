# Eight merges for Michael

Use **Create a merge commit** on each PR **into `conspire`**. Follow this order.

1. [#120 · Browser timing checks](https://github.com/Ted-juh/CEditor/pull/120)
2. [#128 · INFOrmant scrolling and copy](https://github.com/Ted-juh/CEditor/pull/128)
3. [#129 · Separate the HoSTage installer and browser data](https://github.com/Ted-juh/CEditor/pull/129)
4. [#130 · List old installations without removing anything](https://github.com/Ted-juh/CEditor/pull/130)
5. [#131 · Windows rename test](https://github.com/Ted-juh/CEditor/pull/131)
6. [#132 · INFOrmant MIDI out and thru](https://github.com/Ted-juh/CEditor/pull/132)
7. [#133 · INFOrmant Stash](https://github.com/Ted-juh/CEditor/pull/133)
8. [#135 · INFOrmant Interrogate](https://github.com/Ted-juh/CEditor/pull/135), once Codex marks it ready

The first six combine cleanly, in this order, on `conspire` at `ef26fc02` (checked again 2026-12-27 12:17 UTC). #129 gives the new HoSTage its own identity before #130 checks for the old one.

Update your local `conspire` after merging. See [home checks](CHECKS.md). Windows installer and DAW checks still need a real PC. For #132, try INFOrmant's "Try by hand" steps 6 to 8 with a synth (`CE/informant/README.md`).

#133 and #135 are built on #132, so they must come after it.
