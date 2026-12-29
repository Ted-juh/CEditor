// legalNotices.js — the things the program has to say about itself, said once: its licence, its
// missing signature, and the third-party code built into it.
//
// Both were claimed in RELEASE-NOTES.md ("the app states this in About and on the Export tab")
// before either existed. About was a `window.alert` with a commit hash in it and the Export tab
// said nothing at all. Writing the words in one module and reading them from both places is what
// makes the claim true and keeps it true.
//
// They belong together because they are the same conversation, in the same order, at the same
// moment: you are about to ship a plugin somebody else will install.

import { PRODUCT_NAME } from '../product.js';

/** The AGPL obligation, which follows an exported plugin because the program's player is built into it. */
export const LICENCE_NOTICE = {
  title: 'AGPL-3.0',
  short: `${PRODUCT_NAME} is AGPL-3.0. Exported plugins carry its player and inherit the obligation.`,
  detail:
    `${PRODUCT_NAME} is licensed under the GNU Affero General Public License v3.0. A plugin you export `
    + 'is built on this program\'s player, so it carries the same licence: if you '
    + 'distribute the plugin, you must make its corresponding source available to whoever receives '
    + 'it. Panels you design are your own work — the obligation is on the built plugin, not on the '
    + '.conspire document.',
};

/** No Authenticode certificate yet. The user's decision was: unsigned now, certificate before 1.0. */
export const SIGNING_NOTICE = {
  title: 'Unsigned',
  short: 'No code-signing certificate yet, so Windows SmartScreen will warn about what you export.',
  detail:
    'There is no Authenticode certificate for this build, so Windows SmartScreen warns about the '
    + `${PRODUCT_NAME} installer and about every plugin exported from it. That is not a sign anything is `
    + 'wrong — it is a sign nothing has been signed. Anyone you send a plugin to will see the same '
    + 'warning and can choose More info → Run anyway. A certificate is planned before 1.0.',
};

/** Third-party code built into the programs and the plug-ins they export, with its licence. Each
    entry's folder under CE/thirdparty holds the licence text and a VENDORED.md saying which release. */
export const THIRD_PARTY = [
  {
    name: 'QuickJS-ng',
    use: 'the JavaScript engine that runs panel scripts',
    licence: 'MIT',
    copyright: 'Copyright (c) 2017-2026 Fabrice Bellard, (c) 2017-2024 Charlie Gordon, '
      + '(c) 2023-2026 Ben Noordhuis, (c) 2023-2026 Saúl Ibarra Corretgé',
    url: 'https://github.com/quickjs-ng/quickjs',
  },
  {
    // Built into the Windows programs and plugins: MSVC links it, MinGW builds carry its DLL.
    name: 'WebView2Loader',
    use: "Microsoft's loader for the web view on Windows",
    licence: 'BSD-style',
    copyright: 'Copyright (C) Microsoft Corporation. All rights reserved',
    url: 'https://developer.microsoft.com/microsoft-edge/webview2/',
  },
];

export const THIRD_PARTY_NOTICE = {
  title: 'Third-party software',
  short: `${PRODUCT_NAME} and the plugins it exports include ${THIRD_PARTY.map((t) => t.name).join(', ')}.`,
  detail: THIRD_PARTY.map((t) => `${t.name} (${t.use}), ${t.licence} licence. ${t.copyright}. ${t.url}`).join('\n'),
};

/** What About shows, assembled from the build stamp plus the notices above. */
export function aboutText(buildInfo = {}) {
  return [
    PRODUCT_NAME,
    '',
    `Version ${buildInfo.version ?? '0.0.0'} — build ${buildInfo.sha ?? 'unknown'} (${buildInfo.branch ?? 'unknown'})`,
    `Built ${buildInfo.time ?? 'unknown'}`,
    '',
    `${LICENCE_NOTICE.title} — ${LICENCE_NOTICE.detail}`,
    '',
    `${SIGNING_NOTICE.title} — ${SIGNING_NOTICE.detail}`,
    '',
    `${THIRD_PARTY_NOTICE.title} — ${THIRD_PARTY_NOTICE.detail}`,
  ].join('\n');
}

// Read inert JSON from the built page. Dev and non-browser tests have no generated bundle.
export function webNoticeText(id = 'web-notices') {
  const data = globalThis.document?.getElementById(id)?.textContent;
  return data ? JSON.parse(data) : '';
}
