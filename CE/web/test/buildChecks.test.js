// build-conspire.cmd asks whether to run the checks before it builds the installer: N (or no answer in
// 30 seconds) builds as before, Q runs the node tests and the C++ tests, A adds the browser and
// component checks. package-installer.ps1 -Checks carries the answer; Invoke-BuildChecks.ps1 runs them.
// The runner was exercised under PowerShell 7 with a stand-in for each command, and the batch file's
// mapping of each choice result under Wine's cmd (which has no `choice`), so these hold the wiring.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';

const repo = (file) => readFileSync(new URL(`../../../${file}`, import.meta.url), 'utf8');

test('build-conspire.cmd asks, defaults to no checks, and takes the answer as a word too', () => {
  const cmd = repo('build-conspire.cmd');
  assert.match(cmd, /choice \/c NQA \/t 30 \/d N /, 'asked with N as the answer after 30 seconds');
  const order = ['errorlevel 255 set "CHECKS=none"', 'errorlevel 3 set "CHECKS=all"', 'errorlevel 2 set "CHECKS=quick"'];
  const at = order.map((line) => cmd.indexOf(line));
  assert.ok(at.every((i) => i > 0) && at[0] < at[1] && at[1] < at[2], 'ERRORLEVEL read highest first, choice failing as none');
  assert.match(cmd, /for %%c in \(none quick all\)/, 'a word given is one of the three');
  assert.match(cmd, /package-installer\.ps1' -Checks '%CHECKS%'/);
  // The file is checked out with LF endings, where cmd.exe can miss a label.
  assert.doesNotMatch(cmd, /\bgoto\b|^:\w/im, 'no labels');
  assert.match(repo('update-and-build.cmd'), /call "%~dp0build-conspire\.cmd" %\*/, 'update-and-build passes the word on');
});

test('the installer script runs the web checks before the native build and ctest after it', () => {
  const ps = repo('tools/scripts/package-installer.ps1');
  assert.match(ps, /\[ValidateSet\("None", "Quick", "All"\)\]\s*\[string\]\$Checks = "None"/);
  assert.match(ps, /\. \(Join-Path \$PSScriptRoot "Invoke-BuildChecks\.ps1"\)/);
  const web = ps.indexOf('Invoke-WebChecks -WebRoot');
  assert.ok(ps.indexOf('Build-Frontend -RepoRoot $repoRoot') < web && web < ps.indexOf('Build-And-Stage-Native -RepoRoot $repoRoot'));
  assert.match(ps, /Invoke-NativeChecks -BuildDir \$buildDir -Vcvars \$vcvars -Configuration \$Configuration -Checks \$Checks/);
  const checks = repo('tools/scripts/Invoke-BuildChecks.ps1');
  for (const command of ['npm run test:all', 'npm run test:browser -- --changed', 'npm run test:component-behavior']) {
    assert.ok(checks.includes(`Command = "${command}"`), command);
  }
  assert.match(checks, /ctest --test-dir `"\$BuildDir`" -C \$Configuration --output-on-failure/);
});
