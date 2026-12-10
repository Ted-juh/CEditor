// sharedDevServer.mjs — the dev server runAll.mjs starts for each worker and shares among the checks
// that drive the editor (behaviourKit.mjs takes it from CE_BEHAVIOUR_URL). The app's own Vite config,
// plus one thing: it writes down every file it serves, so that runAll.mjs can ask, after each check,
// which of the editor's files that check had the browser load. That is what --changed selects by
// (checkDeps.mjs): a check that never loaded a file is not run again when only that file changes.
//
// Per check, not per server: a server compiles a module once and keeps it, but every check is a
// browser of its own with nothing cached, so each one asks for every file it uses, and the checks
// on one worker run one after another. GET /__ce_served answers with the files served since it
// was last asked, and forgets them.
//
// With them, the files a Web Worker's script reaches (the font worker's: workers/fontWorker.js and
// what it imports). The kit sees which of its files a check ran code in from the page's coverage,
// and a worker is not the page: a file the page loads without calling into it can be one the worker
// runs. checkDeps.mjs counts these whole.
//
//   node browser-checks/sharedDevServer.mjs <port>
import { existsSync, statSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { createServer } from 'vite';

const root = fileURLToPath(new URL('..', import.meta.url));
const port = Number(process.argv[2]);
const served = new Set();

/** The file behind a request, or null for Vite's own and the dependencies' (package-lock.json covers those). */
async function fileOf(server, url) {
  const clean = decodeURIComponent(url.split('?')[0].split('#')[0]);
  if (clean.startsWith('/node_modules/') || /^\/@(vite|id|react-refresh)\b/.test(clean)) return null;
  if (clean.startsWith('/@fs/')) {
    const file = clean.slice('/@fs'.length);
    return /^\/[A-Za-z]:\//.test(file) ? file.slice(1) : file;
  }
  const module = await server.moduleGraph.getModuleByUrl(url).catch(() => null);
  if (module?.file) return module.file;
  const file = path.join(root, clean.endsWith('/') ? `${clean}index.html` : clean);
  return existsSync(file) && statSync(file).isFile() ? file : null;
}

/** Every file the dev server's module graph has reach from a worker's script, so far. */
function workerFiles(server) {
  const seen = new Set();
  const files = new Set();
  const visit = (module) => {
    if (!module || seen.has(module)) return;
    seen.add(module);
    if (module.file && !module.file.includes('node_modules')) files.add(module.file);
    for (const child of module.importedModules) visit(child);
  };
  for (const module of server.moduleGraph.idToModuleMap.values()) {
    if (/[?&]worker_file\b/.test(module.url ?? '')) visit(module);
  }
  return [...files];
}

const recordServed = {
  name: 'ce-record-served',
  configureServer(server) {
    server.middlewares.use((req, res, next) => {
      if (req.url === '/__ce_served') {
        res.setHeader('content-type', 'application/json');
        res.end(JSON.stringify({ served: [...served], worker: workerFiles(server) }));
        served.clear();
        return;
      }
      const { url } = req;
      res.on('finish', () => {
        fileOf(server, url).then((file) => { if (file && !file.includes('node_modules')) served.add(file); }, () => {});
      });
      next();
    });
  },
};

const server = await createServer({
  root,
  configFile: path.join(root, 'vite.config.js'),
  server: { host: '127.0.0.1', port, strictPort: true },
  plugins: [recordServed],
  logLevel: 'warn',
});
await server.listen();
console.log(`shared dev server on ${port}`);
