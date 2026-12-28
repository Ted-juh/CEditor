// INFOrmant's installer and install rules (Modus Operandi plan, step 8: "on a PC without CONspire").
// What Windows' Inno Setup and Linux' `cmake --install` are given, read here without either: the
// installer's own identity, the files it names, the version it reads, and the Linux menu entry.

import { test } from 'node:test';
import assert from 'node:assert/strict';
import { existsSync, readFileSync, readdirSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const repo = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../../..');
const read = (relative) => readFileSync(path.join(repo, relative), 'utf8');
const iss = read('tools/installer/INFOrmant.iss');
const cmake = read('CE/informant/CMakeLists.txt');
const packager = read('tools/scripts/package-informant.ps1');

const define = (name) => new RegExp(`#define ${name} "([^"]*)"`).exec(iss)?.[1];

test('the installer is a product of its own, not CONspire or HoSTage', () => {
  const appId = /^AppId=\{\{([0-9A-F-]{36})\}/m.exec(iss)?.[1];
  assert.ok(appId, 'INFOrmant.iss names its AppId');
  const others = [];
  // Only the scripts and manifests: tools/installer/thirdparty is a folder (where the offline WebView2
  // installer goes), and the icons are binary.
  for (const name of readdirSync(path.join(repo, 'tools/installer'))) {
    if (name === 'INFOrmant.iss' || !/\.(iss|json)$/.test(name)) continue;
    const text = read(`tools/installer/${name}`);
    others.push(...text.toUpperCase().match(/[0-9A-F]{8}-[0-9A-F]{4}-[0-9A-F]{4}-[0-9A-F]{4}-[0-9A-F]{12}/g) ?? []);
  }
  assert.ok(others.length >= 2, 'CONspire\'s and HoSTage\'s AppIds were found to compare with');
  assert.ok(!others.includes(appId), 'no other installer uses INFOrmant\'s AppId');
  assert.equal(define('MyAppName'), 'INFOrmant');
  assert.equal(define('MyAppPublisher'), 'Modus Operandi');
  assert.match(iss, /^DefaultDirName=\{autopf\}\\\{#MyAppPublisher\}\\\{#MyAppName\}$/m);
});

test('every file the installer takes from the repository is there', () => {
  const relative = [...iss.matchAll(/^(?:Source: "|SetupIconFile=)(\.\.\\\.\.\\[^"\r\n]+)/gm)].map((m) => m[1]);
  assert.ok(relative.length >= 2, 'the icon and the WebView2 loader\'s licence are named');
  for (const file of relative) {
    const onDisk = path.join(repo, 'tools/installer', ...file.split('\\'));
    assert.ok(existsSync(onDisk), `${file} exists`);
  }
});

test('the program is the one file built, and WebView2 is installed only where it is missing', () => {
  assert.equal(define('MyAppExeName'), 'INFOrmant.exe');
  assert.match(iss, /^Source: "\{#MySourceDir\}\\\{#MyAppExeName\}"/m);
  assert.match(iss, /skipifsourcedoesntexist/);
  assert.match(iss, /Check: WebView2Missing/);
  assert.match(iss, /F3017226-FE2A-4295-8BDF-00C3A9A7E4C5/, 'WebView2\'s own client key');
  // Elevated and for every user: the admin's own per-user WebView2 does not count.
  assert.match(iss, /^PrivilegesRequired=admin$/m);
  assert.doesNotMatch(iss, /HasWebView2\(HKCU/);
  assert.match(iss, /wpFinished\) and WebView2Missing/, 'says so when WebView2 is still missing');
  assert.match(packager, /"\/DHaveWebView2=\$haveWebView"/);
});

test('the packager reads the version CMake builds, and names the installer from it', () => {
  const version = /project\s*\(\s*INFOrmant\s+VERSION\s+([0-9]+\.[0-9]+\.[0-9]+)/.exec(cmake)?.[1];
  assert.ok(version, 'CE/informant/CMakeLists.txt has a version');
  const pattern = /-notmatch '([^']+)'/.exec(packager)?.[1];
  assert.ok(pattern, 'the packager has a version pattern');
  // PowerShell's -match is .NET's regex and case-insensitive; the same pattern reads it here.
  assert.equal(new RegExp(pattern, 'i').exec(cmake)?.[1], version);
  assert.match(packager, /"\/DMyAppVersion=\$version"/);
  assert.match(iss, /^OutputBaseFilename=INFOrmant-Setup-\{#MyAppVersion\}$/m);
  assert.match(packager, /INFOrmant-Setup-\$version\.exe/);
});

test('the program carries its icon on Windows, and installs a menu entry and icon on Linux', () => {
  assert.match(read('CE/informant/packaging/informant.rc.in'), /^1 ICON "@INFORMANT_PACKAGING_DIR@\/informant\.ico"$/m);
  const ico = readFileSync(path.join(repo, 'CE/informant/packaging/informant.ico'));
  assert.deepEqual([...ico.subarray(0, 4)], [0, 0, 1, 0], 'an .ico file');
  assert.ok(ico.readUInt16LE(4) >= 5, 'with sizes from 16 to 256');
  assert.match(cmake, /configure_file \(packaging\/informant\.rc\.in/);
  assert.match(cmake, /install \(TARGETS INFOrmant/);
  assert.match(cmake, /packaging\/informant\.desktop DESTINATION "\$\{CMAKE_INSTALL_DATADIR\}\/applications"/);
  assert.match(cmake, /packaging\/informant\.svg DESTINATION "\$\{CMAKE_INSTALL_DATADIR\}\/icons\/hicolor\/scalable\/apps"/);

  const desktop = Object.fromEntries(read('CE/informant/packaging/informant.desktop').split('\n')
    .filter((line) => line.includes('=')).map((line) => [line.slice(0, line.indexOf('=')), line.slice(line.indexOf('=') + 1)]));
  assert.equal(desktop.Type, 'Application');
  assert.equal(desktop.Exec, 'INFOrmant', 'the name the install puts in bin/');
  assert.equal(desktop.Icon, 'informant', 'the name the icon is installed under');
  assert.match(desktop.Categories, /;Midi;/);
});
