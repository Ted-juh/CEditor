// verify-csharp.mjs — verify the C# native-handler path (HOSTED-CoreCLR, not NativeAOT) as far as the
// toolchain allows:
//   • If `dotnet` + a C compiler are present: run the REAL build — Roslyn publishes a self-contained
//     ce_managed.dll + CoreCLR, the C shim (CeHost.c) is compiled into the publish dir, then the shared
//     host harness loads ce_handlers_csharp.<ext> and asserts the round-trip (the shim boots CoreCLR via
//     hostfxr, dispatch runs the C# handler which calls back into the host). Built + dispatched on .NET 10.
//   • Otherwise: structural conformance of the generated module (managed entry points, csproj, shim,
//     per-script registration) — no toolchain needed.
//
// Run:  node tools/scripts/nativeHandlers/csharp/verify-csharp.mjs
import { execSync } from 'node:child_process';
import { mkdirSync, rmSync, readFileSync, readdirSync, existsSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { tmpdir } from 'node:os';
import { generateCsharpModule } from './genCsharp.mjs';
import { buildEngineE2E, engineE2EUnavailable } from '../engineE2E.mjs';
import { DL_LIBS, EXE_EXT, LIB_EXT, SHARED_FLAGS, cCompiler, skip, which } from '../toolchain.mjs';

const HERE = path.dirname(fileURLToPath(import.meta.url));
const ABI_DIR = path.resolve(HERE, '../../../../CE/core/scripting/src');
const HARNESS = path.join(HERE, '..', 'harness.c');

function rid() {
  const os = process.platform === 'win32' ? 'win' : process.platform === 'darwin' ? 'osx' : 'linux';
  return `${os}-${process.arch === 'arm64' ? 'arm64' : 'x64'}`;
}
const ext = () => LIB_EXT;
// The generator's default (net10.0) when that SDK is here, otherwise the newest SDK that is, so the
// check runs on the machine in front of it rather than skipping for want of one particular version.
function targetFramework() {
  try {
    const majors = execSync('dotnet --list-sdks', { encoding: 'utf8' }).split('\n')
      .map((l) => parseInt(l, 10)).filter((n) => Number.isFinite(n));
    if (!majors.length || majors.includes(10)) return 'net10.0';
    return `net${Math.max(...majors)}.0`;
  } catch { return 'net10.0'; }
}

const work = path.join(tmpdir(), `ce-nh-cs-${process.pid}`);
rmSync(work, { recursive: true, force: true });
mkdirSync(work, { recursive: true });

try {
  const cc = cCompiler();

  // --- FULL hosted-CoreCLR build + dispatch, when dotnet + a C compiler are present ---
  if (which('dotnet') && cc) {
    // Exercise sendCC (numeric overload) + setValue + log — the same API surface the selftest panel
    // uses — so an API/signature mismatch fails the build here, not on the user's machine.
    // knob2: the calls whose value goes through the slots appended after ABI 1, in C#'s own spelling
    // and with a PascalCase handler, so the shim and the generator's binding are both exercised.
    const gen = generateCsharpModule({ scripts: [
      { id: 'knob1', name: 'Cutoff', event: 'onValueChanged', source: 'void onValueChanged(CeContext ctx, CeEvent e){ ctx.sendCC(1, 25, 127); ctx.setValue("out", e.value*2+1); ctx.log("ran"); }' },
      { id: 'knob2', name: 'Values', event: 'onValueChanged', source: 'void OnValueChanged(CeContext ctx, CeEvent e){ ctx.Log("v", 1.5); ctx.SendSysex(new[] { 0xF0, 0x7F, 0xF7 }); ctx.SendSysex("F0 7E F7"); ctx.SendNRPN(1, 2, 3, 400); ctx.SendCC(1, 64, true); ctx.SetValue("typed", ctx.GetValue("cutoff.value") + 42); }' },
      // Two instances of this module in one process must count apart (harness.c), in a field and a static.
      // Each call also throws and catches, faults on a null (a signal the runtime turns into an
      // exception) and collects garbage, so the two-panel run exercises both runtimes' machinery.
      { id: 'counter', name: 'Counter', event: 'onValueChanged', source: 'int count = 0; static int calls = 0;\nvoid onValueChanged(CeContext ctx, CeEvent e){ try { string s = null; count += s.Length; } catch (NullReferenceException) { } try { throw new InvalidOperationException("x"); } catch (InvalidOperationException) { } GC.Collect(); count++; calls++; ctx.setValue("count", count == calls ? count : -1); }' },
    ], outDir: work, abiInfo: { dir: ABI_DIR, targetFramework: targetFramework() } });

    // 1) Roslyn → self-contained CoreCLR + ce_managed.dll
    execSync(gen.publishCommand(rid()), { cwd: work, stdio: 'inherit', env: { ...process.env, DOTNET_CLI_TELEMETRY_OPTOUT: '1', DOTNET_NOLOGO: '1' } });
    const pub = path.join(work, gen.publishSubdir);
    if (!existsSync(path.join(pub, 'ce_managed.dll'))) { console.error('verify-csharp: FAIL — publish produced no ce_managed.dll'); process.exit(1); }

    // 2) compile the native hosting shim into the publish dir
    const shimOut = path.join(pub, `ce_handlers_csharp${ext()}`);
    execSync(`${cc} -x c ${SHARED_FLAGS} -O2 -I "${ABI_DIR}" -I "${gen.hostingIncludeDir}" "${gen.shimSource}" -o "${shimOut}" ${DL_LIBS}`, { stdio: 'inherit' });

    // Another panel, in a folder of its own with its own runtime, as a second exported plug-in would
    // have: the same class and script names, different code.
    const other = path.join(work, 'other-panel');
    const gen2 = generateCsharpModule({ scripts: [
      { id: 'counter', name: 'Counter', event: 'onValueChanged', source: 'static int count = 0;\nvoid onValueChanged(CeContext ctx, CeEvent e){ try { string s = null; count += s.Length; } catch (NullReferenceException) { } try { throw new InvalidOperationException("y"); } catch (InvalidOperationException) { } GC.Collect(); count += 100; ctx.setValue("count", count); }' },
    ], outDir: other, abiInfo: { dir: ABI_DIR, targetFramework: targetFramework() } });
    execSync(gen2.publishCommand(rid()), { cwd: other, stdio: 'inherit', env: { ...process.env, DOTNET_CLI_TELEMETRY_OPTOUT: '1', DOTNET_NOLOGO: '1' } });
    const otherShim = path.join(other, gen2.publishSubdir, `ce_handlers_csharp${ext()}`);
    execSync(`${cc} -x c ${SHARED_FLAGS} -O2 -I "${ABI_DIR}" -I "${gen2.hostingIncludeDir}" "${gen2.shimSource}" -o "${otherShim}" ${DL_LIBS}`, { stdio: 'inherit' });

    // 3) load through the shared host harness and dispatch
    const harness = path.join(pub, `charness${EXE_EXT}`);
    execSync(`${cc} -I "${ABI_DIR}" "${HARNESS}" -o "${harness}" ${DL_LIBS}`, { stdio: 'inherit' });
    const out = execSync(`"${harness}" "${shimOut}" "${otherShim}"`, { cwd: pub, encoding: 'utf8' });
    process.stdout.write(out);
    if (!/NATIVE HANDLER E2E PASS/.test(out)) { console.error('verify-csharp: FAIL (full build)'); process.exit(1); }
    console.log('verify-csharp: full hosted-CoreCLR build loads + dispatches a C# handler (host callbacks OK) ✓');

    // The same module through the real loader, as the plug-in runs it: two instances count apart, a
    // reload starts an instance's handlers afresh, and closing one leaves the other running.
    const unavailable = engineE2EUnavailable();
    if (unavailable) skip(`verify-csharp: ${unavailable} — the NativeHandlerEngine run is skipped.`);
    const e2e = buildEngineE2E({ work: pub, main: `
  TestHost hostA, hostB;
  auto a = createNativeHandlerEngine(); a->installApi(hostA);
  auto b = createNativeHandlerEngine(); b->installApi(hostB);
  ScriptDefinition c; c.id="counter"; c.name="Counter"; c.language="csharp"; c.event="onValueChanged"; c.scope="component";
  const bool loaded = a->loadScript(c, onErr) && b->loadScript(c, onErr);
  a->dispatch("counter","onValueChanged", cv::Value(1.0), onErr);
  a->dispatch("counter","onValueChanged", cv::Value(1.0), onErr);
  b->dispatch("counter","onValueChanged", cv::Value(1.0), onErr);
  const bool apart = loaded && hostA.vals["count"] == 2.0 && hostB.vals["count"] == 1.0;
  std::printf("engine: two instances, A counted %.0f, B %.0f -> %s\\n", hostA.vals["count"], hostB.vals["count"], apart ? "PASS" : "FAIL");
  b->reset(); b->loadScript(c, onErr);
  b->dispatch("counter","onValueChanged", cv::Value(1.0), onErr);
  a->dispatch("counter","onValueChanged", cv::Value(1.0), onErr);
  const bool reload = hostB.vals["count"] == 1.0 && hostA.vals["count"] == 3.0;
  std::printf("engine: B reloaded counts afresh (%.0f), A carries on (%.0f) -> %s\\n", hostB.vals["count"], hostA.vals["count"], reload ? "PASS" : "FAIL");
  b.reset();
  a->dispatch("counter","onValueChanged", cv::Value(1.0), onErr);
  const bool survives = hostA.vals["count"] == 4.0;
  std::printf("engine: B closed, A counted %.0f -> %s\\n", hostA.vals["count"], survives ? "PASS" : "FAIL");
  return apart && reload && survives ? 0 : 1;
` });
    const eout = execSync(`"${e2e}"`, { cwd: pub, encoding: 'utf8' });
    process.stdout.write(eout);
    if (/FAIL/.test(eout) || !/PASS/.test(eout)) { console.error('verify-csharp: FAIL (NativeHandlerEngine)'); process.exit(1); }
    console.log('verify-csharp: NativeHandlerEngine runs the C# module per instance ✓');
    process.exit(0);
  }

  // --- structural conformance (no toolchain) ---
  if (process.env.CE_NH_REQUIRE === '1') {
    console.error(`verify-csharp: the full build needs dotnet and a C compiler (cc=${cc}) — and this run requires it (--require).`);
    process.exit(1);
  }
  const r = generateCsharpModule({ scripts: [
    { id: 'knob1', name: 'Cutoff', event: 'onValueChanged', source: 'void onValueChanged(CeContext ctx, CeEvent e){ ctx.setValue("out", e.value*2); }' },
    { id: 'p1', name: 'Ready', event: 'onPanelReady', source: 'void onPanelReady(CeContext ctx, CeEvent e){ if (e.firstTime) ctx.sendCC(1,7,100); }' },
  ], outDir: work, abiInfo: { dir: ABI_DIR } });

  const all = readdirSync(work);
  const blob = all.filter((f) => f.endsWith('.cs') || f.endsWith('.csproj') || f.endsWith('.c') || f.endsWith('.xml'))
    .map((f) => readFileSync(path.join(work, f), 'utf8')).join('\n');
  let failures = 0;
  const check = (ok, label) => { console.log(`  ${ok ? 'PASS' : 'FAIL'}  ${label}`); if (!ok) failures++; };

  check(r.moduleName === 'ce_handlers_csharp', 'module name is ce_handlers_csharp');
  check(/dotnet publish .*--self-contained true/.test(r.publishCommand('linux-x64')), 'publishCommand is a self-contained publish (no NativeAOT)');
  for (const ep of ['abi_version', 'init', 'dispatch', 'has', 'shutdown'])
    check(new RegExp(`EntryPoint = "ce_handler_${ep}"`).test(blob), `managed exports ce_handler_${ep} via [UnmanagedCallersOnly]`);
  check(existsSync(path.join(work, 'CeHost.c')), 'native hosting shim CeHost.c emitted');
  check(existsSync(path.join(work, 'hosting', 'hostfxr.h')) && existsSync(path.join(work, 'hosting', 'coreclr_delegates.h')), 'vendored hostfxr headers emitted');
  check(/hostfxr_initialize_for_dotnet_command_line/.test(readFileSync(path.join(work, 'CeHost.c'), 'utf8')), 'shim uses command-line init (supports self-contained)');
  const shim = readFileSync(path.join(work, 'CeHost.c'), 'utf8');
  const program = readFileSync(path.join(work, 'Program.cs'), 'utf8');
  const entries = [...shim.matchAll(/lag\(asm_path, type, CE_LIT\("(\w+)"\)/g)].map(m => m[1]);
  check(entries.length > 0 && entries.every(name => program.includes(`[DynamicDependency("${name}", typeof(Exports))]`)),
    'every hostfxr lookup has a matching trimmer dependency');
  const csproj = readFileSync(path.join(work, 'ce_managed.csproj'), 'utf8');
  check(/<WarningsAsErrors>[^<]*IL2037/.test(csproj), 'a missing managed export fails publication');
  check(/<SelfContained>\s*true/.test(csproj) && !/<PublishAot>\s*true/.test(csproj), 'csproj: self-contained CoreCLR, NOT NativeAOT');
  check(/<AssemblyName>\s*ce_managed/.test(csproj), 'csproj: AssemblyName pins ce_managed (shim resolves Ce.Exports, ce_managed)');
  check(existsSync(path.join(work, 'Program.cs')), 'no-op entry point Program.cs emitted (command-line init needs one)');
  check(/sealed partial class Script_knob1/.test(blob) && /sealed partial class Script_p1/.test(blob), 'each script wrapped in its own sealed partial class');
  check(/Script_knob1\.__ce_register/.test(blob), 'registry self-registers each script');

  console.log(failures ? `verify-csharp: ${failures} FAILURE(S)` : 'verify-csharp: C# generator output conforms ✓ (install dotnet + a C compiler to run the full build + dispatch)');
  process.exit(failures ? 1 : 0);
} finally {
  rmSync(work, { recursive: true, force: true });
}
