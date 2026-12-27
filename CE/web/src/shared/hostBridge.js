// hostBridge.js — how the page reaches the program that shows it.
//
// The page sends events to the program and hears events back, through a backend object with
// emitEvent(name, payload), addEventListener(name, callback) -> token and removeEventListener(token),
// and reads what the program told it at start in initialisationData. Every part of the page goes
// through the two functions below, so the page does not care which program it is in.
//
// CONspire and the programs after it put that object at window.__conspire__ (CE/conspire/src/
// Bridge.cpp). The programs still built on the old framework put it somewhere else; that one line
// goes when they do (Modus Operandi plan, step 10).

const LEGACY_GLOBAL = '__JUCE__'; // the old programs only: delete with them

function host() {
  const w = globalThis.window;
  if (!w) return null;
  return w.__conspire__ ?? w[LEGACY_GLOBAL] ?? null;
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
