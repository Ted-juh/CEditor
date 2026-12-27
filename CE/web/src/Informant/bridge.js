/**
 * The page's side of the bridge to INFOrmant's program (CE/informant/src/Main.cpp).
 *
 * The program binds one function, window.informant_call(command, argument), which returns a
 * promise of its answer, and calls window.informantReceive(batch) with incoming MIDI and
 * window.informantState(state) when the ports change. Opened in a plain browser there is no
 * program: `available` is false and the page says so.
 */

export const available = () => typeof window !== 'undefined' && typeof window.informant_call === 'function';

export async function call(command, argument) {
  if (!available()) throw new Error('This page only works inside the INFOrmant program.');
  const answer = await window.informant_call(command, argument ?? null);
  if (answer && typeof answer === 'object' && typeof answer.error === 'string' && answer.error
      && !('ports' in answer)) {
    throw new Error(answer.error);
  }
  return answer;
}

// Install the listener before enqueueing. A short message may finish before the
// bridge acknowledges it, while a request behind a patch dump may wait seconds.
let nextTicket = Date.now();
const waiting = new Map();
export const sendTracked = bytes => tracked('sendTracked', { bytes });
export const playTestNote = () => tracked('testNote', {});

function tracked(command, args) {
  const ticket = ++nextTicket;
  return new Promise((resolve, reject) => {
    waiting.set(ticket, { resolve, reject });
    call(command, { ticket, ...args }).catch(error => {
      waiting.delete(ticket);
      reject(error);
    });
  });
}

/** Hands incoming batches and state changes to the page. Returns a function that stops it. */
export function listen({ onBatch, onState }) {
  window.informantSent = ({ ticket, error, sentAt }) => {
    const request = waiting.get(ticket);
    if (!request) return;
    waiting.delete(ticket);
    if (error) request.reject(new Error(error));
    else request.resolve(sentAt);
  };
  window.informantReceive = (batch) => onBatch?.(batch);
  window.informantState = (state) => onState?.(state);
  return () => {
    delete window.informantSent;
    for (const request of waiting.values()) request.reject(new Error('Monitor closed.'));
    waiting.clear();
    delete window.informantReceive;
    delete window.informantState;
  };
}
