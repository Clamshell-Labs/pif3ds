// The scroll story on phones. The opening plays from ready-made pictures (art/phone, made by phone-frames.js) and only
// the DNA Splicer, 40 triangles, is drawn live: the full 3D scene (viewer.js) stutters there. Scrolling opens the lid
// and moves the 3DS; screens, words and colours change by themselves with CSS, which costs the page nothing.
const OPENING = 48, W = 845, H = 740;  // the pictures, and their box at size 1
const CLOSED = {x: 461, y: 358, w: 653, h: 378}, OPEN = {x: 422, y: 382, w: 671, h: 650};  // where the 3DS is in them
const BOX = [285, 90, 275, 245];  // the part where the splicer turns: x, y, width, height
const HEAD = 64, LONG = 3;  // the header; how many screens of scrolling the story takes
const make = (tag, props) => Object.assign(document.createElement(tag), props);
const clamp = (x) => Math.min(1, Math.max(0, x)), mix = (a, b, t) => a + (b - a) * t;

// Unpacking a picture takes longer than a screen refresh, so a worker does it, away from the scrolling.
function unpacker() {
  const work = async ({data: url}) => {
    try {
      const picture = await createImageBitmap(await (await fetch(url)).blob());
      postMessage({url, picture}, [picture]);
    } catch (e) { postMessage({url}); }
  };
  const here = async (url) => createImageBitmap(await (await fetch(url)).blob());
  let worker;
  const waiting = {};
  try { worker = new Worker(URL.createObjectURL(new Blob([`onmessage = ${work}`], {type: 'text/javascript'}))); } catch (e) { return here; }
  worker.onmessage = ({data}) => { waiting[data.url](data.picture || here(data.url)); delete waiting[data.url]; };
  worker.onerror = () => { for (const url in waiting) { waiting[url](here(url)); delete waiting[url]; } };
  return (name) => new Promise((done) => {
    const url = new URL(name, location.href).href;
    waiting[url] = done;
    worker.postMessage(url);
  });
}

