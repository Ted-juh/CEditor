// Run from site/e-noir, on an empty local database, with the site on port 8799:
//   rm -rf .wrangler && npx wrangler d1 migrations apply modus-operandi-forum --local
//   npx wrangler pages dev --port 8799 --binding FORUM_MODS=Michael --binding FORUM_APPROVE_FIRST=0 --binding FORUM_JOINS_PER_HOUR=100
//   node test/posting.cjs
// It needs Playwright. Each test wants a fresh database.
const { chromium, devices } = require('playwright');
const B = 'http://localhost:8799';
const ok = (name, cond, extra = '') => console.log(cond ? '  ok  ' : 'FAIL  ', name, extra);
(async () => {
  const b = await chromium.launch();
  const c1 = await b.newContext({ viewport: { width: 1280, height: 800 } }); const p = await c1.newPage();
  p.on('pageerror', (e) => console.log('ERR', e.message));
  p.on('console', (m) => { if (m.type() === 'error') console.log('console', m.text().slice(0, 160)); });
  await p.goto(B + '/forum'); await p.waitForTimeout(800);
  ok('front page lists 8 categories', await p.locator('.flist').first().locator('li').count() === 8);
  await p.goto(B + '/forum/c/conspire/new');
  ok('a new thread asks a visitor to log in', p.url().includes('/forum/login'));
  await p.goto(B + '/forum/join');
  await p.screenshot({ path: 'shots/forum-join.png' });
  await p.fill('[name=name]', 'Michael'); await p.fill('[name=password]', 'short'); await p.click('button.solid');
  ok('a short password is refused', (await p.locator('.fnote').textContent()).includes('10 characters'));
  await p.fill('[name=password]', 'a-long-test-password'); await p.click('button.solid');
  ok('joining logs in', (await p.locator('.who .me').textContent()).includes('Michael (moderator)'));
  await p.goto(B + '/forum/c/conspire/new');
  await p.fill('[name=title]', 'Exporting a GAIA panel as VST3 <b>bold?</b>');
  await p.fill('[name=body]', 'I built a panel for the GAIA SH-01 and exported it.\n\nThe cutoff knob sends this:\n\n```\nF0 41 10 00 00 41 12 10 00 01 0C 40 23 F7\n```\n\nIs `onPanelLoad` the right place to ask for the current sound? <script>alert(1)</script>');
  await p.click('button.solid'); await p.waitForURL(/\/forum\/t\/\d+/);
  const t = p.url();
  ok('the thread opens', true, t);
  ok('markup in a title is text', await p.locator('h1.ttitle b').count() === 0 && (await p.locator('h1.ttitle').textContent()).includes('<b>bold?</b>'));
  ok('a script in a post is text', await p.locator('.pbody script').count() === 0 && (await p.locator('.pbody').first().textContent()).includes('<script>'));
  ok('a code block is drawn', await p.locator('.pbody pre code').count() === 1 && await p.locator('.pbody p code').count() === 1);
  await p.fill('[name=body]', 'Too fast.'); await p.click('#reply button.solid');
  ok('a second post within 20 s is refused', (await p.locator('.fnote').textContent()).includes('Wait 20 seconds'));

  const c2 = await b.newContext({ viewport: { width: 1280, height: 800 } }); const q = await c2.newPage();
  await q.goto(B + '/forum/join'); await q.fill('[name=name]', 'michael'); await q.fill('[name=password]', 'another-long-password'); await q.click('button.solid');
  ok('a taken name is refused, whatever its capitals', (await q.locator('.fnote').textContent()).includes('taken'));
  await q.fill('[name=name]', 'Synth fan'); await q.fill('[name=password]', 'another-long-password'); await q.click('button.solid');
  await q.goto(t);
  ok('another user sees no Edit on the post', await q.locator('.ptools a', { hasText: 'Edit' }).count() === 0 && await q.locator('.ptools button').count() === 0);
  ok('another user sees no moderator bar', await q.locator('.modbar').count() === 0);
  await q.fill('[name=body]', 'Yes, onPanelLoad works for that.\nI do the same on my JU-06A panel.'); await q.click('#reply button.solid'); await q.waitForURL(/#p\d+/);
  ok('a reply is added', await q.locator('.fpost').count() === 2);
  const r = await q.request.post(B + '/forum/t/1/mod', { form: { act: 'remove' }, headers: { origin: B } });
  ok('a user cannot moderate', r.status() === 403, String(r.status()));
  const x = await q.request.post(B + '/forum/t/1', { form: { body: 'cross-site' }, headers: { origin: 'https://evil.example' } });
  ok('a form from another site is refused', x.status() === 403, String(x.status()));
  const e = await q.request.get(B + '/forum/p/1/edit');
  ok('a user cannot edit someone else\'s post', e.status() === 403, String(e.status()));

  await p.waitForTimeout(21000);
  await p.goto(t); await p.fill('[name=body]', 'Thanks. That solved it.'); await p.click('#reply button.solid'); await p.waitForURL(/#p\d+/);
  await p.locator('.fpost').nth(2).locator('a', { hasText: 'Edit' }).click();
  await p.fill('[name=body]', 'Thanks. That solved it. The panel now shows the sound that is in the synth.'); await p.click('button.solid'); await p.waitForURL(/#p\d+/);
  ok('an edit shows', (await p.locator('.fpost').nth(2).textContent()).includes('edited'));
  await p.click('.modbar button[value=pin]');
  ok('a moderator can pin', (await p.locator('.tmeta').textContent()).includes('Pinned'));
  await p.goto(t); await p.waitForTimeout(600); await p.screenshot({ path: 'shots/forum-thread.png', fullPage: true });
  await p.goto(B + '/forum'); await p.waitForTimeout(600); await p.screenshot({ path: 'shots/forum-home.png', fullPage: true });
  await p.goto(B + '/forum/mod');
  ok('the moderator page lists both people', await p.locator('#people li').count() === 2);
  await p.locator('#people li', { hasText: 'Synth fan' }).locator('button[value=block]').click();
  await q.goto(B + '/forum');
  ok('a blocked user is logged out', await q.locator('.who .me').count() === 0);
  await p.locator('form[action="/forum/logout"] button').click();
  ok('logging out works', await p.locator('.who .me').count() === 0);
  await p.goto(B + '/forum/login'); await p.fill('[name=name]', 'Michael'); await p.fill('[name=password]', 'wrong-password-here'); await p.click('button.solid');
  ok('a wrong password is refused', (await p.locator('.fnote').textContent()).includes('not right'));
  await p.fill('[name=password]', 'a-long-test-password'); await p.click('button.solid');
  ok('the right one logs in', await p.locator('.who .me').count() === 1);
  const m = await (await b.newContext({ ...devices['iPhone 13'] })).newPage();
  await m.goto(t); await m.waitForTimeout(600);
  ok('no sideways scrolling on a phone', await m.evaluate(() => document.documentElement.scrollWidth) === 390);
  await b.close();
})();
