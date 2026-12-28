// Package the same files as the desktop player, excluding the separate host page.
import { readFileSync, writeFileSync } from 'node:fs';
import { extname, join } from 'node:path';
import { reachableFiles } from '../../web/scripts/embed-web.mjs';

const [, , dist, output] = process.argv;
const mime = {
  html: 'text/html', js: 'text/javascript', mjs: 'text/javascript', css: 'text/css',
  json: 'application/json', wasm: 'application/wasm', svg: 'image/svg+xml', png: 'image/png',
  jpg: 'image/jpeg', jpeg: 'image/jpeg', webp: 'image/webp', woff: 'font/woff',
  woff2: 'font/woff2', ttf: 'font/ttf', otf: 'font/otf',
};
const lines = ['#include <string>', '#include <string_view>',
  'namespace baked {', 'std::string asset(std::string_view path, std::string& type) {', 'std::string data;'];
for (const file of reachableFiles(dist, { pages: ['player.html'], publicDir: join(dist, '..', 'public') })) {
  let bytes = readFileSync(join(dist, file));
  if (file === 'player.html') {
    const bridge = readFileSync(new URL('../web/player-bridge.js', import.meta.url), 'utf8');
    bytes = Buffer.from(bytes.toString().replace('<head>', () => '<head><script>' + bridge + '</script>'));
  }
  const type = mime[extname(file).slice(1)] ?? 'application/octet-stream';
  lines.push('if (path == ' + JSON.stringify('/' + file) + ') {',
    'type = "' + type + '"; data.reserve(' + bytes.length + ');');
  // Keep each literal under MSVC's limit and preserve embedded zeroes in fonts and wasm.
  for (let i = 0; i < bytes.length; i += 4000) {
    const part = bytes.subarray(i, i + 4000).toString('latin1');
    const escaped = part.replace(/[^ -~]|["\\?]/g, c => '\\' + c.charCodeAt(0).toString(8).padStart(3, '0'));
    lines.push('data.append("' + escaped + '", ' + part.length + ');');
  }
  lines.push('return data;', '}');
}
lines.push('return {};', '}', '}');
writeFileSync(output, lines.join('\n'));
