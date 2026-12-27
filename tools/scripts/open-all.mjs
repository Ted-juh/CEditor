// node tools/scripts/open-all.mjs — check the working copies of all tracked panels
// and profiles, including moves staged by rename-run before the rename is committed.
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import { fileURLToPath, pathToFileURL } from 'node:url';
import { PANEL_EXTENSIONS } from './rename-survey.mjs';
import { deserializePanel, panelOpenReport } from '../../CE/web/src/CE_Application/stores/panelModel.js';
import { validateLocalProfileSource } from '../../CE/web/src/CE_Application/stores/deviceProfileLocalEngine.js';

const root = fileURLToPath(new URL('../../', import.meta.url));

export function openDocument(kind, file, text) {
  if (kind === 'panel') {
    // The editor's loader calls readPanelDocument (schema and format migrations)
    // before expanding the saved controls. Read its report before the next panel.
    const panel = deserializePanel(text, file);
    const { error, warnings } = panelOpenReport();
    if (!panel) throw new Error(error || 'Panel loader returned no document');
    return warnings;
  }
  const { ok, error, validation } = validateLocalProfileSource(file, text);
  const messages = level => validation.filter(v => v.level === level).map(v => v.path + ': ' + v.message);
  if (!ok) throw new Error(messages('error').join('; ') || error);
  return messages('warning');
}

export function openAll(report = console.log) {
  const files = execFileSync('git', ['ls-files', '-z', '--',
    ...PANEL_EXTENSIONS.map(ext => ':(icase)*' + ext), ':(icase)CE/profiles/*device.json'],
    { cwd: root, encoding: 'utf8' }).split('\0').filter(Boolean);
  const counts = { panel: 0, profile: 0, warnings: 0 };
  const failures = [];
  for (const file of files) {
    const kind = PANEL_EXTENSIONS.includes(file.slice(file.lastIndexOf('.')).toLowerCase()) ? 'panel' : 'profile';
    counts[kind]++;
    try {
      const warnings = openDocument(kind, file, readFileSync(root + file, 'utf8'));
      if (warnings.length) counts.warnings++;
      report(warnings.length ? `WARN ${file}: ${warnings.join('; ')}` : `OK   ${file}`);
    } catch (err) {
      const failure = file + ': ' + err.message;
      failures.push(failure);
      report('FAIL ' + failure);
    }
  }
  for (const kind of ['panel', 'profile']) {
    if (!counts[kind]) {
      failures.push('No tracked ' + kind + ' files found');
      report('FAIL ' + failures.at(-1));
    }
  }
  return { ...counts, failures };
}

if (import.meta.url === pathToFileURL(process.argv[1] ?? '').href) {
  const start = performance.now();
  const { panel, profile, warnings, failures } = openAll();
  console.log(`${panel} panels, ${profile} profiles, ${warnings} with warnings, ${failures.length} failures in ${((performance.now() - start) / 1000).toFixed(1)}s`);
  if (failures.length) process.exitCode = 1;
}
