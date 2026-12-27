import { requireRealClock } from './playFrames.mjs';

// pointerGestures.mjs — a flick that is a flick, and a double-click that is one, however slowly its events
// reach the page.
//
// A flick is 600 px/s over the last 100 ms before the release (utils/gestureEvents.js), measured by
// each event's timeStamp. Sent with page.mouse, an event is stamped when it arrives, and on a busy
// machine moves arrive 50 ms and more apart: the release, where the last move was, then has no
// distance inside the window, and the flick is a drag. knobShowcase failed that way on CI (run
// 48548449184) and four checks failed so with the suite on four workers here. A flick does not
// measure the machine.
//
// So the events go through the DevTools protocol, which takes the time to stamp each one with
// (Input.dispatchMouseEvent's `timestamp`): the page sees them `stepMs` apart, whenever they come.
// Measured 2026-12-10: moves sent 150 ms apart arrived stamped 16 ms apart, as asked.

/**
 * Press at `from`, move to `to` in `steps` even steps `stepMs` apart, and let go there.
 * Points are the page's CSS pixels, as page.mouse takes them.
 */
export async function flick(page, [x0, y0], [x1, y1], { steps = 4, stepMs = 25 } = {}) {
  requireRealClock(page);
  const cdp = await page.context().newCDPSession(page);
  try {
    const base = await page.evaluate(() => (performance.timeOrigin + performance.now()) / 1000);
    const send = (type, x, y, ms, buttons) => cdp.send('Input.dispatchMouseEvent', {
      type, x, y, button: 'left', buttons, clickCount: 1, timestamp: base + ms / 1000,
    });
    await send('mouseMoved', x0, y0, 0, 0);
    await send('mousePressed', x0, y0, 0, 1);
    for (let k = 1; k <= steps; k += 1) await send('mouseMoved', x0 + ((x1 - x0) * k) / steps, y0 + ((y1 - y0) * k) / steps, k * stepMs, 1);
    await send('mouseReleased', x1, y1, steps * stepMs, 0);
  } finally {
    await cdp.detach().catch(() => {});
  }
  // Playwright keeps its own idea of where the mouse is, for the next page.mouse.move's steps.
  await page.mouse.move(x1, y1);
}

/**
 * A double-click at `at`: two presses and releases, the second press `gapMs` after the first by the
 * events' own time stamps, which is how Preview counts one (two presses on a control within 350 ms,
 * PanelPreviewSurface's handlePointerDown). Two page.mouse clicks 90 ms apart reached a busy page
 * more than 350 ms apart (meterShowcase on CI, 2026-12-10), and were two clicks.
 */
export async function doubleClick(page, [x, y], { gapMs = 90 } = {}) {
  requireRealClock(page);
  const cdp = await page.context().newCDPSession(page);
  try {
    const base = await page.evaluate(() => (performance.timeOrigin + performance.now()) / 1000);
    const send = (type, ms, buttons, clickCount) => cdp.send('Input.dispatchMouseEvent', {
      type, x, y, button: type === 'mouseMoved' ? 'none' : 'left', buttons, clickCount, timestamp: base + ms / 1000,
    });
    await send('mouseMoved', 0, 0, 0);
    await send('mousePressed', 0, 1, 1);
    await send('mouseReleased', 30, 0, 1);
    await send('mousePressed', gapMs, 1, 2);
    await send('mouseReleased', gapMs + 30, 0, 2);
  } finally {
    await cdp.detach().catch(() => {});
  }
  await page.mouse.move(x, y);
}
