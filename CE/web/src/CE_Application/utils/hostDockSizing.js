/** Content-aware sizing for the Hostage editor dock. */

export const HOST_DOCK_TABS = Object.freeze(['sounds', 'zone', 'chain', 'routing', 'params', 'macros']);

const TAB_MINIMUMS = Object.freeze({
  sounds: 360,
  zone: 170,
  // Tall enough for a plug-in's settings and for the arpeggiator, so the dock keeps still while
  // you click from block to block.
  chain: 440,
  routing: 190,
  params: 240,
  macros: 300,
});

const STORAGE_KEY = 'conspire.instrumentHost.dockHeights.v1';

// The dock may take up to three quarters of the workspace: the part editor is where the work
// happens, and a tall window should give it the room rather than the rack list above it. The
// rack keeps a quarter, enough for a few parts and the keyboard.
export function dockHeightBounds(availableHeight = 0) {
  const minimum = 140;
  const maximum = availableHeight > 0
    ? Math.max(minimum, Math.floor(availableHeight * 0.75))
    : 720;
  return { minimum, maximum };
}

export function clampDockHeight(height, availableHeight = 0) {
  const { minimum, maximum } = dockHeightBounds(availableHeight);
  const numeric = Number.isFinite(Number(height)) ? Number(height) : minimum;
  return Math.max(minimum, Math.min(maximum, Math.round(numeric)));
}

// `chromeHeight` is everything of the dock that is not the tab's content: the grip, the tab bar,
// the row that says which part you edit where a tab has one, and the body's padding.
export function preferredDockHeight(tab, contentHeight = 0, availableHeight = 0, chromeHeight = 54) {
  // A scrolling preset list fills its dock; fitting thousands of rows would always maximise it.
  if (tab === 'sounds') return clampDockHeight(TAB_MINIMUMS.sounds, availableHeight);
  const tabMinimum = TAB_MINIMUMS[tab] ?? 200;
  const contentFit = Math.max(0, Number(contentHeight) || 0) + chromeHeight;
  return clampDockHeight(Math.max(tabMinimum, contentFit), availableHeight);
}

export function normaliseDockHeights(value = {}) {
  return Object.fromEntries(HOST_DOCK_TABS.flatMap((tab) => {
    if (value?.[tab] === null || value?.[tab] === undefined || value?.[tab] === '') return [];
    const height = Number(value?.[tab]);
    return Number.isFinite(height) ? [[tab, Math.max(140, Math.min(2400, Math.round(height)))]] : [];
  }));
}

export function restoreDockHeights(storage = globalThis?.localStorage) {
  if (!storage) return {};
  try {
    return normaliseDockHeights(JSON.parse(storage.getItem(STORAGE_KEY) ?? '{}'));
  } catch {
    return {};
  }
}

export function storeDockHeights(value, storage = globalThis?.localStorage) {
  if (!storage) return;
  try {
    storage.setItem(STORAGE_KEY, JSON.stringify(normaliseDockHeights(value)));
  } catch {
    // Resizing still works when storage is unavailable.
  }
}
