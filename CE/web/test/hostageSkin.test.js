import test from 'node:test';
import assert from 'node:assert/strict';
import {palettes,skinStyle,contrastIssues,contrast,filledText} from '../src/CE_Application/utils/hostageSkin.js';
import names from '../../../tools/ctrl49/live_skin_names.json' with {type:'json'};
test('the swatches keep every existing controller skin ID and all sixteen roles', () => {
  assert.deepEqual(palettes.map(p=>p.name),names);
  for (const p of palettes) {
    for (const role of 'bg card raised text label dim foot bar grid gridS primary on loud warn keyW keyB'.split(' '))
      assert.match(p[role],/^#[a-f0-9]{6}$/i);
    assert.ok(contrast(filledText(p,'on'),p.on) >= Math.min(contrast(p.bg,p.on), contrast(p.text,p.on)));
    assert.ok(Array.isArray(contrastIssues(p)));
  }
});
test('program and Stage apply independent token sets while Classic preserves its defaults', () => {
  assert.equal(skinStyle(0),'');
  assert.match(skinStyle(6),/--host-bg:#0F1424/);
  assert.match(skinStyle(7,true),/--stage-bg:/);
  assert.doesNotMatch(skinStyle(4,true),/--host-bg:/);
});
