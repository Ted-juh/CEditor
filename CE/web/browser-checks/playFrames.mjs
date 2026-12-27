// With Playwright's clock installed, arm a frame sampler before the action. Time
// spent delivering input or mounting Preview must not consume the animation.
export async function playFrames(page, startFrames, ids, ms, act = () => {}) {
  return withPausedClock(page, async () => {
    await startFrames(ids, ms);
    await act();
    // Include the first frame at or beyond the requested duration.
    await page.clock.runFor(ms + 16);
    return await page.evaluate(() => window.__frames);
  });
}

// Capture the mount itself, then every frame. Stop on elapsed page time even
// when the effect never starts or never settles. Assertions own the thresholds.
export async function opacityRun(page, selector, duration, act) {
  const run = await page.evaluateHandle(({ selector, duration }) => {
    const values = [];
    const mounting = new MutationObserver(start);
    let frame;
    let timer;
    let resolve;
    const result = new Promise(done => { resolve = done; });
    function stop() {
      mounting.disconnect();
      cancelAnimationFrame(frame);
      clearTimeout(timer);
      resolve(values);
    }
    function start() {
      const el = document.querySelector(selector);
      if (!el) return;
      mounting.disconnect();
      const sample = () => {
        values.push(Number(getComputedStyle(el).opacity));
        frame = requestAnimationFrame(sample);
      };
      sample();
    }
    mounting.observe(document.body, { childList: true, subtree: true });
    start();
    // Allow the action to reach the page before counting the effect and its
    // final frame. Also bound recording if the action stalls or fails.
    timer = setTimeout(stop, 10000);
    return { result, stop, acted() {
      clearTimeout(timer);
      timer = setTimeout(stop, duration + 160);
    } };
  }, { selector, duration });
  try {
    await act();
    return await run.evaluate(r => { r.acted(); return r.result; });
  } finally {
    await run.evaluate(r => r.stop());
    await run.dispose();
  }
}

// A short scripted Look Here can finish between two timer samples under load.
// Observe the real CSS starts from Preview mount through the full sample window.
// A delayed animation cancelled before it starts must not count as played.
export async function attentionRun(page, kit, ids, sample) {
  const controls = [ids.Pulse, ids.Breathe, ids.LookHere];
  const watch = await page.evaluateHandle((controls) => {
    const seen = new Set();
    const moved = new Map();
    function measure(control, name) {
      const id = control.dataset.controlId;
      // Only the whole control counts. Pulse scales it, Breathe fades it,
      // and Look Here lifts it. Check the rendered effect, not just its name.
      const animation = control.getAnimations().find(a => a.animationName?.startsWith('ce-kf-') && (!name || a.animationName === name));
      if (animation && !moved.has(id)) {
        const { duration, delay } = animation.effect.getTiming();
        const original = animation.currentTime;
        animation.pause();
        try {
          const values = [];
          for (let step = 0; step <= 10; step++) {
            animation.currentTime = delay + duration * step / 10;
            const box = control.getBoundingClientRect();
            values.push(id === controls[0] ? box.width : id === controls[1]
              ? Number(getComputedStyle(control).opacity) : box.top);
          }
          if (Math.max(...values) - Math.min(...values) > 0.01) moved.set(id, animation.animationName);
        } finally {
          animation.currentTime = original;
          animation.play();
        }
      }
    }
    // The short, scripted lift can already be gone when Chromium delivers
    // animationstart. Measure on style application, still requiring a real
    // start for the same name below.
    const lift = new MutationObserver(records => {
      for (const { target } of records) {
        if (target.dataset.controlId !== controls[2] || !target.matches('.preview-surface [data-control-id]')) continue;
        measure(target);
        if (moved.has(controls[2])) return lift.disconnect();
      }
    });
    lift.observe(document, { subtree: true, attributeFilter: ['style'] });
    let finish;
    const allStarted = new Promise(resolve => { finish = resolve; });
    function start(event) {
      const control = event.target;
      const id = control.dataset.controlId;
      if (!controls.includes(id) || !control.matches('.preview-surface [data-control-id]') ||
          !event.animationName.startsWith('ce-kf-') || event.pseudoElement) return;
      seen.add(id);
      if (moved.get(id) !== event.animationName) {
        moved.delete(id);
        measure(control, event.animationName);
      }
      if (controls.every(key => seen.has(key))) finish();
    }
    document.addEventListener('animationstart', start, true);
    return {
      // A cold panel script can start late at 4× CPU throttling. Allow time
      // for startup only if a start is still missing after sampling.
      async missing() {
        let timer;
        try {
          await Promise.race([allStarted, new Promise(resolve => { timer = setTimeout(resolve, 10000); })]);
          return { missing: controls.filter(id => !seen.has(id)), still: controls.filter(id => !moved.has(id)) };
        } finally {
          clearTimeout(timer);
        }
      },
      stop() {
        lift.disconnect();
        document.removeEventListener('animationstart', start, true);
      },
    };
  }, controls);
  try {
    await kit.preview(true);
    const attention = await sample(controls, 5200, 100);
    return { attention, ...await watch.evaluate(w => w.missing()) };
  } finally {
    await watch.evaluate(w => w.stop());
    await watch.dispose();
  }
}

