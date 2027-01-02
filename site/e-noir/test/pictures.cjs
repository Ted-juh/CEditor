// Formatting, pictures in posts, and search.
// Run from site/e-noir, on an empty local database, with the site on port 8799:
//   rm -rf .wrangler && npx wrangler d1 migrations apply modus-operandi-forum --local
//   npx wrangler pages dev --port 8799 --binding FORUM_MODS=Michael --binding FORUM_APPROVE_FIRST=0 --binding FORUM_JOINS_PER_HOUR=100
//   node test/pictures.cjs
const { chromium } = require('playwright');
const fs = require('fs'), path = require('path');
const B = 'http://localhost:8799', D = path.join(__dirname, 'pictures');
let bad = 0;
const ok = (name, cond, extra = '') => { if (!cond) bad++; console.log(cond ? '  ok  ' : 'FAIL  ', name, extra); };
const PW = 'a-long-test-password';
const join = async (b, name) => { const c = await b.newContext({ viewport: { width: 1280, height: 800 } }); const p = await c.newPage(); p.on('pageerror', (e) => console.log('ERR', e.message));
  p.on('console', (m) => { if (m.type() === 'error' && !m.text().includes('status of 4')) console.log('console', m.text().slice(0, 200)); });
  await p.goto(B + '/forum/join'); await p.fill('[name=name]', name); await p.fill('[name=password]', PW); await p.click('button.solid'); await p.waitForURL(B + '/forum'); return p; };
