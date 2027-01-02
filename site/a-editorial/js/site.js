// Shared by both pages: the retracting bar, the forum links, the switcher.
import { FORUM_URL, DOWNLOADS_REPO } from './releases.js';

document.documentElement.classList.add('js');
for (const a of document.querySelectorAll('a[data-forum]')) a.href = FORUM_URL;
for (const a of document.querySelectorAll('a[data-releases]')) a.href = `https://github.com/${DOWNLOADS_REPO}/releases`;

// The bar slides away when the page scrolls down and comes back when it scrolls up.
const bar = document.querySelector('.bar');
if (bar) {
  let last = window.scrollY;
  addEventListener('scroll', () => {
    const y = window.scrollY;
    if (Math.abs(y - last) < 8) return;
    bar.classList.toggle('is-away', y > last && y > 240);
    last = y;
  }, { passive: true });
}

// Switcher: the tabs show one panel at a time. Without script every panel shows.
for (const list of document.querySelectorAll('[role="tablist"]')) {
  const tabs = [...list.querySelectorAll('[role="tab"]')];
  const show = (tab, focus) => {
    for (const t of tabs) {
      const on = t === tab;
      t.setAttribute('aria-selected', on);
      t.tabIndex = on ? 0 : -1;
      document.getElementById(t.getAttribute('aria-controls')).hidden = !on;
    }
    if (focus) tab.focus({ preventScroll: true });
  };
  list.addEventListener('click', (e) => { const t = e.target.closest('[role="tab"]'); if (t) show(t); });
  list.addEventListener('keydown', (e) => {
    const i = tabs.indexOf(document.activeElement);
    if (i < 0) return;
    const step = { ArrowRight: 1, ArrowLeft: -1 }[e.key];
    if (step) { e.preventDefault(); show(tabs[(i + step + tabs.length) % tabs.length], true); }
  });
  show(tabs[0]);
}
