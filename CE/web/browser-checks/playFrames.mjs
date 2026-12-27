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

// The first frame after mounting can already be well into the fade. Capture
// the element as it appears, then every frame through the return to full opacity.
export async function opacityRun(page, selector, threshold, act) {
  const run = await page.evaluateHandle(({ sel, threshold }) => {
    const values = [];
    const mounting = new MutationObserver(start);
    function start() {
      const el = document.querySelector(sel);
      if (!el) return;
      mounting.disconnect();
      let dimmed = false;
      const sample = () => {
        const opacity = Number(getComputedStyle(el).opacity);
        values.push(opacity);
        if (opacity < threshold) dimmed = true;
        if (!dimmed || opacity <= 0.95) requestAnimationFrame(sample);
      };
      sample();
    }
    mounting.observe(document.body, { childList: true, subtree: true });
    start();
    return values;
  }, { sel: selector, threshold });
  try {
    await act();
    await page.waitForFunction(({ run, threshold }) => Math.min(...run) < threshold && run.at(-1) > 0.95, { run, threshold });
    return await run.jsonValue();
  } finally {
    await run.dispose();
  }
}