export async function start({track, stage, device, caps, tabs, calm}) {
  const unpack = unpacker(), frames = [];
  const rig = make('div', {className: 'rig'}), canvas = make('canvas'), ctx = canvas.getContext('2d');
  const file = (n) => `art/phone/${n}.webp`, name = (i) => String(i).padStart(2, '0');
  frames[0] = await unpack(file(name(0)));
  rig.append(canvas);
  device.append(rig);

  // Heights to go by: the smallest and the tallest the page gets as the browser's own bars come and go.
  const probe = (h) => document.body.appendChild(make('div', {style: `position:absolute;visibility:hidden;top:0;width:0;height:100vh;height:${h}`}));
  const sideways = matchMedia('(orientation: landscape)'), small = probe('100svh'), large = probe('100lvh');
  let width = 0, room = 0, full = 0, range = 1, dpr = 1, from = {}, to = {}, last = '', scene = '', turning = 0, splicer = null;
  function layout(again) {
    const w = stage.clientWidth, portrait = !sideways.matches, bar = getComputedStyle(tabs).position === 'fixed' ? tabs.offsetHeight : 0;
    const seen = innerHeight - HEAD - bar;  // bar has the home bar's strip in it
    const before = room + ',' + full;
    if (w !== width || again) {
      room = small.offsetHeight - HEAD - bar;
      full = 0;
      range = small.offsetHeight * LONG;
    }
    // Only ever shrinks: the 3DS must not jump each time the address bar slides away.
    if (!(visualViewport && visualViewport.scale > 1.01)) room = Math.min(room, seen);
    full = Math.max(full, large.offsetHeight - HEAD, seen);
    if (w === width && !again && before === room + ',' + full) return;
    width = w;
    const tall = [...caps].map((c) => c.offsetHeight), pad = portrait ? caps[0].parentNode.offsetTop : 0;
    const top0 = portrait ? pad + tall[0] : 0, top1 = calm.matches ? top0 : portrait ? pad + Math.max(...tall.slice(1)) : 0;
    if (calm.matches) { room = Math.max(room, top0 + (portrait ? 300 : 0)); full = room + (portrait ? 0 : bar); }
    stage.style.height = full + 'px';
    device.parentNode.style.paddingBottom = portrait ? '' : full - room + 'px';  // the words centre above the bottom bar
    track.style.height = full + (calm.matches ? 0 : range) + 'px';
    const wide = device.clientWidth, spot = (box, top, least) => ({
      k: Math.max(least, Math.min((wide - 28) / box.w, (room - top - 28) / box.h, 1.1)), x: wide / 2, y: (top + room) / 2});
    to = spot(OPEN, top1, .2);
    from = spot(CLOSED, top0, to.k * .6);
    from.k = Math.min(from.k, to.k);
    from.y = Math.max(from.y, top0 + 14 + CLOSED.h * from.k / 2);  // on a tiny screen it peeks out below the words
    dpr = Math.min(devicePixelRatio || 1, 2.5);
    rig.style.width = W * to.k + 'px';
    rig.style.height = H * to.k + 'px';
    canvas.width = Math.round(W * to.k * dpr);
    canvas.height = Math.round(H * to.k * dpr);
    last = '';
  }

  let asked = 0;
  const tick = () => { asked ||= requestAnimationFrame(draw); };
  function draw() {
    asked = 0;
    if (scrollY > range + full + HEAD) return;
    const p = calm.matches ? 1 : clamp(scrollY / range), x = clamp((p - .02) / .32), open = x * x * (3 - 2 * x);
    const now = calm.matches ? 'calm' : p < .07 ? '0' : p < .24 ? 'opening' : open < 1 ? 'near' : p < .57 ? '1' : p < .79 ? '2' : '3';
    if (now !== scene) {
      stage.dataset.scene = scene = now;
      if (scene === '1') turn();
    }
    const want = Math.round(open * (OPENING - 1));
    let n = 0;
    for (let d = 0; d < OPENING; d++) if (frames[want - d] || frames[want + d]) { n = frames[want - d] ? want - d : want + d; break; }
    const k = mix(from.k, to.k, open), at = (a) => mix(CLOSED[a], OPEN[a], open) * k;
    rig.style.transform = `translate3d(${mix(from.x, to.x, open) - at('x')}px,${mix(from.y, to.y, open) - at('y')}px,0) scale(${k / to.k})`;
    if (last !== n) {
      last = n;
      ctx.clearRect(0, 0, canvas.width, canvas.height);
      ctx.drawImage(frames[n], 0, 0, canvas.width, canvas.height);
    }
  }
  function turn(time) {  // runs only while the HOME Menu shows
    if (!splicer || scene !== '1' || (turning && !time)) return;
    turning ||= performance.now();
    splicer(clamp((performance.now() - turning) / 300), performance.now() / 1000, to.k, dpr);
    requestAnimationFrame((t) => { if (scene === '1' && scrollY < range + full) turn(t); else turning = 0; });
  }

  stage.dataset.real = '';
  layout();
  draw();
  addEventListener('scroll', () => { tick(); if (scene === '1' && !turning) turn(); }, {passive: true});
  addEventListener('resize', () => { layout(); tick(); });
  calm.addEventListener('change', () => { layout(true); tick(); });
  if (document.fonts) document.fonts.ready.then(() => { layout(true); tick(); });

  const screens = ['menu', 'title', 'game'].map((n) => {
    const img = make('img', {className: n, alt: '', src: file(n)});
    return img.decode().catch(() => {}).then(() => img);
  });
  // Rough steps first, so a quick scroll has something to show, then the ones between.
  const rank = (i) => i === OPENING - 1 ? 0 : i % 8 === 0 ? 1 : i % 4 === 0 ? 2 : i % 2 === 0 ? 3 : 4;
  const list = [...Array(OPENING).keys()].slice(1).sort((a, b) => rank(a) - rank(b));
  const load = async () => {
    while (list.length) {
      const i = list.shift();
      frames[i] = await unpack(file(name(i))).catch(() => null);
      tick();
    }
  };
  await Promise.all([load(), load(), Promise.all(screens).then((all) => rig.append(...all))]);
  splicer = await makeSplicer(rig).catch(() => null);  // without WebGL there is just no splicer
  turn();
}

