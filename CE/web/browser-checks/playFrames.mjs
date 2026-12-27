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
