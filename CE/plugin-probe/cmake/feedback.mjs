// Use Vite's own bundler for the player decoder. Only this fixed program is
// evaluated in QuickJS. The panel and device profiles arrive as JSON data.
import { createRequire } from 'node:module';
import { writeFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
const web = new URL('../../web/', import.meta.url);
const require = createRequire(new URL('package.json', web));
const { build } = createRequire(require.resolve('vite/package.json'))('esbuild');
const result = await build({
  absWorkingDir: fileURLToPath(web),
  entryPoints: ['src/CE_Application/closedFeedback.js'],
  metafile: true, format: 'iife', globalName: 'Feedback', bundle: true, minify: true, write: false,
});
const source = result.outputFiles[0].text + '\nFeedback.createFeedback';
const pieces = source.match(/[\s\S]{1,4000}/g).map(s => '    source += ' + JSON.stringify(s).replaceAll('?', '\\?') + ';');
writeFileSync(process.argv[2], [
  '#include <string>', 'namespace baked {', 'std::string feedbackSource() {',
  '    std::string source;', ...pieces, '    return source;', '}', '}', '',
].join('\n'));

// Let CMake track transitive imports of the shared decoder.
const escape = path => path.replaceAll('\\', '/').replaceAll(' ', '\\ ').replaceAll('#', '\\#');
const inputs = Object.keys(result.metafile.inputs).map(file => escape(fileURLToPath(new URL(file, web))));
writeFileSync(process.argv[2] + '.d', escape(process.argv[2]) + ': ' + inputs.join(' ') + '\n');