// A few lines of WebGL instead of a whole 3D library.
const FROM_MODEL = [.70711, -.70711, 0, .64086, .64086, .42262, -.29884, -.29884, .90631];
const TO_SCREEN = [.18476, 0, 0, 0, 0, .20772, .00713, .00712, 0, .03663, -.04046, -.04038, 0, .13465, .45997, .47903];
async function makeSplicer(rig) {
  const [mesh, image] = await Promise.all([
    fetch('model/splicer.json').then((r) => r.json()),
    fetch('model/splicer.png').then((r) => r.blob()).then(createImageBitmap),
  ]);
  const own = document.createElement('canvas'), gl = own.getContext('webgl', {alpha: true, antialias: true});
  if (!gl) return null;
  own.className = 'splicer';
  own.style.cssText = `left:${BOX[0] / W * 100}%;top:${BOX[1] / H * 100}%;width:${BOX[2] / W * 100}%;height:${BOX[3] / H * 100}%`;
  rig.append(own);
  const program = gl.createProgram();
  for (const [type, code] of [[gl.VERTEX_SHADER, `
    attribute vec3 p, n; attribute vec2 u; uniform mat4 screen; uniform mat3 model; uniform vec3 turn; uniform float size;
    varying vec2 uv; varying vec3 normal;
    vec3 spin(vec3 a) { return vec3(turn.x * a.x + turn.y * a.z, a.y, turn.x * a.z - turn.y * a.x); }
    void main() { uv = u; vec3 a = spin(model * n); normal = vec3(a.x, .985 * a.y + .174 * a.z, .985 * a.z - .174 * a.y);
      gl_Position = screen * vec4(spin(model * p) * size + vec3(0., turn.z, 0.), 1.); }`], [gl.FRAGMENT_SHADER, `
    precision mediump float; varying vec2 uv; varying vec3 normal; uniform sampler2D map;
    void main() { vec4 c = texture2D(map, uv); if (c.a < .05) discard;
      vec3 n = normalize(gl_FrontFacing ? normal : -normal);
      float light = .62 + .2 * n.y + .38 * max(0., dot(n, vec3(-.39, .72, .57))) + .25 * max(0., dot(n, vec3(.55, .2, .8)));
      gl_FragColor = vec4(min(c.rgb * light, 1.), 1.); }`]]) {
    const shader = gl.createShader(type);
    gl.shaderSource(shader, code);
    gl.compileShader(shader);
    gl.attachShader(program, shader);
  }
  gl.linkProgram(program);
  if (!gl.getProgramParameter(program, gl.LINK_STATUS)) { own.remove(); return null; }
  gl.useProgram(program);
  const bytes = (s) => Uint8Array.from(atob(s), (c) => c.charCodeAt(0));
  for (const [name, size] of [['p', 3], ['n', 3], ['u', 2]]) {
    const at = gl.getAttribLocation(program, name);
    gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer());
    gl.bufferData(gl.ARRAY_BUFFER, bytes(mesh[name]), gl.STATIC_DRAW);
    gl.enableVertexAttribArray(at);
    gl.vertexAttribPointer(at, size, gl.FLOAT, false, 0, 0);
  }
  const index = bytes(mesh.i);
  gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, gl.createBuffer());
  gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, index, gl.STATIC_DRAW);
  gl.bindTexture(gl.TEXTURE_2D, gl.createTexture());
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, image);
  for (const [k, v] of [[gl.TEXTURE_MIN_FILTER, gl.NEAREST], [gl.TEXTURE_MAG_FILTER, gl.NEAREST], [gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE], [gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE]]) gl.texParameteri(gl.TEXTURE_2D, k, v);
  gl.enable(gl.DEPTH_TEST);
  const at = (name) => gl.getUniformLocation(program, name);
  gl.uniformMatrix4fv(at('screen'), false, TO_SCREEN);
  gl.uniformMatrix3fv(at('model'), false, FROM_MODEL);
  const turn = at('turn'), size = at('size');
  gl.drawElements(gl.TRIANGLES, index.length / 2, gl.UNSIGNED_SHORT, 0);  // now, so the first visible one is quick

  return (f, sec, s, dpr) => {
    const k = s * dpr, [x, y, bw, bh] = BOX, pw = Math.round(bw * k), ph = Math.round(bh * k);
    if (own.width !== pw || own.height !== ph) {
      own.width = pw;
      own.height = ph;
    }
    gl.viewport(-x * k, ph - (H - y) * k, W * k, H * k);
    gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
    const a = sec * Math.PI / 4;
    gl.uniform3f(turn, Math.cos(a), Math.sin(a), Math.sin(sec * 1.6) * .0195);
    gl.uniform1f(size, .4 + .6 * f);
    gl.drawElements(gl.TRIANGLES, index.length / 2, gl.UNSIGNED_SHORT, 0);
  };
}