// Mount with time paused so the driver's Preview click cannot consume the
// first drawing pass. Advance both the Demo and the timer reading its values.
export async function sampleDemo(kit, sample, ids, ms, interval = 40) {
  const { page } = kit;
  return withPausedClock(page, async () => {
    await kit.preview(true);
    await page.clock.runFor(300);
    await kit.forgetSent();
    const recording = sample(ids, ms, interval);
    // The timer resolves on its first tick at or beyond ms.
    await page.clock.runFor(Math.ceil(ms / interval) * interval);
    return await recording;
  });
}

// Record from the first Preview frame. Starting the sampler before mounting
// preserves the cold pads and the first stroke of a curve on a busy page.
export function sampleFromMount(kit, sample, ids, ms) {
  return sampleOnClock(kit.page, sample, ids, ms, { act: () => kit.preview(true) });
}

// Playwright installs the clock for the whole context. Even after resume,
// Event.timeStamp still uses that clock instead of the CDP input timestamps.
const clocked = new WeakSet();

export async function installPageClock(page) {
  const context = page.context();
  if (clocked.has(context)) throw new Error('Page clock already installed');
  await page.clock.install();
  clocked.add(context);
}

export function requireRealClock(page) {
  if (clocked.has(page.context())) {
    throw new Error('Run pointer gestures before installPageClock, even if the clock has resumed');
  }
}

async function withPausedClock(page, record) {
  if (!clocked.has(page.context())) throw new Error('Call installPageClock before sampling');
  await page.clock.pauseAt(await page.evaluate(() => Date.now() + 1000));
  try {
    return await record();
  } finally {
    await page.clock.resume();
  }
}

// Arm the sampler before the action. A longer observation must not repeat it.
export function sampleOnClock(page, sample, ids, ms, { act, seen } = {}) {
  return withPausedClock(page, async () => {
    const read = async (controls, duration, interval) => {
      const recording = sample(controls, duration, interval);
      if (act) {
        await act();
        act = undefined;
      }
      await page.clock.runFor(duration + 16);
      return recording;
    };
    return sampleUntil(read, ids, ms, seen);
  });
}

// Read one window unless the check explicitly asks to wait for an event.
// Keep the original bound of five windows for sparse events.
export async function sampleUntil(read, ids, ms, seen) {
  const runs = await read(ids, ms, 16);
  for (let more = 0; more < 4 && seen && !seen(runs); more += 1) {
    const next = await read(ids, ms, 16);
    next.forEach((run, i) => runs[i].push(...run));
  }
  return runs;
}
