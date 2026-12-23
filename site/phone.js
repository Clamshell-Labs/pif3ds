// The 3DS on phones: the opening plays from ready-made pictures (art/phone, made by phone-frames.js) and only the
// DNA Splicer, 40 triangles, is drawn live. The full 3D scene (viewer.js) stutters there. Same interface as viewer.js.
const OPENING = 36, W = 845, H = 740;  // the pictures' box at size 1
const BOX = [285, 90, 275, 245];  // the part of it where the splicer turns: x, y, width, height

export async function create(canvas) {
  const ctx = canvas.getContext('2d'), pictures = {};
  const load = async (name) => {
    pictures[name] = await createImageBitmap(await (await fetch(`art/phone/${name}.webp`)).blob());
    canvas.dispatchEvent(new Event('loaded', {bubbles: true}));
  };
  const frame = (i) => String(i).padStart(2, '0');
  await load(frame(0));
  // Rough steps first, so a quick scroll has something to show, then the ones between.
  (async () => {
    const all = [...Array(OPENING).keys()].slice(1);
    const rank = (i) => i === OPENING - 1 ? 0 : i % 6 === 0 ? 1 : i % 3 === 0 ? 3 : 4;
    const list = [...all.map((i) => [rank(i), frame(i)]), [1, 'menu'], [2, 'title'], [2, 'game']].sort((a, b) => a[0] - b[0]);
    await Promise.all([1, 2, 3, 4].map(async () => { while (list.length) await load(list.shift()[1]).catch(() => {}); }));
  })();
  const splicer = await makeSplicer(canvas).catch(() => null);  // without WebGL there is just no splicer
  let w = 0, h = 0, dpr = 1, last = '';

  const nearest = (i) => {
    for (let d = 0; d < OPENING; d++) for (const n of [i - d, i + d]) if (pictures[frame(n)]) return frame(n);
  };
  return {
    size(width, height, ratio) {
      dpr = Math.min(ratio || 1, 2.5);
      const pw = Math.round(width * dpr), ph = Math.round(height * dpr);
      if (canvas.width === pw && canvas.height === ph) return;
      w = width;
      h = height;
      canvas.width = pw;
      canvas.height = ph;
      last = '';
    },
    draw(v, sec) {
      const layers = [[nearest(Math.round(v.open * (OPENING - 1))), 1]];
      if (v.open === 1) layers.push(['menu', v.title < 1 ? v.on : 0], ['title', v.game < 1 ? v.on * v.title : 0], ['game', v.on * v.game]);
      const show = layers.filter(([n, a]) => a > 0 && pictures[n]), key = show.map(([n, a]) => n + a.toFixed(2)).join() + v.s;
      if (key !== last) {
        last = key;
        const k = v.s * dpr;
        ctx.clearRect(0, 0, canvas.width, canvas.height);
        for (const [n, a] of show) {
          ctx.globalAlpha = a;
          ctx.drawImage(pictures[n], (canvas.width - W * k) / 2, (canvas.height - H * k) / 2, W * k, H * k);
        }
      }
      if (splicer) splicer(v.open === 1 && pictures.menu ? v.on * (1 - v.title) : 0, sec, v.s, w, h, dpr);
    },
  };
}

// A few lines of WebGL instead of a whole 3D library.
const FROM_MODEL = [.70711, -.70711, 0, .64086, .64086, .42262, -.29884, -.29884, .90631];
const TO_SCREEN = [.18476, 0, 0, 0, 0, .20772, .00713, .00712, 0, .03663, -.04046, -.04038, 0, .13465, .45997, .47903];
async function makeSplicer(canvas) {
  const [mesh, image] = await Promise.all([
    fetch('model/splicer.json').then((r) => r.json()),
    fetch('model/splicer.png').then((r) => r.blob()).then(createImageBitmap),
  ]);
  const own = document.createElement('canvas'), gl = own.getContext('webgl', {alpha: true, antialias: true});
  if (!gl) return null;
  own.style.cssText = 'left:0;top:0;opacity:1;visibility:hidden';
  canvas.after(own);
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

  return (f, sec, s, w, h, dpr) => {
    own.style.visibility = f > .01 ? 'visible' : 'hidden';
    if (f <= .01) return;
    const k = s * dpr, [x, y, bw, bh] = BOX, pw = Math.round(bw * k), ph = Math.round(bh * k);
    if (own.width !== pw || own.height !== ph) {
      own.width = pw;
      own.height = ph;
      own.style.width = bw * s + 'px';
      own.style.height = bh * s + 'px';
    }
    own.style.transform = `translate(${canvas.offsetLeft + w / 2 + (x - W / 2) * s}px,${h / 2 + (y - H / 2) * s}px)`;
    gl.viewport(-x * k, ph - (H - y) * k, W * k, H * k);
    gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
    const a = sec * Math.PI / 4;
    gl.uniform3f(turn, Math.cos(a), Math.sin(a), Math.sin(sec * 1.6) * .0195);
    gl.uniform1f(size, .4 + .6 * f);
    gl.drawElements(gl.TRIANGLES, index.length / 2, gl.UNSIGNED_SHORT, 0);
  };
}
