# Merges for Michael

Use **Create a merge commit** on each PR **into `conspire`**. Follow this order.

1. [#120 · Browser timing checks](https://github.com/Ted-juh/CEditor/pull/120)
2. [#128 · INFOrmant scrolling and copy](https://github.com/Ted-juh/CEditor/pull/128)
3. [#129 · Separate the HoSTage installer and browser data](https://github.com/Ted-juh/CEditor/pull/129)
4. [#130 · List old installations without removing anything](https://github.com/Ted-juh/CEditor/pull/130)
5. [#131 · Windows rename test](https://github.com/Ted-juh/CEditor/pull/131)
6. [#132 · INFOrmant MIDI out and thru](https://github.com/Ted-juh/CEditor/pull/132)
7. [#133 · INFOrmant Stash](https://github.com/Ted-juh/CEditor/pull/133)
8. [#135 · INFOrmant Interrogate](https://github.com/Ted-juh/CEditor/pull/135)
9. [#134 · INFOrmant installer](https://github.com/Ted-juh/CEditor/pull/134)
10. [#137 · INFOrmant send timing](https://github.com/Ted-juh/CEditor/pull/137) — ready. Requires #135.
11. [#138 · INFOrmant MIDI system and loop test](https://github.com/Ted-juh/CEditor/pull/138) — after #133 and #137. Keep the Windows save fix from #133.
12. [#139 · Check unresolved renames](https://github.com/Ted-juh/CEditor/pull/139) — independent. Can merge at any point.

Update your local `conspire` after merging. See [home checks](CHECKS.md). Windows installer and DAW checks still need a real PC. For #132, try INFOrmant's "Try by hand" steps 6 to 8 with a synth (`CE/informant/README.md`).

#133 and #135 are built on #132, so they must come after it.
