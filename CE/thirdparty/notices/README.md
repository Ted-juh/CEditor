# Third-party notices

Most licences of the code we build in (MIT, ISC, BSD, Boost, and the GPL of Ableton Link) ask that
their notice goes with every copy, a built program included. So every program and plug-in we ship
carries a `THIRD-PARTY-NOTICES.txt`: beside the binary, or inside its bundle.

- `Components.cmake` is the list: each component's title, licence, source and licence file(s), and
  which build targets carry it. A component's own licence file stays where the component is
  (`CE/thirdparty/<name>/`); the texts here are for components whose source is fetched at build time
  (Lua, sol2) or that have no licence file (SQLite).
- `CE/cmake/ThirdPartyNotices.cmake` writes `build/notices/<program>.txt` at configure time from what
  each program links, and copies it beside the program when it is built.
- A program states it with `conspire_third_party_notices(NAME <name> TARGETS <target>)`. A target
  that only includes a component's headers declares it with `conspire_notices_use(<target> <component>)`
  or the `CONSPIRE_NOTICES` property.

Adding a library: add it to `Components.cmake` (and to `CONSPIRE_NOTICE_TARGET_MAP` if it is a target),
then check `build/notices/` after a configure. A component listed with a missing licence file stops
the configure.

What ships with its own licence and is not built from here: Node (`tools/node/LICENSE.txt`, staged by
`tools/scripts/package-installer.ps1`), CPython in exports that embed it (`PythonRuntime/LICENSE.txt`),
and the Java runtime in exports with Java handlers (the jlink'd `jre/legal/`).
