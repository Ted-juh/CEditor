# HoSTage's helper files beside the service (PORTING.md, "Types the header only declares"): the
# parameter model, the audio-side pieces (output gate, silent clock, probes, snapshot store, our
# own WAV and AIFF reader and WAV writer), HoSTage's own effects, and the product and show helpers. Most are headers;
# these are the ones with a .cpp.
target_sources (hostage_core PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ParameterModel.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/SnapshotStore.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/AudioFile.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/BuiltInEffects.cpp")

if (HOSTAGE_TESTS)
    # One pass over each group: a parameter page from a processor, a sample and a snapshot round
    # trip through our own audio files, a player planned and made from a fake installation.
    add_executable (HoSTageExtrasTests "${CMAKE_CURRENT_SOURCE_DIR}/tests/ExtrasWork.cpp")
    target_link_libraries (HoSTageExtrasTests PRIVATE hostage_core)
    add_test (NAME HoSTageExtras COMMAND HoSTageExtrasTests)
endif()
