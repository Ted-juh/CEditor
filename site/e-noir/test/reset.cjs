// A new password by mail. The test is the mail service: it listens on port 8798 and the forum is
// told to send there.
// Run from site/e-noir, on an empty local database:
//   rm -rf .wrangler && npx wrangler d1 migrations apply modus-operandi-forum --local
//   npx wrangler pages dev --port 8799 --binding MAIL_API_KEY=test-key --binding "MAIL_FROM=Modus Operandi <forum@example.org>" --binding MAIL_API_URL=http://localhost:8798/emails
//   node test/reset.cjs
const { chromium } = require('playwright');
const http = require('http');
const B = 'http://localhost:8799';
let bad = 0;
const ok = (name, cond, extra = '') => { if (!cond) bad++; console.log(cond ? '  ok  ' : 'FAIL  ', name, extra); };
const PW = 'a-long-test-password', NEW = 'another-long-password';
const mails = [];
const post = http.createServer((req, res) => { let body = ''; req.on('data', (d) => { body += d; }); req.on('end', () => { mails.push({ auth: req.headers.authorization, ...JSON.parse(body) }); res.writeHead(200, { 'content-type': 'application/json' }); res.end('{"id":"1"}'); }); }).listen(8798);
const wait = (ms) => new Promise((r) => setTimeout(r, ms));
(async () => {
  const b = await chromium.launch();
  const open = async () => { const p = await (await b.newContext({ viewport: { width: 1280, height: 800 } })).newPage(); p.on('pageerror', (e) => console.log('ERR', e.message)); return p; };
  const nina = await open();
  await nina.goto(B + '/forum/join'); await nina.fill('[name=name]', 'Nina'); await nina.fill('[name=password]', PW); await nina.fill('[name=email]', 'Nina@Example.org'); await nina.click('button.solid'); await nina.waitForURL(B + '/forum');
  const p = await open();
  const ask = async (address) => { await p.goto(B + '/forum/reset'); await p.fill('[name=email]', address); await p.click('button.solid'); await wait(700); return p.locator('h1').textContent(); };
  await p.goto(B + '/forum/login'); await p.click('a[href="/forum/reset"]');
  ok('the log in page leads to the reset page', p.url() === B + '/forum/reset');
  ok('an unknown address gets the same answer, and no mail', await ask('nobody@example.org') === 'Look at your mail' && mails.length === 0);
  ok('a known address gets the same answer', await ask('nina@example.org') === 'Look at your mail');
  const mail = mails[0] || {};
  const link = /http:\/\/localhost:8799\/forum\/reset\/[0-9a-f]{64}/.exec(mail.text || '')?.[0];
  ok('one mail goes out, to her, from the forum, with the key', mails.length === 1 && mail.to?.[0] === 'nina@example.org' && mail.from === 'Modus Operandi <forum@example.org>' && mail.auth === 'Bearer test-key', JSON.stringify({ ...mail, text: undefined }));
  ok('the mail names the account and holds a link', !!link && mail.text.includes('the account Nina'));
  await p.screenshot({ path: 'shots/forum-reset.png' });
  await ask('nina@example.org'); ok('a second request within ten minutes sends no second mail', mails.length === 1);
  ok('a made-up link does not work', (await p.goto(B + '/forum/reset/' + 'ab'.repeat(32))).status() === 404);
  await p.goto(link); await p.fill('[name=password]', 'short'); await p.click('button.solid');
  ok('a short password is refused', (await p.locator('.fnote').textContent()).includes('10 to 200'));
  await p.fill('[name=password]', NEW); await p.click('button.solid'); await p.waitForURL(B + '/forum');
  ok('setting the password logs in', (await p.locator('.who .me').textContent()) === 'Nina');
  ok('the link works once', (await p.goto(link)).status() === 404);
  await nina.goto(B + '/forum'); ok('her other logins are ended', await nina.locator('.who .me').count() === 0);
  const login = async (pw) => { await nina.goto(B + '/forum/login'); await nina.fill('[name=name]', 'Nina'); await nina.fill('[name=password]', pw); await nina.click('button.solid'); return nina.locator('.who .me').count(); };
  ok('the old password is dead, the new one works', await login(PW) === 0 && await login(NEW) === 1);

  // the address can be changed, with the password
  await nina.goto(B + '/forum/account'); await nina.fill('[name=email]', 'new@example.org'); await nina.fill('[name=confirm]', 'wrong-password-x'); await nina.locator('button', { hasText: 'Save the address' }).click();
  ok('changing the address needs the password', (await nina.locator('.fnote').textContent()).includes('not changed'));
  await nina.fill('[name=confirm]', NEW); await nina.locator('button', { hasText: 'Save the address' }).click(); await nina.waitForURL(B + '/forum/account');
  await ask('nina@example.org'); ok('the old address gets nothing any more', mails.length === 1);
  await ask('new@example.org'); ok('the new address does', mails.length === 2 && mails[1].to[0] === 'new@example.org');
  await p.goto(B + '/forum/reset'); await p.fill('[name=email]', 'new@example.org'); await p.click('button.solid');
  ok('a sixth request in an hour from one connection is refused', (await p.locator('.fnote').textContent()).includes('Too many requests'));
  await b.close(); post.close();
  console.log(bad ? `${bad} FAILED` : 'all passed');
})();
