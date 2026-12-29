// genCsharp.mjs — generate a buildable C# handler module from a panel's C# scripts, using the
// HOSTED-CoreCLR path (NOT NativeAOT). See native-handlers-design.md §C# for the why.
//
// Why hosted-CoreCLR and not NativeAOT: NativeAOT-on-Windows needs the MSVC CRT + Windows SDK import
// libraries, which are Microsoft-proprietary and NOT redistributable — so we cannot ship a
// no-Visual-Studio NativeAOT path to a user's machine. Instead:
//   • Roslyn (`dotnet publish`, pure IL emission — NO native linker, NO MSVC, NO Windows SDK) compiles
//     the user's C# + CeRuntime.cs into a managed `ce_managed.dll`.
//   • A self-contained publish bundles a trimmed-capable CoreCLR (MIT, freely redistributable) beside it.
//   • A tiny C shim (CeHost.c, built with the bundled llvm-mingw clang — no MSVC) exports the flat C ABI
//     and boots that CoreCLR via hostfxr, forwarding every call to the managed [UnmanagedCallersOnly]
//     entry points on Ce.Exports.
//
// Output (<outDir>):
//   • CeRuntime.cs                       — interop + user-facing surface (copied from this dir)
//   • Handlers.<sanitizedId>.cs (per script) — the user's source wrapped in `sealed partial Script_<id>`
//   • HandlerRegistry.Registration.cs    — generated GeneratedRegistration.RegisterAll() partial
//   • Program.cs                         — no-op entry point (hostfxr command-line init needs one; never run)
//   • roots.xml                          — trimmer root descriptor (keeps the handler assembly whole)
//   • ce_managed.csproj                  — self-contained CoreCLR project (assembly name `ce_managed`)
//   • CeHost.c + hosting/*.h             — the native hosting shim + vendored hostfxr headers (copied)
//
// The full build is two steps (run by index.mjs):
//   1) dotnet publish -c Release -r <rid> --self-contained true -o pub   (Roslyn → ce_managed.dll + CoreCLR)
//   2) <clang> -x c CeHost.c -o pub/ce_handlers_csharp.<ext>             (the shim, into the publish dir)
// then the whole `pub/` dir ships next to the plugin (the host loads ce_handlers_csharp.<ext>; the shim
// self-locates hostfxr + ce_managed.dll beside itself).
//
// VERIFIED 2026-06 on .NET 10 (linux-x64): `verify-csharp.mjs` runs the real publish + shim build and
// dispatches a C# handler through the flat ABI that calls back into the host (out=21, log='ran').

import { mkdirSync, writeFileSync, readFileSync, copyFileSync, existsSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const __dirname = path.dirname(fileURLToPath(import.meta.url));

// A stable C# identifier fragment from a script id.
function sanitize(id) {
  return String(id).replace(/[^A-Za-z0-9_]/g, '_');
}

// C# string literal — JSON string escaping is valid for our ids/event names (ASCII identifiers + dotted ids).
function csstr(s) {
  return JSON.stringify(String(s));
}

// The method a script's handler is declared as. The host asks for the event by its camelCase name
// (onValueChanged), and the editor's preview runs a handler declared either that way — the skeleton —
// or as OnValueChanged, which is what a C# author writes and what the shipped C# example uses. Binding
// only the camelCase name made every PascalCase handler fail to compile at export while it previewed
// fine. The preview prefers the camelCase one when both exist, and so does this. A declaration is a
// method of that name whose first parameter is a CeContext (Ce.CeContext and global::Ce.CeContext
// too), read with comments and strings blanked
// so neither can fake one.
export function declaredHandler(source, event) {
  const code = String(source ?? '').replace(
    /\/\/[^\n]*|\/\*[\s\S]*?\*\/|@"(?:[^"]|"")*"|\$?"(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\])'/g, ' ');
  const declares = (name) => new RegExp(`\\b${name}\\s*\\(\\s*(?:global::)?(?:Ce\\s*\\.\\s*)?CeContext\\b`).test(code);
  const pascal = event.charAt(0).toUpperCase() + event.slice(1);
  if (declares(event)) return event;
  if (pascal !== event && declares(pascal)) return pascal;
  return event;
}

