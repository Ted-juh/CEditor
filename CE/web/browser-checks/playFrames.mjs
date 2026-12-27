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
