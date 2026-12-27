# Device profile engine

This standalone C++20 port currently encodes identity requests and selected request
templates, and packs checksums into MIDI data bytes. It does not open MIDI ports.
The existing application still uses the original engine and service.

From the repository root run

```sh
cmake -S CE/core/deviceprofile -B build/deviceprofile -DCMAKE_BUILD_TYPE=Release
cmake --build build/deviceprofile --config Release
ctest --test-dir build/deviceprofile -C Release --output-on-failure
```

The profile test reads every device file and checks only the embedded
`identityRequest` and `request` cases. Each printed line gives a profile ID and
the resulting bytes in test order. Parameter, dump and identity reply cases are
counted in the inventory but still need their own implementations.
