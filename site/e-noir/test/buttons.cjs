// The formatting buttons above a text box.
// Run from site/e-noir, on an empty local database, with the site on port 8799:
//   rm -rf .wrangler && npx wrangler d1 migrations apply modus-operandi-forum --local
//   npx wrangler pages dev --port 8799 --binding FORUM_MODS=Michael
//   node test/buttons.cjs
const { chromium, devices } = require('playwright');
const B = 'http://localhost:8799';
let bad = 0;
const ok = (name, cond, extra = '') => { if (!cond) bad++; console.log(cond ? '  ok  ' : 'FAIL  ', name, extra); };
(async () => {
  const b = await chromium.launch();
  const c = await b.newContext({ viewport: { width: 1280, height: 800 } }); const p = await c.newPage();
  p.on('pageerror', (e) => console.log('ERR', e.message));
  await p.goto(B + '/forum/join'); await p.fill('[name=name]', 'Michael'); await p.fill('[name=password]', 'a-long-test-password'); await p.click('button.solid'); await p.waitForURL(B + '/forum');
  await p.goto(B + '/forum/c/general/new');
  const box = p.locator('textarea[name=body]');
  const press = (kind) => p.click(`.fbuttons button[data-kind=${kind}]`);
  const select = (from, to) => box.evaluate((t, [a, z]) => { t.focus(); t.setSelectionRange(t.value.indexOf(a), t.value.indexOf(z) + z.length); }, [from, to ?? from]);
  const picked = () => box.evaluate((t) => t.value.slice(t.selectionStart, t.selectionEnd));
  ok('eight buttons above the text box, and Preview', await p.locator('.fbuttons button[data-kind]').count() === 8 && await p.locator('.fbuttons .preview').count() === 1);

  await box.fill('The cutoff knob jumps.'); await select('cutoff'); await press('bold');
  ok('Bold wraps the selection, and keeps it selected', await box.inputValue() === 'The **cutoff** knob jumps.' && await picked() === 'cutoff');
  await select('jumps'); await press('italic');
  ok('Italic wraps the selection', await box.inputValue() === 'The **cutoff** knob *jumps*.');
  await select('knob'); await press('code');
  ok('Code wraps the selection', await box.inputValue() === 'The **cutoff** `knob` *jumps*.');
  await box.fill(''); await press('bold');
  ok('with nothing selected, a word to type over', await box.inputValue() === '**bold**' && await picked() === 'bold');
  await p.keyboard.type('loud');
  ok('typing replaces that word', await box.inputValue() === '**loud**');
  await box.fill('see the manual here'); await select('the manual'); await press('link');
  ok('Link selects the address to type over', await box.inputValue() === 'see [the manual](https://) here' && await picked() === 'https://');
  await p.keyboard.type('https://example.org/m');
  ok('and the address goes in', await box.inputValue() === 'see [the manual](https://example.org/m) here');
  await box.fill('Intro.\nfirst\nsecond\nOutro.'); await select('first', 'second'); await press('list');
  ok('List marks the lines and sets them apart', await box.inputValue() === 'Intro.\n\n- first\n- second\n\nOutro.', JSON.stringify(await box.inputValue()));
  await box.fill('one\ntwo\nthree'); await select('one', 'three'); await press('numbers');
  ok('Numbered list counts', await box.inputValue() === '1. one\n2. two\n3. three');
  await box.fill('He said so.'); await select('said'); await press('quote');
  ok('Quote takes the whole line', await box.inputValue() === '> He said so.');
  await box.fill('F0 41 F7'); await select('F0 41 F7'); await press('block');
  ok('Code block wraps in fences', await box.inputValue() === '```\nF0 41 F7\n```');
  await box.fill('shortcut'); await select('shortcut'); await p.keyboard.press('Control+b');
  ok('Ctrl+B is Bold', await box.inputValue() === '**shortcut**');
  await select('shortcut'); await p.keyboard.press('Control+i');
  ok('Ctrl+I is Italic', await box.inputValue() === '***shortcut***');

  // preview
  await box.fill('The **cutoff** jumps.\n\n- one\n- two\n\n<script>alert(1)</script>');
  await p.click('.fbuttons .preview'); await p.waitForSelector('.fpreview strong');
  ok('Preview shows the post as it will look', await p.locator('.fpreview strong').textContent() === 'cutoff' && await p.locator('.fpreview ul li').count() === 2 && await box.isHidden());
  ok('a script in the text stays text in the preview', await p.locator('.fpreview script').count() === 0 && (await p.locator('.fpreview').textContent()).includes('<script>'));
  ok('the formatting buttons rest meanwhile', await p.locator('.fbuttons button[data-kind=bold]').isDisabled());
  await p.screenshot({ path: 'shots/forum-preview.png' });
  await p.click('.fbuttons .preview');
  ok('Write brings the text back unchanged', await box.isVisible() && (await box.inputValue()).startsWith('The **cutoff** jumps.') && await p.locator('.fpreview').isHidden());
  await box.fill(''); await p.click('.fbuttons .preview'); await p.waitForSelector('.fpreview .gone');
  ok('an empty box says so', (await p.locator('.fpreview').textContent()).includes('Nothing to preview'));
  await p.click('.fbuttons .preview');
  const anon = await b.newContext();
  ok('a preview needs a login', (await anon.request.post(B + '/forum/preview', { headers: { origin: B }, form: { body: 'x' } })).status() === 403);
  ok('and comes only from the site\'s own pages', (await p.request.post(B + '/forum/preview', { headers: { origin: 'https://evil.example' }, form: { body: 'x' } })).status() === 403);

  // what the buttons type is what the forum shows
  await box.fill('');
  await p.keyboard.type('The '); await press('bold'); await p.keyboard.type('cutoff'); await p.keyboard.press('ArrowRight'); await p.keyboard.press('ArrowRight'); await p.keyboard.press('ArrowRight'); await p.keyboard.type(' jumps.\n\nsteps\nmore steps');
  await select('steps', 'more steps'); await press('numbers');
  await p.screenshot({ path: 'shots/forum-buttons.png' });
  await p.fill('[name=title]', 'Buttons'); await p.click('.fform button.solid'); await p.waitForURL(/\/forum\/t\/1/);
  ok('the post shows bold and a numbered list', await p.locator('#p1 .pbody strong').textContent() === 'cutoff' && await p.locator('#p1 .pbody ol li').count() === 2);
  ok('the reply box has the buttons too', await p.locator('#reply .fbuttons button[data-kind]').count() === 8);
  const m = await (await b.newContext({ ...devices['iPhone 13'], storageState: await c.storageState() })).newPage();
  await m.goto(B + '/forum/t/1'); await m.waitForSelector('.fbuttons');
  ok('no sideways scrolling on a phone', await m.evaluate(() => document.documentElement.scrollWidth) === 390);
  await b.close();
  console.log(bad ? `${bad} FAILED` : 'all passed');
})();