const file = (name, type) => ({ name, mimeType: type, buffer: fs.readFileSync(path.join(D, name)) });
const bytes = async (p, src) => Buffer.from(await (await p.request.get(B + src)).body());
const drawn = (p, sel) => p.locator(sel).evaluateAll((imgs) => Promise.all(imgs.map((i) => i.decode().then(() => [i.naturalWidth, i.naturalHeight], () => [0, 0]))));
(async () => {
  const b = await chromium.launch();
  const mod = await join(b, 'Michael');

  // formatting, and two pictures through the browser
  await mod.goto(B + '/forum/c/conspire/new'); await mod.fill('[name=title]', 'Cutoff knob jumps on the GAIA');
  await mod.fill('[name=body]', 'The **cutoff** knob *jumps* when I turn it.\n\n> Did you set the range?\n> It should be 0 to 127.\n\n- first thing\n- second thing\n\n1. open the panel\n2. turn the knob\n\nSee [the manual](https://example.org/manual) or https://example.org/plain.\n\n**<script>alert(1)</script>** and `**not bold**` and 2 * 3 * 4.');
  await mod.setInputFiles('[name=pictures]', [path.join(D, 'photo-big.jpg'), path.join(D, 'screen.png')]);
  await mod.waitForFunction(() => /ready/.test(document.querySelector('input[type=file]').parentElement.querySelector('small').textContent));
  ok('the page makes a large photo smaller before sending', await mod.evaluate(() => document.querySelector('input[type=file]').files[0].size) < 1000000);
  await mod.click('.fform button.solid'); await mod.waitForURL(/\/forum\/t\/1/);
  const c = (sel) => mod.locator('#p1 .pbody ' + sel).count();
  ok('bold, italic, quote, lists', await c('strong') === 2 && await c('em') === 1 && await c('blockquote') === 1 && await c('ul li') === 2 && await c('ol li') === 2);
  ok('a named link and a bare link', await mod.locator('#p1 .pbody a[href="https://example.org/manual"]').textContent() === 'the manual' && await c('a[href="https://example.org/plain"]') === 1);
  ok('markup stays text where it should', await c('script') === 0 && (await mod.locator('#p1 .pbody code').textContent()) === '**not bold**' && (await mod.locator('#p1 .pbody').textContent()).includes('2 * 3 * 4'));
  const sizes = await drawn(mod, '#p1 .pics img');
  ok('both pictures show', sizes.length === 2 && sizes.every(([w]) => w > 0), JSON.stringify(sizes));
  ok('the photo is at most 1600 wide', Math.max(...sizes.map(([w]) => w)) === 1600);
  const srcs = await mod.locator('#p1 .pics img').evaluateAll((i) => i.map((x) => x.getAttribute('src')));
  ok('no camera data in what is stored', !(await bytes(mod, srcs[0])).includes('TestCamMarker') && !(await bytes(mod, srcs[1])).includes('TestCamMarker'));
  await mod.screenshot({ path: 'shots/forum-formatting.png', fullPage: true });

  // without the page's script: the server takes the camera data out itself
  const send = (files, body = 'More pictures.') => mod.request.post(B + '/forum/t/1', { headers: { origin: B }, multipart: { body, ...Object.fromEntries(files.map((f, i) => ['pictures' + i, f])) } });
  // Playwright wants one key a file; the form's field is "pictures", so build the body by hand.
  const raw = async (files, body = 'More pictures.') => { const fd = new FormData(); fd.set('body', body); for (const f of files) fd.append('pictures', new Blob([f.buffer], { type: f.mimeType }), f.name);
    const cookie = (await mod.context().cookies()).map((k) => `${k.name}=${k.value}`).join('; '); return fetch(B + '/forum/t/1', { method: 'POST', body: fd, headers: { origin: B, cookie }, redirect: 'manual' }); };
  let r = await raw([file('photo-small.jpg', 'image/jpeg'), file('photo.webp', 'image/webp'), file('screen.png', 'image/png')]);
  ok('three raw pictures are taken', r.status === 303, String(r.status));
  await mod.goto(B + '/forum/t/1');
  const raws = await mod.locator('#p2 .pics img').evaluateAll((i) => i.map((x) => x.getAttribute('src')));
  const clean = await Promise.all(raws.map(async (s) => { const x = await bytes(mod, s); return !x.includes('TestCamMarker') && !x.includes('Exif'); }));
  ok('the server took the camera data out of JPEG, WebP and PNG', raws.length === 3 && clean.every(Boolean), JSON.stringify(clean));
  ok('and they still draw', (await drawn(mod, '#p2 .pics img')).every(([w]) => w > 0));
  const head = await mod.request.get(B + raws[0]);
  ok('a picture is served as a picture and nothing else', head.headers()['content-type'] === 'image/jpeg' && head.headers()['x-content-type-options'] === 'nosniff');
  r = await raw([file('not-a-picture.jpg', 'image/jpeg')]); ok('text named .jpg is refused', r.status === 400 && (await r.text()).includes('is not a JPEG, PNG, WebP or GIF'));
  r = await raw([file('photo-big.jpg', 'image/jpeg')]); ok('a large photo sent raw is refused', r.status === 400 && (await r.text()).includes('too large'));
  r = await raw(Array(5).fill(file('screen.png', 'image/png'))); ok('five pictures are refused', r.status === 400 && (await r.text()).includes('can hold 4 pictures'));
  ok('a wrong key finds no picture', (await mod.request.get(B + raws[0].replace(/-[0-9a-f]{16}/, '-0123456789abcdef'))).status() === 404);

  // editing: remove one, add one
  await mod.goto(B + '/forum/p/1/edit'); await mod.locator('.pics.edit input').first().check(); await mod.setInputFiles('[name=pictures]', path.join(D, 'photo-small.jpg'));
  await mod.waitForFunction(() => /ready/.test(document.querySelector('input[type=file]').parentElement.querySelector('small').textContent));
  await mod.click('.fform button.solid'); await mod.waitForURL(/#p1/);
  ok('an edit can remove a picture and add one', await mod.locator('#p1 .pics img').count() === 2 && (await mod.request.get(B + srcs[0])).status() === 404);

  // a new member's picture waits
  const kim = await join(b, 'Kim');
  await kim.goto(B + '/forum/t/1'); await kim.fill('[name=body]', 'Mine does the same, here is my panel with the secretword.'); await kim.setInputFiles('[name=pictures]', path.join(D, 'screen.png')); await kim.click('#reply button.solid'); await kim.waitForLoadState(); if (!/#p3/.test(kim.url())) console.log('kim:', kim.url(), await kim.locator('.fnote').allTextContents());
  ok('a picture in an early post waits for a moderator', await kim.locator('#p3.held').count() === 1);
  await mod.goto(B + '/forum/mod'); ok('the moderator sees the picture in the queue', await mod.locator('#held .pics img').count() === 1);

  // search
  const find = async (p, q) => { await p.goto(B + '/forum/search?q=' + encodeURIComponent(q)); return p.locator('.frow.hit').count(); };
  ok('a word in a post is found', await find(mod, 'jumps') === 1 && await mod.locator('.frow.hit mark').count() >= 1);
  ok('a word in the title finds the first post only', await find(mod, 'GAIA') === 1);
  ok('all the words must be there', await find(mod, 'cutoff jumps') === 1 && await find(mod, 'cutoff banana') === 0);
  ok('capitals do not matter', await find(mod, 'CUTOFF') === 1);
  ok('a waiting post is not found', await find(mod, 'secretword') === 0);
  ok('signs in the words are harmless', await find(mod, "%' OR 1=1 --") === 0 && await find(mod, '<script>') === 1 && await mod.locator('.frow.hit script').count() === 0);
  await find(mod, 'cutoff knob'); await mod.screenshot({ path: 'shots/forum-search.png', fullPage: true });

  // deleting a post takes its pictures along
  await mod.goto(B + '/forum/t/1'); await mod.locator('#p2 .ptools button', { hasText: 'Delete' }).click();
  ok('a deleted post\'s pictures are gone', (await mod.request.get(B + raws[0])).status() === 404);
  await b.close();
  console.log(bad ? `${bad} FAILED` : 'all passed');
})();
