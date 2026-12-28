// AudioComponents registration for a baked AUv2 instrument.
import { writeFileSync } from 'node:fs';

const [, , output, id, name, vendor, version, subtype, manufacturer] = process.argv;
for (const code of [subtype, manufacturer])
  if (!/^[A-Za-z][A-Za-z0-9]{3}$/.test(code ?? '') || !/[A-Z]/.test(code))
    throw new Error('AU codes need four alphanumeric characters including an uppercase letter');
if (!/^\d+\.\d+\.\d+(\.\d+)?$/.test(version)) throw new Error('Invalid AU version');
const [major, minor, patch] = version.split('.').map(Number);
if (major > 65535 || minor > 255 || patch > 255) throw new Error('AU version exceeds 16.8.8 bits');
const packed = major * 65536 + minor * 256 + patch;
const xml = s => s.replaceAll('&', '&amp;').replaceAll('<', '&lt;').replaceAll('>', '&gt;');
writeFileSync(output, `<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
  <key>CFBundleExecutable</key><string>PanelAU</string>
  <key>CFBundleIdentifier</key><string>${xml(id)}.au</string>
  <key>CFBundleName</key><string>${xml(name)}</string>
  <key>CFBundlePackageType</key><string>BNDL</string>
  <key>CFBundleShortVersionString</key><string>${major}.${minor}.${patch}</string>
  <key>CFBundleVersion</key><string>${xml(version)}</string>
  <key>AudioComponents</key><array><dict>
    <key>type</key><string>aumu</string>
    <key>subtype</key><string>${subtype}</string>
    <key>manufacturer</key><string>${manufacturer}</string>
    <key>name</key><string>${xml(vendor)}: ${xml(name)}</string>
    <key>description</key><string>${xml(name)}</string>
    <key>factoryFunction</key><string>PanelAUFactory</string>
    <key>version</key><integer>${packed}</integer>
  </dict></array>
</dict></plist>
`);
console.log(`auval -v aumu ${subtype} ${manufacturer}`);
