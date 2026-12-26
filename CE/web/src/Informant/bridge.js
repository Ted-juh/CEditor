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

/** Hands incoming batches and state changes to the page. Returns a function that stops it. */
export function listen({ onBatch, onState }) {
  window.informantReceive = (batch) => onBatch?.(batch);
  window.informantState = (state) => onState?.(state);
  return () => {
    delete window.informantReceive;
    delete window.informantState;
  };
}
