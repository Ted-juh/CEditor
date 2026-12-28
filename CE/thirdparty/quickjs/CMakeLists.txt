# QuickJS-ng, the JavaScript engine under CE/core/scripting (VENDORED.md says which release and why).
# Our own target, not upstream's CMakeLists.txt: the engine alone, with no quickjs-libc (no files, no
# OS module, no workers), no command-line programs and no install rules.

add_library (conspire_quickjs STATIC dtoa.c libregexp.c libunicode.c quickjs.c)
target_include_directories (conspire_quickjs SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
set_target_properties (conspire_quickjs PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS ON
                                                   POSITION_INDEPENDENT_CODE ON)
target_compile_definitions (conspire_quickjs PRIVATE _GNU_SOURCE)
if (WIN32)
    target_compile_definitions (conspire_quickjs PRIVATE WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0601)
endif()

if (MSVC)
    # As upstream builds it: C11 atomics, and its own list of warnings it does not care about.
    target_compile_options (conspire_quickjs PRIVATE /experimental:c11atomics
                            /wd4018 /wd4061 /wd4100 /wd4200 /wd4242 /wd4244 /wd4245 /wd4267 /wd4388
                            /wd4389 /wd4456 /wd4457 /wd4710)
else()
    # Upstream builds with -funsigned-char, and its code is written for it.
    target_compile_options (conspire_quickjs PRIVATE -funsigned-char -w)
endif()

if (NOT WIN32)
    target_link_libraries (conspire_quickjs PUBLIC m)
endif()
find_package (Threads REQUIRED)
target_link_libraries (conspire_quickjs PUBLIC Threads::Threads)
