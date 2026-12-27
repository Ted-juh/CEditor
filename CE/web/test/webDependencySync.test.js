// The Windows build scripts install CE/web's packages whenever package-lock.json has changed, not only
// when node_modules is missing. Before, a pull that added a package (tesseract.js, 2026-12-18) built
// against the old node_modules and failed, or shipped without it, until somebody ran npm ci by hand.
// tools/scripts/Sync-WebDependencies.ps1 holds the check; it was run under PowerShell 7 with a
// stand-in npm and with the real one, and is read here as text, as the other packaging tests read
// package-installer.ps1.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';

const script = (name) => readFileSync(new URL(`../../../tools/scripts/${name}`, import.meta.url), 'utf8');

test('both build scripts install the web packages through the lockfile check', () => {
  for (const name of ['package-installer.ps1', 'build-native.ps1']) {
    const text = script(name);
    assert.match(text, /\. \(Join-Path \$PSScriptRoot "Sync-WebDependencies\.ps1"\)/, `${name} loads the check`);
    assert.match(text, /^\s*Sync-WebDependencies \$\w+Root\s*$/m, `${name} calls it`);
    assert.doesNotMatch(text, /Invoke-Logged 'npm ci'/, `${name} runs npm ci only through the check`);
    assert.doesNotMatch(text, /Test-Path[^\n]*node_modules/, `${name} does not take node_modules being there as up to date`);
  }
});

test('the check compares the lockfile with a record written only after npm ci succeeds', () => {
  const text = script('Sync-WebDependencies.ps1');
  assert.match(text, /\$hash = Get-WebLockfileHash \$lockfile/);
  assert.match(text, /function Get-WebLockfileHash[\s\S]*\[System\.Security\.Cryptography\.SHA256\]::Create\(\)/);
  // .NET, as package-installer.ps1's Get-Sha256Hex: Windows PowerShell 5.1 with a changed PSModulePath
  // has no Get-FileHash, and the check runs before every build.
  assert.doesNotMatch(text, /Get-FileHash -/, 'no Get-FileHash call: it is not always there on Windows PowerShell');
  assert.match(text, /"\.conspire-lockfile\.sha256"/);
  const install = text.indexOf("Invoke-Logged 'npm ci'");
  const failed = text.indexOf('throw "npm ci failed."');
  const record = text.indexOf('WriteAllText($state.Record');
  assert.ok(install > 0 && failed > install && record > failed, 'the record is written after npm ci has succeeded');
});
