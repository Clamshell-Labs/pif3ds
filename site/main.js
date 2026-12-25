// The scroll story and the feature menu. The page reads fine without this file.
const $ = (s) => document.querySelector(s);

// Feature menu: one pane at a time.
const tiles = document.querySelectorAll('.tile');
for (const tile of tiles) {
  tile.onclick = () => {
    for (const t of tiles) {
      t.setAttribute('aria-pressed', t === tile);
      $('#pane-' + t.dataset.pane).hidden = t !== tile;
    }
  };
}

// The 3DS. `v` is how far each part of the story has come, 0 to 1.
const track = $('.track'), stage = $('.stage'), device = $('.device'), canvas = $('.device canvas'), still = $('.still');
const caps = document.querySelectorAll('.cap');
const phone = Math.min(screen.width, screen.height) < 600 && matchMedia('(pointer: coarse)').matches;
const calm = matchMedia('(prefers-reduced-motion: reduce)'), narrow = matchMedia('(max-width: 860px)');
let view = null, frame = 0, tall = 0;

function draw() {
  frame = 0;
  if (phone) return;  // phone.js runs the story there
  const height = Math.max(420, stageHeight());
  if (height !== tall) stage.style.height = height + 'px';
  // Reduced motion: no scrolling story, just the open console.
  if (height !== tall) track.style.height = (calm.matches ? height : height * 6) + 'px';
  tall = height;
  const p = Math.min(1, Math.max(0, (64 - track.getBoundingClientRect().top) / (track.offsetHeight - height || 1)));
  const f = (a, b) => { const x = Math.min(1, Math.max(0, (p - a) / (b - a))); return x * x * (3 - 2 * x); };
  const v = calm.matches ? {open: 1, on: 1, press: 0, title: 1, game: 0, navy: 0, c0: 1, c1: 0, c2: 0, c3: 0} : {
    open: f(.05, .3), on: f(.27, .32),
    press: f(.48, .505) - f(.51, .53),
    title: f(.525, .56), game: f(.74, .77), navy: f(.525, .57) - f(.74, .78),
    c0: 1 - f(.05, .11), c1: f(.27, .32) - f(.49, .525), c2: f(.55, .59) - f(.705, .74), c3: f(.77, .81),
  };
  for (const k of ['navy', 'c0', 'c1', 'c2', 'c3']) stage.style.setProperty('--' + k, v[k].toFixed(3));
  caps.forEach((c, i) => { c.style.visibility = v['c' + i] > .02 ? 'visible' : 'hidden'; });

  const box = stage.getBoundingClientRect(), seen = box.bottom > 0 && box.top < innerHeight;
  if (!view) {
    const n = v.game > .5 ? 4 : v.title > .5 ? 3 : v.on > .5 ? 2 : v.open > .4 ? 1 : 0;
    const src = `art/st${n}.webp`;
    if (still.getAttribute('src') !== src) still.src = src;
    return;
  }
  const w = device.clientWidth, h = device.clientHeight;
  if (!seen || !w || !h) return;
  v.s = Math.min(w / 660, h / 740, 1.2);
  view.size(canvas.clientWidth, h, devicePixelRatio);
  view.draw(v, calm.matches ? .3 : performance.now() / 1000);
  // Draw every screen refresh while the splicer is turning.
  if (!calm.matches && v.on > 0 && v.title < 1) tick();
}
// svh, so a phone's address bar sliding away doesn't resize the 3DS mid-scroll.
const probe = document.body.appendChild(document.createElement('div'));
probe.style.cssText = 'position:absolute;visibility:hidden;width:0;height:100vh;height:100svh;top:0';
const stageHeight = () => probe.offsetHeight - 64 - (narrow.matches ? 57 : 0);
const tick = () => { frame ||= requestAnimationFrame(draw); };

addEventListener('scroll', tick, {passive: true});
addEventListener('resize', tick);
calm.addEventListener('change', () => { tall = 0; tick(); });
draw();
if (phone) {
  stage.classList.add('phone');
  canvas.remove();
  import('./phone.js').then((m) => m.start({track, stage, device, caps, tabs: $('.tabs'), calm})).catch(() => {});  // the still stays
} else import('./viewer.js').then((m) => m.create(canvas)).then((made) => {
  view = made;
  draw();
  stage.dataset.real = '';
}).catch(() => { view = null; });  // no WebGL: the stills stay
