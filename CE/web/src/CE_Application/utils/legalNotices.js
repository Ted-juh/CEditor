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

/** The licence, and what it means for a plug-in you export: the program's player is built into it,
    so the export terms follow the edition it was exported from (docs/legal/EXPORT-TERMS.md;
    Michael, 2026-12-29). The wording is a draft until a lawyer has read docs/legal. */
export const LICENCE_NOTICE = {
  title: 'Terms',
  short: 'Pro exports may be sold and show no notice; Free exports say "Made with CONspire" and are non-commercial.',
  detail:
    `${PRODUCT_NAME} is proprietary software: you may use it, not copy or share it (docs/legal/EULA.md). `
    + 'Panels you design are yours. A plug-in you export is your panel plus this program\'s player, '
    + 'which you may pass on inside that plug-in. Exported from Pro, you may give it away or sell it, '
    + 'royalty-free, and it opens with no notice. Exported from Free, you may give it away but not '
    + 'sell it, and it shows "Made with CONspire" each time it opens.',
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
