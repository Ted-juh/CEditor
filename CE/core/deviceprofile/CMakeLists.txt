cmake_minimum_required(VERSION 3.22)
project(DeviceProfile LANGUAGES CXX)

if(NOT TARGET cv_value)
    add_subdirectory(../value value)
endif()
add_library(conspire_device_profile STATIC DeviceService.cpp SimulatedSynth.cpp MidiCi.cpp Identity.cpp Request.cpp ControlChange.cpp Wire.cpp Decode.cpp Dump.cpp)
target_link_libraries(conspire_device_profile PUBLIC cv_value)
target_include_directories(conspire_device_profile PUBLIC . ../midi/include)
target_compile_features(conspire_device_profile PUBLIC cxx_std_20)

option(DEVICE_PROFILE_TESTS "Build the device profile tests" ${PROJECT_IS_TOP_LEVEL})
if(DEVICE_PROFILE_TESTS)
    enable_testing()
    add_executable(DeviceServiceSmoke tests/Service.cpp)
    target_link_libraries(DeviceServiceSmoke PRIVATE conspire_device_profile)
    add_executable(BulkSendTests tests/BulkSend.cpp)
    target_link_libraries(BulkSendTests PRIVATE conspire_device_profile)
    add_test(NAME BulkSend COMMAND BulkSendTests)
    add_executable(ProfileIncomingTests tests/Incoming.cpp)
    target_link_libraries(ProfileIncomingTests PRIVATE conspire_device_profile)
    add_test(NAME ProfileIncoming COMMAND ProfileIncomingTests)
    add_executable(ProfileChecksumTests tests/Checksums.cpp)
    target_link_libraries(ProfileChecksumTests PRIVATE conspire_device_profile)
    add_test(NAME ProfileChecksums COMMAND ProfileChecksumTests)
    add_executable(CONspireDeviceProfileTests tests/Profiles.cpp)
    target_link_libraries(CONspireDeviceProfileTests PRIVATE conspire_device_profile)
    add_test(NAME DeviceProfileVectors COMMAND CONspireDeviceProfileTests "${CMAKE_CURRENT_SOURCE_DIR}/../../profiles")
    add_test(NAME DeviceProfileHasNoJuce COMMAND "${CMAKE_COMMAND}"
        "-DSOURCES=${CMAKE_CURRENT_SOURCE_DIR}"
        "-DPROGRAM=$<TARGET_FILE:CONspireDeviceProfileTests>"
        "-DCACHE=${CMAKE_BINARY_DIR}/CMakeCache.txt"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/../value/cmake/CheckNoJuce.cmake")
endif()
