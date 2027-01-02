// Shared by both pages: the bar that slides away on the way down, and the forum links.
import { FORUM_URL } from './releases.js';

document.querySelectorAll('a[data-forum]').forEach((a) => { a.href = FORUM_URL; });

const bar = document.querySelector('[data-bar]');
if (bar) {
  let last = window.scrollY;
  window.addEventListener('scroll', () => {
    const y = window.scrollY;
    if (Math.abs(y - last) < 8) return;
    bar.classList.toggle('is-away', y > last && y > 240);
    last = y;
  }, { passive: true });
}
