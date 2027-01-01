# The panel scripting runtime with no framework under it (Modus Operandi plan, step 10.2):
# ScriptRuntime, its timers, MIDI-in decoder and colour rules, and the language engines on it:
# Lua (sol2), JavaScript (QuickJS-ng from CE/thirdparty/quickjs, by its C API), Python (CPython,
# optional) and the native-handler loader (optional). CE/core/scripting/README.md says what is here and how it was checked.
#
#   cmake -S CE/core/scripting -B build/scripting -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build build/scripting
#   ctest --test-dir build/scripting --output-on-failure
#
# The first configure needs the network: FetchContent pulls Lua and sol2, as the root build does.

cmake_minimum_required (VERSION 3.22)
project (CONspireScripting VERSION 0.1.0 LANGUAGES C CXX)

if (PROJECT_IS_TOP_LEVEL)
    set (CMAKE_CXX_STANDARD 20)
    set (CMAKE_CXX_STANDARD_REQUIRED ON)
    set (CMAKE_CXX_EXTENSIONS OFF)
    if (MSVC)
        set (CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
endif()

option (CONSPIRE_SCRIPTING_TESTS "Build the scripting runtime's tests" ${PROJECT_IS_TOP_LEVEL})
option (CONSPIRE_PYTHON "Embed CPython as a script language (needs a Python 3.12+ development install)" OFF)
option (CONSPIRE_NATIVE_HANDLERS "Load compile-at-export native handler modules (C++/C#/Java)" OFF)

set (THIRDPARTY "${CMAKE_CURRENT_SOURCE_DIR}/../../thirdparty")

if (NOT TARGET cv_value)
    add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../value" value)
endif()
# cb/Text.h and cb/Values.h, shared with HoSTage.
if (NOT TARGET cb_base)
    add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../base" base)
endif()

# ---------------------------------------------------------------------------------------------
# Lua 5.4 and sol2, fetched as the root CMakeLists.txt fetches them (same sources, same tags).
include (FetchContent)
set (CMAKE_POLICY_VERSION_MINIMUM 3.5)
set (LUA_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
FetchContent_Declare (lua
    GIT_REPOSITORY https://github.com/walterschell/Lua.git
    GIT_TAG        v5.4.5)
if (DEFINED CACHE{CMAKE_WARN_DEPRECATED})
    set (_cs_warn_deprecated "$CACHE{CMAKE_WARN_DEPRECATED}")
else()
    unset (_cs_warn_deprecated)
endif()
set (CMAKE_WARN_DEPRECATED OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable (lua)
if (DEFINED _cs_warn_deprecated)
    set (CMAKE_WARN_DEPRECATED "${_cs_warn_deprecated}" CACHE BOOL "" FORCE)
else()
    unset (CMAKE_WARN_DEPRECATED CACHE)
endif()

FetchContent_Declare (sol2
    GIT_REPOSITORY https://github.com/ThePhD/sol2.git
    GIT_TAG        v3.3.0)
FetchContent_MakeAvailable (sol2)
# sol2 3.3.0's optional<T&>::emplace calls a member that class does not have. Nobody uses it, but GCC 15
# reads templates nobody uses too, and refuses it. So the line is put right in the fetched copy: an
# optional reference keeps the address of what it is given. optional<T> has the same line and does have
# the member, so only the last one in the file is changed, and only where the file still has both.
set (_cs_file "${sol2_SOURCE_DIR}/include/sol/optional_implementation.hpp")
set (_cs_line "this->construct(std::forward<Args>(args)...);")
file (READ "${_cs_file}" _cs_text)
string (FIND "${_cs_text}" "${_cs_line}" _cs_first)
string (FIND "${_cs_text}" "${_cs_line}" _cs_last REVERSE)
if (NOT _cs_first EQUAL _cs_last)
    string (LENGTH "${_cs_line}" _cs_length)
    math (EXPR _cs_after "${_cs_last} + ${_cs_length}")
    string (SUBSTRING "${_cs_text}" 0 ${_cs_last} _cs_head)
    string (SUBSTRING "${_cs_text}" ${_cs_after} -1 _cs_tail)
    file (WRITE "${_cs_file}" "${_cs_head}return *(m_value = std::addressof(args...));${_cs_tail}")
endif()

# The QuickJS-ng engine, vendored (CE/thirdparty/quickjs/VENDORED.md).
if (NOT TARGET conspire_quickjs)
    add_subdirectory ("${THIRDPARTY}/quickjs" quickjs)
endif()

# ---------------------------------------------------------------------------------------------
add_library (conspire_scripting STATIC
    src/ScriptRuntime.cpp
    src/LuaScriptEngine.cpp
    src/JsScriptEngine.cpp)
target_include_directories (conspire_scripting PUBLIC src)
target_compile_features (conspire_scripting PUBLIC cxx_std_20)
target_compile_definitions (conspire_scripting PUBLIC CONSPIRE_SCRIPTING=1 SOL_ALL_SAFETIES_ON=1)
target_link_libraries (conspire_scripting PUBLIC cv_value cb_base sol2::sol2 lua_static PRIVATE conspire_quickjs)
find_package (Threads REQUIRED)
target_link_libraries (conspire_scripting PUBLIC Threads::Threads)
if (MSVC)
    target_compile_options (conspire_scripting PRIVATE /utf-8 /permissive- /EHsc /bigobj)
endif()
# The runtime ends up inside plug-ins, which are shared modules: position-independent on Linux.
set_target_properties (conspire_scripting lua_static PROPERTIES POSITION_INDEPENDENT_CODE ON)

if (CONSPIRE_PYTHON)
    find_package (Python3 3.12 COMPONENTS Development.Embed REQUIRED)
    target_sources (conspire_scripting PRIVATE src/PythonScriptEngine.cpp)
    target_link_libraries (conspire_scripting PUBLIC Python3::Python)
    target_compile_definitions (conspire_scripting PUBLIC CONSPIRE_PYTHON=1)
endif()

if (CONSPIRE_NATIVE_HANDLERS)
    target_sources (conspire_scripting PRIVATE src/NativeHandlerEngine.cpp src/NativeHandlerCrashGuard.c)
    target_compile_definitions (conspire_scripting PUBLIC CONSPIRE_NATIVE_HANDLERS=1)
    target_link_libraries (conspire_scripting PUBLIC ${CMAKE_DL_LIBS})
endif()

# ---------------------------------------------------------------------------------------------
if (CONSPIRE_SCRIPTING_TESTS)
    enable_testing()

    add_executable (CONspireScriptingCoreTests tests/ScriptRuntimeTests.cpp)
    target_link_libraries (CONspireScriptingCoreTests PRIVATE conspire_scripting)
    add_test (NAME ScriptRuntime COMMAND CONspireScriptingCoreTests)

    add_executable (CONspireScriptSupportTests tests/SupportTests.cpp)
    target_link_libraries (CONspireScriptSupportTests PRIVATE conspire_scripting)
    add_test (NAME ScriptSupport COMMAND CONspireScriptSupportTests)

    add_executable (CONspireMidiInDecoderCoreTests tests/MidiInDecoderTests.cpp)
    target_link_libraries (CONspireMidiInDecoderCoreTests PRIVATE conspire_scripting)
    add_test (NAME MidiInDecoder COMMAND CONspireMidiInDecoderCoreTests
              "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/midiInCases.json")

    if (CONSPIRE_PYTHON)
        add_executable (CONspirePythonScriptCoreTests tests/PythonScriptEngineTests.cpp)
        target_link_libraries (CONspirePythonScriptCoreTests PRIVATE conspire_scripting)
        add_test (NAME PythonScriptEngine COMMAND CONspirePythonScriptCoreTests)
        # The interpreter needs a stdlib home. Off Windows the dev Python's compiled-in prefix finds
        # its own; on Windows its runtime folder is the install root (as the root build does it).
        if (WIN32 AND Python3_RUNTIME_LIBRARY_DIRS)
            list (GET Python3_RUNTIME_LIBRARY_DIRS 0 _cs_python_home)
            set_tests_properties (PythonScriptEngine PROPERTIES ENVIRONMENT "CONSPIRE_PYTHONHOME=${_cs_python_home}")
        endif()
    endif()

    if (CONSPIRE_NATIVE_HANDLERS)
        # The loader looks for ce_handlers_<language> beside the binary it is in: put a hand-written
        # C++ module (tests/native/HandlerModule.cpp) beside the test program.
        add_library (ce_handlers_cpp MODULE tests/native/HandlerModule.cpp)
        target_include_directories (ce_handlers_cpp PRIVATE src)
        set_target_properties (ce_handlers_cpp PROPERTIES PREFIX "" CXX_VISIBILITY_PRESET hidden
                               LIBRARY_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:CONspireNativeHandlerCoreTests>")
        add_executable (CONspireNativeHandlerCoreTests tests/NativeHandlerEngineTests.cpp)
        target_link_libraries (CONspireNativeHandlerCoreTests PRIVATE conspire_scripting)
        add_dependencies (CONspireNativeHandlerCoreTests ce_handlers_cpp)
        add_test (NAME NativeHandlerEngine COMMAND CONspireNativeHandlerCoreTests)
    endif()

    # Plan 7.1: a test that fails when this target includes, links or mentions the old framework.
    add_test (NAME ScriptingHasNoJuce
              COMMAND "${CMAKE_COMMAND}"
                      "-DSOURCES=${CMAKE_CURRENT_SOURCE_DIR}"
                      "-DPROGRAM=$<TARGET_FILE:CONspireScriptingCoreTests>"
                      "-DCACHE=${CMAKE_BINARY_DIR}/CMakeCache.txt"
                      -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckNoJuce.cmake")
endif()
