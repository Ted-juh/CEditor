// The place behind the first screen changes: a bridge, a bank, a harbour, a petrol station.
const scenes = [...document.querySelectorAll('.scene .sc')];
if (scenes.length > 1 && !matchMedia('(prefers-reduced-motion: reduce)').matches) {
  let at = 0;
  setInterval(() => {
    scenes[at].classList.remove('on');
    at = (at + 1) % scenes.length;
    scenes[at].classList.add('on');
  }, 12000);
}
