import { hostBackend, hostInitialisationData } from '../../shared/hostBridge.js';
// Reserve native space below global controls only in shells supporting this layout.
export function setNativeDockVisible(visible) {
  hostBackend()?.emitEvent('hostDockVisibility', visible);
}

export function hostNativeDock(node, onLayout = () => {}) {
  const backend = hostBackend();
  if (!hostInitialisationData().hostDockLayout?.[0] || !backend) return {};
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
