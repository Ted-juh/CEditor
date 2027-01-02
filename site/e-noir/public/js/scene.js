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

// The clips of the program play by themselves; where the system asks for less motion they wait for a click.
if (matchMedia('(prefers-reduced-motion: reduce)').matches) {
  for (const v of document.querySelectorAll('video')) { v.removeAttribute('autoplay'); v.pause(); v.controls = true; }
}
