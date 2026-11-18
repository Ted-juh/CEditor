import test from 'node:test';
import assert from 'node:assert/strict';
import { paletteResults } from '../src/CE_Application/utils/hostCommandPalette.js';

const state = {
  rack: { focusedPartId: 'second', parts: [{ partId:'second', name:'Tyrell Lead' }] },
  editHistory: {canUndo:true, undoLabel:'Move part'}, stageLocked:false,
  instruments: [{name:'TyrellN6', ceId:'tyrell', vendor:'u-he'}],
  performance: {setlist:{items:[{itemId:'one', name:'Intro'}]}}
};
const matching = (query, locked = false) => paletteResults(query, {...state, stageLocked:locked}, []);
test('numeric commands act on the focused part and enforce host limits', () => {
  assert.deepEqual(matching('transpose +12')[0].args,['second',{transpose:12}]);
  assert.equal(matching('transpose 61').length,0);
  assert.deepEqual(matching('bpm 96')[0].args,[96]);
  assert.equal(matching('tempo 301').length,0);
});
test('lock filters dynamic search results and permits setlist jumps', () => {
  assert.deepEqual(matching('load Tyrell')[0].args,['second','tyrell']);
  assert.equal(matching('load Tyrell', true).length,0);
  assert.deepEqual(matching('song intro', true)[0].args,[0]);
});
test('blank search puts the last command first', () => {
  assert.equal(paletteResults('',state,[],['part/second'])[0].id,'part/second');
});
