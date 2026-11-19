// The HoSTage CTRL49 screen preview, in a real browser: the embedded display page
// (tools/ctrl49/Hostage_MultiKnob.lua) runs under wasmoon for every scene, draws something, and
// reports a Lua failure where you can read it instead of leaving a black screen.
//
// Served by the app's own Vite config, because the preview reads the page from tools/ctrl49 and
// that permission lives there. CTRL49_SCREENSHOT=dir/ saves one PNG per scene.
import { createServer } from 'vite';
import { chromium } from 'playwright-core';
import { fileURLToPath } from 'node:url';
import assert from 'node:assert/strict';
import { chromiumLaunchOptions, DEV_SERVER_FIRST_LOAD_MS } from './chromiumLaunch.mjs';

const root = fileURLToPath(new URL('..', import.meta.url));
const server = await createServer({
  configFile: fileURLToPath(new URL('../vite.config.js', import.meta.url)),
  root,
  cacheDir: fileURLToPath(new URL('../node_modules/.vite-ctrl49-screen-check', import.meta.url)),
  optimizeDeps: { entries: ['ctrl49.html'] },
  server: { host: '127.0.0.1', port: 18771, strictPort: true },
  logLevel: 'error',
});
await server.listen();
const browser = await chromium.launch(chromiumLaunchOptions({ channel: 'msedge' }));

try {
  const page = await browser.newPage({viewport:{width:1400,height:950}});
  const errors = [];
  page.on('pageerror',e=>errors.push(e.message));
  await page.goto('http://127.0.0.1:18771/host.html');
  await page.getByRole('button',{name:'Controller',exact:true}).click();
  await page.getByRole('button',{name:'Manage pages'}).click();
  const manager = page.getByRole('region',{name:'Manage pages'});
  await manager.getByRole('button',{name:'B · Rack'}).click();
  await manager.getByRole('button',{name:'Move Master EQ up'}).click();
  assert.deepEqual(await manager.locator('tbody tr td:nth-child(2)').allTextContents(),['RackMain','BrowseBrowse','Master EQ','Mixer','Chain']);
  await manager.getByRole('checkbox',{name:'Include Master EQ in Page Left and Right'}).uncheck();
  await manager.getByRole('button',{name:'Edit shortcuts'}).click();
  await manager.getByRole('button',{name:'Next shortcut bank'}).click();
  await manager.getByLabel('Shortcut 0',{exact:true}).selectOption('eq');
  await manager.getByRole('button',{name:'Done'}).click();
  await page.getByRole('button',{name:'Manage pages'}).click();
  await manager.getByRole('button',{name:'B · Rack'}).click();
  assert.match(await manager.locator('tr').filter({hasText:'Master EQ'}).innerText(),/Bank 2 · 0/);
  assert.equal(await manager.getByRole('checkbox',{name:'Include Master EQ in Page Left and Right'}).isChecked(),false);
  await manager.getByRole('button',{name:'D · Tools'}).click();
  assert.equal(await manager.getByRole('row').filter({hasText:'Help'}).count(),0);
  await manager.getByRole('button',{name:'A · Controls'}).click();
  await manager.getByRole('button',{name:'+ Surface page'}).click();
  await manager.getByText('Panel layout',{exact:true}).first().click();
  await manager.getByRole('button',{name:'Edit layout',exact:true}).first().click();
  await manager.getByRole('button',{name:'Add control',exact:true}).click();
  await manager.getByRole('button',{name:'Save layout',exact:true}).click();
  assert.deepEqual(errors,[]);
  await manager.getByRole('button',{name:'Preview layout',exact:true}).waitFor();
  await manager.getByRole('button',{name:'+ ADSR page'}).click();
  const envelope=manager.getByRole('button',{name:/^Remove ADSR/}).last();
  await envelope.click();
  await manager.getByRole('button',{name:'Cancel',exact:true}).click();
  await envelope.click();
  await manager.getByRole('button',{name:/^Remove .*\?$/}).click();
  await manager.getByLabel('Rename ADSR',{exact:true}).waitFor({state:'detached'});
  await page.evaluate(async()=>{
    const {hostState}=await import('/src/CE_Application/stores/instrumentHost.js');
    hostState.update(state=>({...state,rack:{...state.rack,
      parts:['first','second'].map(partId=>({partId,pluginName:'TyrellN6',pluginCeId:'tyrell'})),
      shortcutBanks:['first','second'].map((partId,i)=>({partId,index:i+2,name:'TyrellN6',customName:''}))}}));
  });
  if(await manager.getByRole('button',{name:'Edit shortcuts'}).getAttribute('aria-pressed')!=='true')
    await manager.getByRole('button',{name:'Edit shortcuts'}).click();
  const selector=manager.getByLabel('Part bank',{exact:true});
  await selector.selectOption({label:'Part 02 · TyrellN6 (Bank 4)'});
  assert.equal(await manager.getByLabel('Bank name',{exact:true}).inputValue(),'TyrellN6');
  assert.equal(await selector.getByRole('option',{name:'Select bank'}).count(),0);
  await manager.getByLabel('Bank name',{exact:true}).fill('Tyrell Lead');
  await manager.getByLabel('Bank name',{exact:true}).press('Tab');
  assert.equal(await selector.locator('option:checked').textContent(),'Part 02 · Tyrell Lead (Bank 4)');
  assert.deepEqual(errors,[]);
  console.log('Page manager: ordering, sequence inclusion and banked shortcut editing passed.');
} finally {await browser.close(); await server.close();}
