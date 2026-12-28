# vst3sdk

Upstream https://github.com/steinbergmedia/vst3sdk at `9fad9770f2ae8542ab1a548a68c1ad1ac690abe0` (v3.8.0_build_66).

MIT licence. See the adjacent licence file. Unmodified `LICENSE.txt` from this path, and the
`pluginterfaces` subset identified in its own VENDORED.md.

Only the interface headers are kept. The exported player's VST3 is our own adapter on them
(`CE/plugin-probe/src/vst3`), and HoSTage's plug-in worker hosts VST3 plug-ins on them; neither
builds any of the SDK's sources, so `base` and `public.sdk` are not vendored.
