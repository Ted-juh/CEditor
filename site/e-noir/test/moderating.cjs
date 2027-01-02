// Run from site/e-noir, on an empty local database, with the site on port 8799:
//   rm -rf .wrangler && npx wrangler d1 migrations apply modus-operandi-forum --local
//   npx wrangler pages dev --port 8799 --binding FORUM_MODS=Michael 
//   node test/moderating.cjs
// It needs Playwright. Each test wants a fresh database.
const { chromium, devices } = require('playwright');
const B = 'http://localhost:8799';
let bad = 0;
const ok = (name, cond, extra = '') => { if (!cond) bad++; console.log(cond ? '  ok  ' : 'FAIL  ', name, extra); };
const PW = 'a-long-test-password';
const fresh = async (b) => { const c = await b.newContext({ viewport: { width: 1280, height: 800 } }); const p = await c.newPage(); p.on('pageerror', (e) => console.log('ERR', e.message)); return p; };
const join = async (b, name) => { const p = await fresh(b); await p.goto(B + '/forum/join'); await p.fill('[name=name]', name); await p.fill('[name=password]', PW); await p.click('button.solid'); await p.waitForURL(B + '/forum'); return p; };
const say = async (p, text) => { await p.fill('[name=body]', text); await p.click('.fform button.solid'); };
(async () => {
  const b = await chromium.launch();
  const mod = await join(b, 'Michael'), nina = await join(b, 'Nina'), anon = await fresh(b);

  // a first post waits
  await nina.goto(B + '/forum/c/general/new'); await nina.fill('[name=title]', 'Hello from Nina'); await say(nina, 'I use a JU-06A with CONspire.'); await nina.waitForURL(/\/forum\/t\/1/);
  ok('a new member sees her first thread as waiting', (await nina.locator('.tmeta').textContent()).includes('Waiting for a moderator') && await nina.locator('.fpost.held').count() === 1);
  ok('a visitor cannot open it', (await anon.goto(B + '/forum/t/1')).status() === 404);
  await anon.goto(B + '/forum'); ok('nor see it listed', !(await anon.locator('main').textContent()).includes('Hello from Nina') && (await anon.locator('.frow .fm').first().textContent()).startsWith('0 '));
  await nina.goto(B + '/forum/messages/Michael'); await say(nina, 'hi');
  ok('a new member cannot start a private conversation', (await nina.locator('.fnote').textContent()).includes('once a moderator has approved'));
  await mod.goto(B + '/forum'); ok('the moderator sees 1 waiting', (await mod.locator('.who a[href="/forum/mod"]').textContent()) === 'Moderate (1)');
  await mod.goto(B + '/forum/mod'); await mod.screenshot({ path: 'shots/forum-waiting.png', fullPage: true });
  await mod.locator('#held button', { hasText: 'Approve' }).click();
  ok('approving empties the queue', await mod.locator('#held').count() === 0 && (await mod.locator('.who a[href="/forum/mod"]').textContent()) === 'Moderate');
  ok('the visitor can read it now', (await anon.goto(B + '/forum/t/1')).status() === 200);
  const c = await nina.request.post(B + '/forum/p/1/approve', { headers: { origin: B } }); ok('a member cannot approve', c.status() === 403);

  // a link by someone with few posts waits; a moderator deletes it from the queue
  await nina.waitForTimeout(21000); await nina.goto(B + '/forum/t/1'); await say(nina, 'My panel is at http://example.org/panel'); await nina.waitForURL(/#p2/);
  ok('a link in an early post waits', await nina.locator('.fpost.held').count() === 1);
  await anon.goto(B + '/forum/t/1'); ok('the visitor does not see it', await anon.locator('.fpost').count() === 1);
  await mod.goto(B + '/forum/mod'); await mod.locator('#held button', { hasText: 'Delete' }).click();
  ok('deleting from the queue returns to it, empty', mod.url() === B + '/forum/mod' && await mod.locator('#held').count() === 0);

  // a second new member: approved on the thread's page; then a report
  const otto = await join(b, 'Otto');
  await otto.goto(B + '/forum/t/1'); await say(otto, 'Buy my presets, very cheap.'); await otto.waitForURL(/#p3/);
  await mod.goto(B + '/forum/t/1'); await mod.locator('#p3 .ok').click();
  await anon.goto(B + '/forum/t/1'); ok('a reply approved on the thread shows', await anon.locator('.fpost').count() === 2);
  await anon.goto(B + '/forum'); ok('and counts as a reply', (await anon.locator('#p0, .flist').last().textContent()).includes('1 reply'));
  await nina.goto(B + '/forum/t/1'); await nina.locator('#p3 a', { hasText: 'Report' }).click(); await nina.fill('[name=reason]', 'This is an advert.'); await nina.click('button.solid');
  ok('reporting a post is confirmed', (await nina.locator('h1').textContent()) === 'Reported');
  await otto.waitForTimeout(21000); await otto.goto(B + '/forum/messages/Nina'); await say(otto, 'Cheap presets, write me back.'); await otto.waitForURL(/#end/);
  await nina.goto(B + '/forum/messages/Otto'); await nina.locator('.fpost.msg a', { hasText: 'Report' }).click(); await nina.click('button.solid');
  const other = await otto.request.get(B + '/forum/report/message/1'); ok('only the receiver can report a message', other.status() === 404);
  await mod.goto(B + '/forum/mod');
  ok('the moderator sees both reports, with the message', await mod.locator('#reported .mitem').count() === 2 && (await mod.locator('#reported').textContent()).includes('write me back') && (await mod.locator('#reported').textContent()).includes('This is an advert.'));
  await mod.screenshot({ path: 'shots/forum-moderate.png', fullPage: true });
  const ph = await (await b.newContext({ ...devices['iPhone 13'], storageState: await mod.context().storageState() })).newPage();
  await ph.goto(B + '/forum/mod'); ok('no sideways scrolling on a phone', await ph.evaluate(() => document.documentElement.scrollWidth) === 390);

  // everything by one person, gone
  await mod.locator('#reported a', { hasText: 'Remove everything by Otto' }).first().click();
  ok('it asks first, with the counts', (await mod.locator('.plead').textContent()).includes('1 post') && (await mod.locator('.plead').textContent()).includes('1 private message'));
  await mod.click('button.solid');
  ok('the reports are settled', await mod.locator('#reported').count() === 0);
  await anon.goto(B + '/forum/t/1'); ok('his post reads as removed', (await anon.locator('#p3').textContent()).includes('This post was removed'));
  await otto.goto(B + '/forum'); ok('he is logged out', await otto.locator('.who .me').count() === 0);
  await nina.goto(B + '/forum/messages/Otto'); ok('his message is gone', await nina.locator('.fpost.msg').count() === 0);
  const w = await mod.request.post(B + '/forum/mod/wipe/1', { headers: { origin: B } }); ok('a moderator cannot be removed this way', w.status() === 404);

  // limits
  await anon.goto(B + '/forum/join'); await anon.fill('[name=name]', 'Pia'); await anon.fill('[name=password]', PW); await anon.click('button.solid');
  ok('a fourth account in an hour is refused', (await anon.locator('.fnote').textContent()).includes('Too many new accounts'));
  await anon.goto(B + '/forum/login');
  let last = '';
  for (let i = 0; i < 5; i++) { await anon.fill('[name=name]', 'Nina'); await anon.fill('[name=password]', 'wrong-password-' + i); await anon.click('button.solid'); last = await anon.locator('.fnote').textContent(); }
  ok('five wrong passwords lock the name', last.includes('locked for 15 minutes'), last);
  await anon.fill('[name=name]', 'Nina'); await anon.fill('[name=password]', PW); await anon.click('button.solid');
  ok('then the right one is refused too', (await anon.locator('.fnote').textContent()).includes('locked until'));

  // leaving
  await nina.goto(B + '/forum/account'); await nina.fill('[name=leave]', 'not-her-password'); await nina.locator('button', { hasText: 'Delete my account' }).click();
  ok('leaving needs the password', (await nina.locator('.fnote').textContent()).includes('not deleted'));
  await nina.fill('[name=leave]', PW); await nina.locator('button', { hasText: 'Delete my account' }).click(); await nina.waitForURL(B + '/forum');
  ok('leaving logs out', await nina.locator('.who .me').count() === 0);
  await anon.goto(B + '/forum/t/1'); ok('her post stays under "former member"', (await anon.locator('#p1 .by').textContent()) === 'former member #2');
  await anon.goto(B + '/forum/u/Nina'); ok('her page is gone', (await anon.locator('h1').textContent()) === 'No such member');
  await mod.goto(B + '/forum/mod'); ok('and she is off the people list', !(await mod.locator('#people').textContent()).includes('Nina'));
  ok('the privacy page is there', (await anon.goto(B + '/privacy.html')).status() === 200);
  await b.close();
  console.log(bad ? `${bad} FAILED` : 'all passed');
})();
