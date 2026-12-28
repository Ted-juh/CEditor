# Vendored: the LV2 headers

The C headers of the [LV2 specification](https://lv2plug.in), which HoSTage's plug-in worker
(`CE/hostage/worker/Lv2Host.cpp`) hosts LV2 plug-ins on. Headers only: the structs, function
pointer types and URI constants the specification defines. No library of the LV2 project is
compiled in (not lilv, serd, sord, sratom or suil); reading a bundle's Turtle, the host features
and the hosting are our own code (`CE/hostage/worker/Turtle.cpp`, `Lv2World.cpp`, `Lv2Host.cpp`).

| | |
| --- | --- |
| Upstream | `https://github.com/lv2/lv2` |
| Release | `v1.18.10` |
| Commit | `0bcde338db1c63bbc503b4d1f6d7b55ed43154af` (the tag `v1.18.10`, object `740b78394c0a2d70d0986d712db8c088c9f81d4e`) |
| Licence | ISC. Every header says so (`SPDX-License-Identifier: ISC`); the text is in `COPYING`, copied from the release. |

Kept: `include/` as it is in the release (30 headers under `include/lv2/`), and `COPYING`.
Left out: everything else (the specification's Turtle data, its example plug-ins, the
documentation generator, the build). No local patches.

Fetched from `https://codeload.github.com/lv2/lv2/tar.gz/refs/tags/v1.18.10` on 2026-12-28.
