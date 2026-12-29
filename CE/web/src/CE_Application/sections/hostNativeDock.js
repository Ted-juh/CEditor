import { hostBackend, hostInitialisationData } from '../../shared/hostBridge.js';
import { readStoredJson, writeStoredJson } from '../utils/localStorageState.js';

const hoverFlyOutKey = 'hostage.dockHoverFlyOut';
// Reserve native space below global controls only in shells supporting this layout.
export function setNativeDockVisible(visible) {
  hostBackend()?.emitEvent('hostDockVisibility', visible);
}

// "Fly out on hover": a wide editor slides all the way out over the page while the pointer is on
// it, and back once it leaves. Off unless asked for; remembered here, and told to the host.
export function nativeDockHoverFlyOut() {
  return readStoredJson(hoverFlyOutKey, false) === true;
}

export function setNativeDockHoverFlyOut(on) {
  writeStoredJson(hoverFlyOutKey, !!on);
  hostBackend()?.emitEvent('hostDockHoverFlyOut', !!on);
}

export function hostNativeDock(node, onLayout = () => {}) {
  const backend = hostBackend();
  if (!hostInitialisationData().hostDockLayout?.[0] || !backend) return {};
  backend.emitEvent('hostDockHoverFlyOut', nativeDockHoverFlyOut());
  let frame = 0;
  let previousTop = -1;
  const measure = () => {
    cancelAnimationFrame(frame);
    frame = requestAnimationFrame(() => {
      const body = node.querySelector('.rack-workspace, .primary-workspace');
      const top = body ? body.getBoundingClientRect().top / window.innerHeight : 1;
      if (Math.abs(top - previousTop) < 0.0001) return;
      previousTop = top;
      backend.emitEvent('hostDockMetrics', { topFraction: top });
    });
  };
  const listener = backend.addEventListener('hostDockLayout', (layout) => {
    node.style.setProperty('--native-dock-width', `${layout.widthFraction * 100}%`);
    onLayout(layout);
  });
  const resize = new ResizeObserver(measure);
  resize.observe(node);
  const observeChildren = () => {
    for (const child of node.querySelectorAll('.build-content, .build-content > *')) resize.observe(child);
    measure();
  };
  const mutations = new MutationObserver(observeChildren);
  mutations.observe(node, { childList: true, subtree: true });
  observeChildren();
  return { destroy() {
    cancelAnimationFrame(frame);
    mutations.disconnect();
    resize.disconnect();
    backend.removeEventListener(listener);
  } };
}
