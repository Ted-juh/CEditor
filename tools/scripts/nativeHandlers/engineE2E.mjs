// engineE2E.mjs — build the REAL host loader (NativeHandlerEngine, CE/core/scripting) into a test
// program, for the verifiers that drive a generated module through it: verify-host.mjs (C++),
// verify-csharp.mjs and verify-java.mjs. It needs only the engine and our value type (CE/core/value).
//
// The program is `<work>/e2e` (e2e.exe on Windows), and the engine looks for handler modules beside
// the binary it is in, so the module under test goes in `work` too. On Windows it is built with
// cl.exe, as the plug-in is — the SEH guard in NativeHandlerCrashGuard.c is MSVC's __try, and only
// cl compiles it as the product does — so it needs a Developer environment. `main` is the body of main(): it has TestHost (a
// ScriptHostApi that records what reaches it), `onErr` and the engine factory to work with, and
// returns the exit code.
import { execSync } from 'node:child_process';
import { writeFileSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { IS_WINDOWS, which } from './toolchain.mjs';

const HERE = path.dirname(fileURLToPath(import.meta.url));
const REPO = path.resolve(HERE, '../../..');
export const ABI_DIR = path.join(REPO, 'CE/core/scripting/src');
const SRC = path.join(REPO, 'CE/core/scripting/src/NativeHandlerEngine.cpp');
// The engine runs every dispatch through this guard (a C file: MSVC's __try lives there), so it has
// to be linked in.
const GUARD = path.join(REPO, 'CE/core/scripting/src/NativeHandlerCrashGuard.c');
const VALUE_SOURCES = ['Value.cpp', 'Json.cpp'].map((f) => path.join(REPO, 'CE/core/value/src', f));
const INCLUDES = [ABI_DIR, path.join(REPO, 'CE/core/value/include'), path.join(REPO, 'CE/core/base/include')];
const q = (p) => `"${p}"`;

/** Why the engine cannot be built here, or null when it can. */
export function engineE2EUnavailable() {
  if (IS_WINDOWS && !which('cl')) return 'no cl.exe (run it from a Visual Studio Developer environment)';
  if (!IS_WINDOWS && !['g++', 'clang++', 'c++'].some(which)) return 'no C++ compiler';
  return null;
}

/** Builds `<work>/e2e` from the engine and `main`, and returns its path. */
export function buildEngineE2E({ work, main }) {
  const run = (cmd) => execSync(cmd, { stdio: 'inherit' });

  writeFileSync(path.join(work, 'e2e.cpp'), `
#include "ScriptRuntime.h"
#include <cstdio>
#include <map>
#include <string>
using namespace conspire::scripting;
// The engine's log line goes to the runtime's log file; ScriptRuntime.cpp is not built here.
void conspire::scripting::writeLog(const std::string& line) { std::printf("[log] %s\\n", line.c_str()); }
struct TestHost : ScriptHostApi {
  std::map<std::string,double> vals; int cc=-1; std::string log_; cv::Value logValue; cv::Array sysex;
  cv::Value getValue(const std::string&, const std::string&) override { return {}; }
  void setValue(const std::string& p, const cv::Value& v, const cv::Value&) override { vals[p]=doubleOf(v); }
  void sendCC(int,int c,const cv::Value&) override { cc=c; }
  void sendNRPN(int,int,int,const cv::Value&) override {}
  void sendSysex(const cv::Value& b) override { sysex.push_back(b); }
  void requestDump(const std::string&) override {}
  void applyDump(const cv::Value&) override {}
  void sendDump(const std::string&) override {}
  cv::Value buildDump(const std::string&) override { return {}; }
  cv::Value runAction(const std::string&, const cv::Value&) override { return {}; }
  void emitEvent(const std::string&, const cv::Value&) override {}
  void log(const std::string& m, const cv::Value& v) override { log_=m; logValue=v; }
};
int main(){
  auto onErr = [](const std::string& id, const std::string& m){ std::printf("[err %s] %s\\n", id.c_str(), m.c_str()); };
${main}
}
`);

  const sources = [SRC, path.join(work, 'e2e.cpp'), ...VALUE_SOURCES];
  const at = (name) => path.join(work, name);

  if (IS_WINDOWS) {
    const cl = `cl /nologo /c /std:c++20 /EHsc /MD /O2 /bigobj /utf-8 /Zc:__cplusplus ${INCLUDES.map((d) => `/I ${q(d)}`).join(' ')}`;
    const objects = sources.map((src, i) => {
      const obj = at(`unit${i}.obj`);
      run(`${cl} ${q(src)} /Fo${q(obj)}`);
      return obj;
    });
    run(`cl /nologo /c /O2 /MD /I ${q(ABI_DIR)} ${q(GUARD)} /Fo${q(at('guard.obj'))}`);
    run(`cl /nologo ${[...objects, at('guard.obj')].map(q).join(' ')} /Fe${q(at('e2e.exe'))}`);
    return at('e2e.exe');
  }

  const cxx = ['g++', 'clang++', 'c++'].find(which);
  const objects = sources.map((src, i) => {
    const obj = at(`unit${i}.o`);
    run(`${cxx} -c -std=c++20 -O1 ${INCLUDES.map((d) => `-I ${q(d)}`).join(' ')} ${q(src)} -o ${q(obj)}`);
    return obj;
  });
  run(`${cxx.replace(/\+\+$/, '').replace(/^g$/, 'gcc').replace(/^c$/, 'cc')} -c -I ${q(ABI_DIR)} ${q(GUARD)} -o ${q(at('guard.o'))}`);
  run(`${cxx} ${[...objects, at('guard.o')].map(q).join(' ')} -o ${q(at('e2e'))} -ldl -lpthread`);
  return at('e2e');
}
