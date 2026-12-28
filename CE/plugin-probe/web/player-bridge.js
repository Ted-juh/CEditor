// Adapter for the player page's existing event interface, scoped to this web view.
(() => {
  const listeners = new Map();
  let token = 0;
  window.panelReceive = (event, data) => {
    for (const [name, fn] of listeners.values()) if (name === event) fn(data);
  };
  window.__conspire__ = { backend: {
    addEventListener(name, fn) {
      listeners.set(++token, [name, fn]);
      return token;
    },
    removeEventListener(key) { listeners.delete(key); },
    emitEvent(name, data) {
      if (typeof window.standaloneEvent === 'function') {
        window.standaloneEvent(name, JSON.stringify(data ?? {}));
        return;
      }
      if (['playerReady', 'requestParamSync', 'paramChanged', 'paramGesture',
           'triggerRawMidiAction', 'scriptSetting', 'scriptDawState', 'dawCommand', 'hostKey'].includes(name))
        window.panelEvent(name, JSON.stringify(data ?? {}));
    },
  } };
})();
