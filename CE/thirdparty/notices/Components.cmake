# The third-party code that can end up inside a program we ship, and the text its licence asks us
# to pass on. CE/cmake/ThirdPartyNotices.cmake reads this list; README.md beside it says how.
#
# Per component: a title line, its licence, where its source is, and the files whose text goes into
# the notices. A component whose files are missing is a configure error, not a quiet gap.

set (_notices "${CMAKE_CURRENT_LIST_DIR}")
get_filename_component (_thirdparty "${_notices}/.." ABSOLUTE)

set (CONSPIRE_NOTICE_COMPONENTS quickjs lua sol2 vst3sdk clap lv2 webview2 sqlite link python)

set (CONSPIRE_NOTICE_quickjs_TITLE   "QuickJS-ng")
set (CONSPIRE_NOTICE_quickjs_LICENCE "MIT")
set (CONSPIRE_NOTICE_quickjs_SOURCE  "https://github.com/quickjs-ng/quickjs (CE/thirdparty/quickjs/VENDORED.md)")
set (CONSPIRE_NOTICE_quickjs_FILES   "${_thirdparty}/quickjs/LICENSE")

set (CONSPIRE_NOTICE_lua_TITLE   "Lua 5.4.5")
set (CONSPIRE_NOTICE_lua_LICENCE "MIT")
set (CONSPIRE_NOTICE_lua_SOURCE  "https://www.lua.org (built from https://github.com/walterschell/Lua v5.4.5)")
set (CONSPIRE_NOTICE_lua_FILES   "${_notices}/lua.txt")

set (CONSPIRE_NOTICE_sol2_TITLE   "sol2 3.3.0")
set (CONSPIRE_NOTICE_sol2_LICENCE "MIT")
set (CONSPIRE_NOTICE_sol2_SOURCE  "https://github.com/ThePhD/sol2")
set (CONSPIRE_NOTICE_sol2_FILES   "${_notices}/sol2.txt")

set (CONSPIRE_NOTICE_vst3sdk_TITLE   "VST 3 SDK 3.8.0 (interface headers)")
set (CONSPIRE_NOTICE_vst3sdk_LICENCE "MIT")
set (CONSPIRE_NOTICE_vst3sdk_SOURCE  "https://github.com/steinbergmedia/vst3sdk (CE/thirdparty/vst3sdk/VENDORED.md)")
set (CONSPIRE_NOTICE_vst3sdk_FILES   "${_thirdparty}/vst3sdk/LICENSE.txt")

set (CONSPIRE_NOTICE_clap_TITLE   "CLAP (headers)")
set (CONSPIRE_NOTICE_clap_LICENCE "MIT")
set (CONSPIRE_NOTICE_clap_SOURCE  "https://github.com/free-audio/clap (CE/thirdparty/clap/VENDORED.md)")
set (CONSPIRE_NOTICE_clap_FILES   "${_thirdparty}/clap/LICENSE")

set (CONSPIRE_NOTICE_lv2_TITLE   "LV2 1.18.10 (headers)")
set (CONSPIRE_NOTICE_lv2_LICENCE "ISC")
set (CONSPIRE_NOTICE_lv2_SOURCE  "https://github.com/lv2/lv2 (CE/thirdparty/lv2/VENDORED.md)")
set (CONSPIRE_NOTICE_lv2_FILES   "${_thirdparty}/lv2/COPYING")

set (CONSPIRE_NOTICE_webview2_TITLE   "Microsoft WebView2 loader 1.0.2535.41")
set (CONSPIRE_NOTICE_webview2_LICENCE "BSD-3-Clause (Microsoft)")
set (CONSPIRE_NOTICE_webview2_SOURCE  "https://www.nuget.org/packages/Microsoft.Web.WebView2")
set (CONSPIRE_NOTICE_webview2_FILES   "${_thirdparty}/webview2/LICENSE.txt")

set (CONSPIRE_NOTICE_sqlite_TITLE   "SQLite 3.52.0")
set (CONSPIRE_NOTICE_sqlite_LICENCE "Public domain")
set (CONSPIRE_NOTICE_sqlite_SOURCE  "https://sqlite.org")
set (CONSPIRE_NOTICE_sqlite_FILES   "${_notices}/sqlite.txt")

set (CONSPIRE_NOTICE_link_TITLE   "Ableton Link 3.1.3, with Asio")
set (CONSPIRE_NOTICE_link_LICENCE "GPL-2.0-or-later (Link), BSL-1.0 (Asio)")
set (CONSPIRE_NOTICE_link_SOURCE  "https://github.com/Ableton/link at bdcda7474114b39dea5a371cdc802536dda00d03; the exact sources are in CE/thirdparty/ableton-link/link-3.1.3-headers.tar.xz in this program's source repository")
set (CONSPIRE_NOTICE_link_FILES   "${_thirdparty}/ableton-link/Link-Licenses.txt")

# CPython is not in the repository: its licence comes from the Python the build embedded
# (CE/cmake/ThirdPartyNotices.cmake looks for it beside Python's standard library).
set (CONSPIRE_NOTICE_python_TITLE   "CPython")
set (CONSPIRE_NOTICE_python_LICENCE "PSF-2.0")
set (CONSPIRE_NOTICE_python_SOURCE  "https://www.python.org")
set (CONSPIRE_NOTICE_python_FILES   "")

# Which build targets carry which component. A target that only includes a component's headers
# says so itself with the CONSPIRE_NOTICES property (conspire_notices_use).
set (CONSPIRE_NOTICE_TARGET_MAP
    "conspire_quickjs=quickjs" "lua_static=lua" "sol2=sol2" "sol2::sol2=sol2"
    "hostage_sqlite=sqlite" "hostage_link=link" "Ableton::Link=link" "Python3::Python=python"
    "clap=clap")
