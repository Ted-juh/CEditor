// hostBridge.js — how the page reaches the program that shows it.
//
// The page sends events to the program and hears events back, through a backend object with
// emitEvent(name, payload), addEventListener(name, callback) -> token and removeEventListener(token),
// and reads what the program told it at start in initialisationData. Every part of the page goes
// through the two functions below, so the page does not care which program it is in.
//
// Every program puts that object at window.__conspire__ (CE/conspire/src/Bridge.cpp).

function host() {
  const w = globalThis.window;
  if (!w) return null;
  return w.__conspire__ ?? null;
}

/** The program's backend, or null in a plain browser and in tests without one. */
export function hostBackend() {
  return host()?.backend ?? null;
}

/** What the program told the page at start, or an empty object. */
export function hostInitialisationData() {
  return host()?.initialisationData ?? {};
}

/** True when the page is inside a program that listens. */
export function isHostAvailable() {
  return !!hostBackend();
}
