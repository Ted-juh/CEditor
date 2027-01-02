// Run from site/e-noir, on an empty local database, with the site on port 8799:
//   rm -rf .wrangler && npx wrangler d1 migrations apply modus-operandi-forum --local
//   npx wrangler pages dev --port 8799 --binding FORUM_MODS=Michael --binding FORUM_APPROVE_FIRST=0 --binding FORUM_JOINS_PER_HOUR=100
//   node test/messages.cjs
// It needs Playwright. Each test wants a fresh database.
const { chromium, devices } = require('playwright');
const B = 'http://localhost:8799';
const ok = (name, cond, extra = '') => console.log(cond ? '  ok  ' : 'FAIL  ', name, extra);
const join = async (b, name) => { const c = await b.newContext({ viewport: { width: 1280, height: 800 } }); const p = await c.newPage();
  p.on('pageerror', (e) => console.log('ERR', e.message));
  await p.goto(B + '/forum/join'); await p.fill('[name=name]', name); await p.fill('[name=password]', 'a-long-test-password'); await p.click('button.solid'); await p.waitForURL(B + '/forum'); return p; };
(async () => {
  const b = await chromium.launch();
  const a = await join(b, 'Anna K'), m = await join(b, 'Mark'), z = await join(b, 'Zed');
  const anon = await (await b.newContext()).newPage();
  await anon.goto(B + '/forum/messages'); ok('messages need a login', anon.url().includes('/forum/login'));
  await a.goto(B + '/forum/account'); await a.fill('[name=about]', 'JU-06A and a GAIA. <i>x</i>'); await a.locator('form:has([name=about]) button').click();
  ok('the about line shows on the member page, as text', a.url().endsWith('/forum/u/Anna%20K') && (await a.locator('.pbody').textContent()).includes('<i>x</i>') && await a.locator('.pbody i').count() === 0);
  await m.goto(B + '/forum/u/Anna%20K'); await m.click('a.btn.solid'); ok('Send a message opens the conversation', m.url().endsWith('/forum/messages/Anna%20K'));
  await m.fill('[name=body]', 'Hi Anna, can you send me your JU-06A panel?\n\n<script>alert(1)</script>'); await m.click('.fform button.solid'); await m.waitForURL(/#end/);
  ok('the message shows for the sender', await m.locator('.fpost.msg.mine').count() === 1 && await m.locator('.pbody script').count() === 0);
  await a.goto(B + '/forum'); ok('the receiver sees 1 new', (await a.locator('.who a.new').textContent()) === 'Messages (1)');
  await a.goto(B + '/forum/messages'); ok('the list shows the conversation as new', await a.locator('.frow.unseen').count() === 1 && (await a.locator('.frow .fm').first().textContent()) === '1 new');
  await a.click('.frow'); ok('the receiver reads it', (await a.locator('.fpost.msg').textContent()).includes('JU-06A panel'));
  await a.goto(B + '/forum'); ok('reading clears the count', (await a.locator('.who a[href="/forum/messages"]').textContent()) === 'Messages');
  await z.goto(B + '/forum/messages/Anna%20K'); ok('a third member sees nothing of it', await z.locator('.fpost.msg').count() === 0);
  await z.goto(B + '/forum/messages/Mark'); ok('nor from the other side', await z.locator('.fpost.msg').count() === 0);
  await z.goto(B + '/forum/messages/Zed'); ok('you cannot write to yourself', (await z.locator('h1').textContent()).includes('No such member'));
  await z.goto(B + '/forum/messages/Nobody'); ok('an unknown name is refused', (await z.locator('h1').textContent()).includes('No such member'));
  await z.goto(B + '/forum/messages/Anna%20K'); await z.fill('[name=body]', 'cheap synths at http://spam.example'); await z.click('.fform button.solid');
  ok('a new member cannot send a link', (await z.locator('.fnote').textContent()).includes('cannot hold links'));
  await a.goto(B + '/forum/messages/Zed'); await a.click('button[value=ignore]');
  ok('ignoring hides the form', await a.locator('.fform').count() === 0);
  await z.fill('[name=body]', 'hello?'); await z.click('.fform button.solid');
  ok('an ignored member cannot write', (await z.locator('.fnote').textContent()).includes('does not take messages from you'));
  await a.click('button[value=hear]'); await z.fill('[name=body]', 'hello again'); await z.click('.fform button.solid'); await z.waitForURL(/#end/);
  ok('after "stop ignoring" they can', await z.locator('.fpost.msg.mine').count() === 1);
  await a.waitForTimeout(500); await a.goto(B + '/forum/messages/Mark'); await a.fill('[name=body]', 'Sure. It is in the Panels and profiles category.'); await a.click('.fform button.solid'); await a.waitForURL(/#end/);
  await a.screenshot({ path: 'shots/forum-messages.png', fullPage: true });
  await a.goto(B + '/forum/messages'); await a.screenshot({ path: 'shots/forum-inbox.png', fullPage: true });
  ok('the list has two conversations', await a.locator('.frow').count() === 2);
  const x = await z.request.post(B + '/forum/messages/Anna%20K', { form: { body: 'x' }, headers: { origin: 'https://evil.example' } });
  ok('a message from another site is refused', x.status() === 403);
  const ph = await (await b.newContext({ ...devices['iPhone 13'] })).newPage();
  await ph.goto(B + '/forum/u/Anna%20K'); ok('no sideways scrolling on a phone', await ph.evaluate(() => document.documentElement.scrollWidth) === 390);
  await b.close();
})();
