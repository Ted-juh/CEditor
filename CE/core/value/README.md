# cv — the value type (Modus Operandi plan, step 7)

One type for every value our code reads, writes and hands to scripts, replacing `juce::var`,
`DynamicObject`, `Array<var>` and `juce::JSON`. It has no framework under it; the test
`cvValueHasNoJuce` fails if one comes in.

- `include/cv/Value.h`: null, true/false, whole numbers (64-bit), decimal numbers, UTF-8 text,
  lists, objects (insertion order kept), binary data. 1 and 1.0 are different values.
- `include/cv/Json.h`: `cv::parse` and `cv::write`. The header lists every choice JSON leaves
  open (duplicate keys, -0, infinity and NaN, surrogates, depth).

Build and test on its own:

    cmake -S CE/core/value -B build/value -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build build/value
    ctest --test-dir build/value --output-on-failure

`build/value/cvRoundTrip <files>` reads each file, writes it and reads it back, and reports any
file it cannot read or that changes. On 2026-12-27 it read all 814 panel, profile and set files
under `CE/panels`, `CE/profiles` and `CE/sets`, and none changed.

Another CMake project takes it in with `add_subdirectory(CE/core/value)` and links `cv_value`.
