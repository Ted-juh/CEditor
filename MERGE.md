# Five merges for Michael

Use **Create a merge commit** on each PR **into `conspire`**. Follow this order.

1. [#120 · Browser timing checks](https://github.com/Ted-juh/CEditor/pull/120)
2. [#128 · INFOrmant scrolling and copy](https://github.com/Ted-juh/CEditor/pull/128)
3. [#129 · Separate the HoSTage installer and browser data](https://github.com/Ted-juh/CEditor/pull/129)
4. [#130 · List old installations without removing anything](https://github.com/Ted-juh/CEditor/pull/130)
5. [#131 · Windows rename test](https://github.com/Ted-juh/CEditor/pull/131)

The first four combined cleanly in a local simulation from `ef26fc02`. #129 gives the new HoSTage its own identity before #130 checks for the old one.

Update your local `conspire` after merging. See [home checks](CHECKS.md). Windows installer and DAW checks still need a real PC.