export function generateCsharpModule({ scripts, outDir, abiInfo }) {
  mkdirSync(outDir, { recursive: true });

  const usable = (scripts ?? []).filter(
    (s) => s?.enabled !== false && typeof s?.source === 'string' && s.source.trim() && s.event,
  );

  // 1) Copy the managed runtime + the native shim + the vendored hosting headers verbatim.
  copyFileSync(path.join(__dirname, 'CeRuntime.cs'), path.join(outDir, 'CeRuntime.cs'));
  copyFileSync(path.join(__dirname, 'CeHost.c'), path.join(outDir, 'CeHost.c'));
  const hostingOut = path.join(outDir, 'hosting');
  mkdirSync(hostingOut, { recursive: true });
  for (const h of ['hostfxr.h', 'coreclr_delegates.h', 'LICENSE.txt', 'VENDORED.md'])
    copyFileSync(path.join(__dirname, 'hosting', h), path.join(hostingOut, h));

  // 2) Per-script wrapper: the user writes `void onValueChanged(CeContext ctx, CeEvent e) {...}` (an
  //    INSTANCE method, matching the editor skeleton) inside a sealed partial Script_<id>. Two controls
  //    can both define onValueChanged without colliding (distinct classes).
  for (const s of usable) {
    const cls = `Script_${sanitize(s.id)}`;
    // System and System.Collections.Generic because the preview runs Math.*, List<T> and
    // Dictionary<K,V> without any using, and the project turns implicit usings off: without these, a
    // handler that called Math.Max or built a List<int> for SendSysex previewed and failed to compile.
    // A class the handler declares itself still wins over an imported one of the same name.
    const body = `// GENERATED by genCsharp.mjs — do not edit. Script: ${s.name ?? s.id}
using System;
using System.Collections.Generic;
using Ce;

namespace Ce.Handlers
{
    // User handler source for script id ${csstr(s.id)}. Methods are instance methods:
    //   void <eventName>(CeContext ctx, CeEvent e) { ... }
    sealed partial class ${cls}
    {
${s.source}
    }
}
`;
    writeFileSync(path.join(outDir, `Handlers.${sanitize(s.id)}.cs`), body);
  }

  // 3) Registration partial: each Script_<id> gets a partial self-register method (it lives INSIDE the
  //    class so it can bind the private instance handler as a delegate); RegisterAll() calls them all.
  const partials = usable
    .map((s) => {
      const cls = `Script_${sanitize(s.id)}`;
      return `namespace Ce.Handlers
{
    sealed partial class ${cls}
    {
        internal static void __ce_register()
            => global::Ce.HandlerRegistry.Add(${csstr(s.id)}, ${csstr(s.event)}, new ${cls}().${declaredHandler(s.source, s.event)});
    }
}`;
    })
    .join('\n');
  const regLines = usable
    .map((s) => `            Ce.Handlers.Script_${sanitize(s.id)}.__ce_register();`)
    .join('\n');

  const registration = `// GENERATED by genCsharp.mjs — do not edit. Populates the dispatch registry.
${partials}

namespace Ce
{
    internal static partial class GeneratedRegistration
    {
        public static partial void RegisterAll()
        {
${regLines || '            // no enabled handlers'}
        }
    }
}
`;
  writeFileSync(path.join(outDir, 'HandlerRegistry.Registration.cs'), registration);

  // 4) No-op entry point. hostfxr command-line init (used because it supports self-contained components,
  //    which initialize_for_runtime_config does not) needs the assembly to have an entry point. We never
  //    run Main — the shim only gets a runtime delegate and resolves the [UnmanagedCallersOnly] exports.
  writeFileSync(
    path.join(outDir, 'Program.cs'),
    `// GENERATED by genCsharp.mjs — no-op entry point (the native shim inits the runtime via hostfxr and
// never runs Main; it only exists so a self-contained publish has an entry point).
using System.Diagnostics.CodeAnalysis;
namespace Ce
{
    internal static class Program
    {
        // CeHost.c resolves these exact names through hostfxr. A missing name
        // must fail the trimmed publish, before a user opens the plug-in.
        [DynamicDependency("Init", typeof(Exports))]
        [DynamicDependency("Has", typeof(Exports))]
        [DynamicDependency("Dispatch", typeof(Exports))]
        [DynamicDependency("Shutdown", typeof(Exports))]
        static void Main() { }
    }
}
`,
  );

  // 5) Trimmer root descriptor — preserve the whole (tiny) handler assembly so the trimmer never prunes
  //    the [UnmanagedCallersOnly] exports / user handlers it can't see are reached from native code.
  writeFileSync(
    path.join(outDir, 'roots.xml'),
    `<!-- GENERATED by genCsharp.mjs. Keep the handler assembly whole; the trimmer can't see the
     [UnmanagedCallersOnly] entry points are reachable (they're called from the native host shim). -->
<linker>
  <!-- hostfxr enters CoreLib by name. Keep the activation path as well as the
       target assembly. IL2026 is a general native-hosting warning. -->
  <assembly fullname="System.Private.CoreLib">
    <type fullname="Internal.Runtime.InteropServices.ComponentActivator">
      <method name="LoadAssemblyAndGetFunctionPointer" />
      <method name="GetFunctionPointer" />
    </type>
  </assembly>
  <assembly fullname="ce_managed" preserve="all" />
</linker>
`,
  );

  // 6) The self-contained CoreCLR project. AssemblyName pinned to ce_managed so the shim's hard-coded
  //    "ce_managed.dll" / "Ce.Exports, ce_managed" resolve. Self-contained so a trimmed CoreCLR ships in
  //    `pub/` beside the shim (no machine-wide .NET needed on the END-USER's box).
  //    Trimming is ON (full): brings the self-contained layout from ~80 MB to ~22 MB. The one catch is
  //    that we host this assembly from a NATIVE shim via hostfxr, which the trimmer can't see — so it
  //    defaults the `EnableConsumingManagedCodeFromNativeHosting` feature switch OFF, which trims the
  //    component-activation path AND makes the runtime refuse function-pointer resolution at load time
  //    (FrameworkMissingFailure 0x800080a7). We preempt the ILLink default (it only sets false when the
  //    property is empty) by setting `_EnableConsumingManagedCodeFromNativeHosting=true`, keeping the
  //    switch ON. roots.xml preserves the (tiny) handler assembly so the trimmer never prunes the
  //    [UnmanagedCallersOnly] entry points it can't see are reached from native. Verified at 22 MB.
  const targetFramework = (abiInfo && abiInfo.targetFramework) || 'net10.0';
  const csproj = `<!-- GENERATED by genCsharp.mjs — do not edit. Self-contained CoreCLR handler assembly. -->
<Project Sdk="Microsoft.NET.Sdk">

  <PropertyGroup>
    <OutputType>Exe</OutputType>
    <TargetFramework>${targetFramework}</TargetFramework>
    <!-- Pins the assembly to ce_managed.dll (the shim loads it + resolves Ce.Exports by this name). -->
    <AssemblyName>ce_managed</AssemblyName>
    <RootNamespace>Ce</RootNamespace>

    <Nullable>enable</Nullable>
    <ImplicitUsings>disable</ImplicitUsings>
    <AllowUnsafeBlocks>true</AllowUnsafeBlocks>

    <!-- Ship a self-contained CoreCLR in pub/ (no user .NET install), trimmed ~80 MB -> ~22 MB. -->
    <SelfContained>true</SelfContained>
    <PublishTrimmed>true</PublishTrimmed>
    <TrimMode>full</TrimMode>
    <WarningsAsErrors>$(WarningsAsErrors);IL2037</WarningsAsErrors>
    <!-- We host this assembly from a NATIVE shim (CeHost.c) via hostfxr; the trimmer can't see that and
         would default the native-hosting feature switch OFF (trimming the component-activator path and
         making load-time function-pointer resolution fail with FrameworkMissingFailure 0x800080a7).
         Preempt the ILLink default (it only sets false when empty) so the switch stays ON. -->
    <_EnableConsumingManagedCodeFromNativeHosting>true</_EnableConsumingManagedCodeFromNativeHosting>

    <!-- Determinism / size knobs that don't affect hosting correctness. -->
    <InvariantGlobalization>true</InvariantGlobalization>
    <DebuggerSupport>false</DebuggerSupport>
    <EventSourceSupport>false</EventSourceSupport>
    <UseSystemResourceKeys>true</UseSystemResourceKeys>
    <HttpActivityPropagationSupport>false</HttpActivityPropagationSupport>
    <MetadataUpdaterSupport>false</MetadataUpdaterSupport>
    <AutoreleasePoolSupport>false</AutoreleasePoolSupport>
  </PropertyGroup>

  <ItemGroup>
    <TrimmerRootDescriptor Include="roots.xml" />
  </ItemGroup>

  <!-- The SDK auto-includes every .cs in this dir (CeRuntime.cs + the generated files + Program.cs),
       which is exactly what we want. Do NOT list them explicitly — that trips NETSDK1022. -->

</Project>
`;
  writeFileSync(path.join(outDir, 'ce_managed.csproj'), csproj);

  // The publish output dir (relative to outDir) where ce_managed.dll + the CoreCLR land; the shim is
  // compiled INTO it and the whole dir ships next to the plugin.
  const publishSubdir = 'pub';

  return {
    dir: outDir,
    moduleName: 'ce_handlers_csharp',
    managedName: 'ce_managed',
    handlerCount: usable.length,
    publishSubdir,
    shimSource: path.join(outDir, 'CeHost.c'),
    hostingIncludeDir: hostingOut,
    // Roslyn publish → self-contained CoreCLR + ce_managed.dll in `pub/`. `rid` matches the BUILD host's
    // OS/arch (linux-x64, win-x64, osx-arm64). No NativeAOT, no native linker — pure IL emission.
    publishCommand(rid) {
      // Name the project explicitly so publish never has to auto-detect from the cwd (defensive against
      // a stray second .csproj — see MSB1011).
      return `dotnet publish ce_managed.csproj -c Release -r ${rid} --self-contained true -o ${publishSubdir}`;
    },
  };
}
