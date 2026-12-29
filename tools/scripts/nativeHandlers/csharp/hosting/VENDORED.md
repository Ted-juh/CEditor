# .NET hosting headers

Both files match the .NET runtime v10.0.0 release byte for byte.

- [hostfxr.h](https://github.com/dotnet/runtime/blob/v10.0.0/src/native/corehost/hostfxr.h)
- [coreclr_delegates.h](https://github.com/dotnet/runtime/blob/v10.0.0/src/native/corehost/coreclr_delegates.h)

[LICENSE.txt](LICENSE.txt) is the upstream [MIT licence](https://github.com/dotnet/runtime/blob/v10.0.0/LICENSE.TXT).
When refreshing the headers, update the licence and version together. The generator copies all four
files into the hosting directory of each generated C# project.
