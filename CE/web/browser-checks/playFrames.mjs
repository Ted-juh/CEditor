// With Playwright's clock installed, arm a frame sampler before the action. Time
// spent delivering input or mounting Preview must not consume the animation.
export async function playFrames(page, startFrames, ids, ms, act = () => {}) {
  await page.clock.pauseAt(await page.evaluate(() => Date.now() + 1000));
  try {
    await startFrames(ids, ms);
    await act();
    // Include the first frame at or beyond the requested duration.
    await page.clock.runFor(ms + 16);
    return await page.evaluate(() => window.__frames);
  } finally {
    await page.clock.resume();
  }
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
    let finish;
    const allStarted = new Promise(resolve => { finish = resolve; });
    function start(event) {
      if (!event.animationName.startsWith('ce-kf-') || event.target.closest('.frm, .children-clip')) return;
      const control = event.target.closest('.preview-surface [data-control-id]');
      if (control) {
        seen.add(control.dataset.controlId);
        if (controls.every(id => seen.has(id))) finish();
      }
    }
    document.addEventListener('animationstart', start, true);
    return {
      // A cold panel script can start late at 4× CPU throttling. Allow time
      // for startup only if a start is still missing after sampling.
      async missing() {
        let timer;
        try {
          await Promise.race([allStarted, new Promise(resolve => { timer = setTimeout(resolve, 10000); })]);
          return controls.filter(id => !seen.has(id));
        } finally {
          clearTimeout(timer);
        }
      },
      stop: () => document.removeEventListener('animationstart', start, true),
    };
  }, controls);
  try {
    await kit.preview(true);
    const attention = await sample(controls, 5200, 100);
    return { attention, missing: await watch.evaluate(w => w.missing()) };
  } finally {
    await watch.evaluate(w => w.stop());
    await watch.dispose();
  }
}

// Mount with time paused so the driver's Preview click cannot consume the
// first drawing pass. Advance both the Demo and the timer reading its values.
export async function sampleDemo(kit, sample, ids, ms) {
  const { page } = kit;
  const interval = 40;
  await page.clock.pauseAt(await page.evaluate(() => Date.now() + 1000));
  try {
    await kit.preview(true);
    await page.clock.runFor(300);
    await kit.forgetSent();
    const recording = sample(ids, ms, interval);
    // The timer resolves on its first tick at or beyond ms.
    await page.clock.runFor(Math.ceil(ms / interval) * interval);
    return await recording;
  } finally {
    await page.clock.resume();
  }
}
