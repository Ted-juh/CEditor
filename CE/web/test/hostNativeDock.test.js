import test from 'node:test';
import assert from 'node:assert/strict';
import { hostNativeDock, setNativeDockVisible, setNativeDockHoverFlyOut } from '../src/CE_Application/sections/hostNativeDock.js';

test('native dock measures below global controls, reserves width and disconnects', () => {
  const original = Object.fromEntries(['window', 'ResizeObserver', 'MutationObserver',
    'requestAnimationFrame', 'cancelAnimationFrame'].map(key => [key, globalThis[key]]));
  let callback, frame, top = 180, bodyPresent = true, removed;
  let disconnected = 0;
  const events = [], styles = [], layouts = [];
  globalThis.window = { innerHeight: 900, __conspire__: {
    initialisationData: { hostDockLayout: [true] }, backend: {
      addEventListener(name, fn) { assert.equal(name, 'hostDockLayout'); callback = fn; return 7; },
      removeEventListener(id) { removed = id; },
      emitEvent(name, data) { events.push([name, data]); },
    },
  } };
  const observers = [];
  globalThis.ResizeObserver = globalThis.MutationObserver = class {
    constructor(fn) { observers.push(fn); }
    observe() {}
    disconnect() { disconnected++; }
  };
  globalThis.requestAnimationFrame = fn => { frame = fn; return 1; };
  globalThis.cancelAnimationFrame = () => {};
  try {
    const action = hostNativeDock({
      querySelector: () => bodyPresent ? { getBoundingClientRect: () => ({ top }) } : null,
      querySelectorAll: () => [],
      style: { setProperty: (...args) => styles.push(args) },
    }, layout => layouts.push(layout));
    frame();
    assert.deepEqual(events, [['hostDockHoverFlyOut', false], ['hostDockMetrics', { topFraction: 0.2 }]],
      'the host hears the stored hover option (off unless asked for) as the dock starts');
    callback({ widthFraction: 0.4 });
    assert.deepEqual(styles, [['--native-dock-width', '40%']]);
    observers[0](); frame();
    assert.equal(events.length, 2, 'unchanged measurements must not cause layout loops');
    top = 270; observers[0](); frame();
    assert.equal(events.at(-1)[1].topFraction, 0.3);
    bodyPresent = false; observers[1](); frame();
    assert.equal(events.at(-1)[1].topFraction, 1, 'no rack body hides the native pane');
    setNativeDockVisible(false);
    assert.deepEqual(events.at(-1), ['hostDockVisibility', false]);
    callback({ widthFraction: 0, visible: false });
    assert.deepEqual(layouts.at(-1), { widthFraction: 0, visible: false });
    setNativeDockVisible(true);
    assert.deepEqual(events.at(-1), ['hostDockVisibility', true]);
    setNativeDockHoverFlyOut(true);
    assert.deepEqual(events.at(-1), ['hostDockHoverFlyOut', true]);
    action.destroy();
    assert.equal(removed, 7);
    assert.equal(disconnected, 2);
    window.__conspire__.initialisationData = {};
    assert.deepEqual(hostNativeDock({}), {}, 'older shells retain their layout');
  } finally {
    for (const [key, value] of Object.entries(original)) {
      if (value === undefined) delete globalThis[key]; else globalThis[key] = value;
    }
  }
});
