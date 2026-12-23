import {
  WebGLRenderer,
  Scene,
  PerspectiveCamera,
  Group,
  Mesh,
  BufferGeometry,
  BufferAttribute,
  MeshPhysicalMaterial,
  MeshStandardMaterial,
  MeshBasicMaterial,
  CanvasTexture,
  Texture,
  SRGBColorSpace,
  NoColorSpace,
  ACESFilmicToneMapping,
  DirectionalLight,
  NearestFilter,
  DoubleSide,
  PMREMGenerator,
  Color,
} from 'three';
import { RoomEnvironment } from 'three/addons/environments/RoomEnvironment.js';
const bytes = (s) => Uint8Array.from(atob(s), (c) => c.charCodeAt(0)).buffer;
const bmp = async (u) => createImageBitmap(await (await fetch(u)).blob());
const lerp = (a, b, t) => a + (b - a) * t,
  RAD = Math.PI / 180;
// 3DS model: New Nintendo 3DS XL by João Martins, CC BY-NC 4.0, recolored. See model/LICENSE.txt.
const A = { model: 'model/model.json', splicer_mesh: 'model/splicer.json', splicer: 'model/splicer.png' };
for (const n of ['bits', 'buttons', 'inner', 'outer', 'bits_mr', 'buttons_mr']) A[n] = `model/${n}.webp`;
for (const n of ['logo', 'home', 'title_top', 'title_bot', 'game_top', 'game_bot']) A[n] = `art/${n}.png`;
export async function create(canvas) {
  const renderer = new WebGLRenderer({ canvas, alpha: true, antialias: true });
  renderer.toneMapping = ACESFilmicToneMapping;
  renderer.toneMappingExposure = 1.05;
  const names = ['bits', 'buttons', 'inner', 'outer', 'bits_mr', 'buttons_mr'],
    scr = ['logo', 'splicer', 'home', 'title_top', 'title_bot', 'game_top', 'game_bot'];
  const [model, spl, ...im] = await Promise.all([
    fetch(A.model).then((r) => r.json()),
    fetch(A.splicer_mesh).then((r) => r.json()),
    ...names.concat(scr).map((n) => bmp(A[n])),
  ]);
  const I = {};
  names.concat(scr).forEach((n, k) => (I[n] = im[k]));
  const tex = (n, srgb) => {
    const t = new Texture(I[n]);
    t.flipY = false;
    t.colorSpace = srgb ? SRGBColorSpace : NoColorSpace;
    t.anisotropy = 8;
    t.needsUpdate = true;
    return t;
  };
  const cv = (w, h) => {
    const c = document.createElement('canvas');
    c.width = w;
    c.height = h;
    const t = new CanvasTexture(c);
    t.colorSpace = SRGBColorSpace;
    t.anisotropy = 8;
    return { c, g: c.getContext('2d'), t };
  };
  const top = cv(800, 480),
    bot = cv(640, 480);
  const M = {
    M_Textures: new MeshStandardMaterial({
      map: tex('bits', 1),
      metalnessMap: tex('bits_mr'),
      roughnessMap: tex('bits_mr'),
      metalness: 1,
      roughness: 1,
    }),
    M_Buttons: new MeshStandardMaterial({
      map: tex('buttons', 1),
      roughnessMap: tex('buttons_mr'),
      roughness: 0.8,
      metalness: 0,
    }),
    M_Color_Inner: new MeshPhysicalMaterial({ map: tex('inner', 1), roughness: 0.55, metalness: 0.15 }),
    M_Color_Outer: new MeshPhysicalMaterial({
      map: tex('outer', 1),
      roughness: 0.38,
      metalness: 0.35,
      clearcoat: 0.7,
      clearcoatRoughness: 0.22,
    }),
    M_Glass: new MeshPhysicalMaterial({
      color: 0x000000,
      roughness: 0.08,
      transparent: true,
      opacity: 0.05,
      envMapIntensity: 0.25,
      specularIntensity: 0.3,
      depthWrite: false,
    }),
    M_Screen_Top: new MeshBasicMaterial({ map: top.t, toneMapped: false }),
    M_Screen_Bottom: new MeshBasicMaterial({ map: bot.t, toneMapped: false }),
  };
  M.M_Screen_Border_Top = M.M_Screen_Border_Bottom = new MeshBasicMaterial({ color: 0x050607 });
  const scene = new Scene(),
    cam = new PerspectiveCamera(22, 1, 0.01, 10),
    rig = new Group(),
    lid = new Group();
  rig.add(lid);
  scene.add(rig);
  const pm = new PMREMGenerator(renderer);
  scene.environment = pm.fromScene(new RoomEnvironment(), 0.03).texture;
  scene.environmentIntensity = 0.42;
  const key = new DirectionalLight(0xffffff, 0.8);
  key.position.set(-1.2, 2.2, 2);
  scene.add(key);
  const rim = new DirectionalLight(0x9fe4ee, 2.2);
  rim.position.set(2, 1.2, -1);
  scene.add(rim);
  for (const m of model.meshes) {
    const g = new BufferGeometry(),
      p = new Int16Array(bytes(m.p)),
      P = Float32Array.from(p, (v) => (v / 32767) * model.scale);
    g.setAttribute('position', new BufferAttribute(P, 3));
    g.setAttribute('normal', new BufferAttribute(new Int8Array(bytes(m.n)), 3, true));
    const n = P.length / 3,
      U = new Float32Array(n * 2);
    if (/^M_Screen_(Top|Bottom)$/.test(m.mat))
      for (let k = 0; k < n; k++) {
        U[2 * k] = (P[3 * k] - m.min[0]) / (m.max[0] - m.min[0]);
        U[2 * k + 1] = (P[3 * k + 1] - m.min[1]) / (m.max[1] - m.min[1]);
      }
    else if (m.u) {
      const u = new Int16Array(bytes(m.u));
      for (let k = 0; k < u.length; k++) U[k] = (u[k] / 32767) * m.us;
    }
    g.setAttribute('uv', new BufferAttribute(U, 2));
    g.setIndex(new BufferAttribute(new Uint16Array(bytes(m.i)), 1));
    const mesh = new Mesh(g, M[m.mat]);
    if (m.mat === 'M_Glass') mesh.renderOrder = 2;
    (m.lid ? lid : rig).add(mesh);
  }
  // The DNA Splicer: a real mesh floating in front of the top screen, turning about a vertical axis.
  const sg = new BufferGeometry();
  sg.setAttribute('position', new BufferAttribute(new Float32Array(bytes(spl.p)), 3));
  sg.setAttribute('normal', new BufferAttribute(new Float32Array(bytes(spl.n)), 3));
  sg.setAttribute('uv', new BufferAttribute(new Float32Array(bytes(spl.u)), 2));
  sg.setIndex(new BufferAttribute(new Uint16Array(bytes(spl.i)), 1));
  const st = tex('splicer', 1);
  st.magFilter = st.minFilter = NearestFilter;
  st.generateMipmaps = false;
  const splicer = new Group(),
    sm = new Mesh(
      sg,
      new MeshStandardMaterial({
        map: st,
        side: DoubleSide,
        alphaTest: 0.05,
        roughness: 0.3,
        metalness: 0.1,
        flatShading: true,
        envMapIntensity: 2.2,
      }),
    );
  sm.rotation.order = 'ZXY';
  sm.rotation.set(25 * RAD, 0, -45 * RAD);
  sm.renderOrder = 3;
  splicer.add(sm);
  splicer.position.set(0, 0.0262, 0.017);
  lid.add(splicer);
  let w = 0,
    h = 0,
    last = '';
  return {
    size(W, H, dpr) {
      if (W === w && H === h) return;
      w = W;
      h = H;
      renderer.setPixelRatio(Math.min(dpr || 1, 2));
      renderer.setSize(W, H, false);
    },
    // v: open, on, title, game, press, s (0..1 except s); sec: time in seconds, for the splicer
    draw(v, sec) {
      const key = [v.on, v.title, v.game, v.press].map((x) => (+x).toFixed(2)).join();
      if (key !== last) {
        last = key;
        const put = (c, l) => {
          const g = c.g,
            W = c.c.width,
            H = c.c.height;
          g.globalAlpha = 1;
          g.fillStyle = '#040607';
          g.fillRect(0, 0, W, H);
          l.forEach(([a, f]) => {
            if (a > 0) {
              g.globalAlpha = a;
              f(g, W, H);
            }
          });
          g.globalAlpha = 1;
          c.t.needsUpdate = true;
        };
        put(top, [
          [
            v.title < 1 ? v.on : 0,
            (g, W, H) => {
              const b = g.createLinearGradient(0, 0, 0, H);
              b.addColorStop(0, '#ffffff');
              b.addColorStop(1, '#cfdbe0');
              g.fillStyle = b;
              g.fillRect(0, 0, W, H);
              const s = g.createRadialGradient(400, 2200, 0, 400, 2200, 130);
              s.addColorStop(0, 'rgba(30,50,60,.34)');
              s.addColorStop(1, 'rgba(30,50,60,0)');
              g.save();
              g.scale(1, 0.2);
              g.fillStyle = s;
              g.fillRect(250, 2050, 300, 300);
              g.restore();
              g.drawImage(I.logo, 255, 14, 290, 202);
            },
          ],
          [v.on * v.title, (g, W, H) => g.drawImage(I.title_top, 0, 0, W, H)],
          [v.on * v.game, (g, W, H) => g.drawImage(I.game_top, 0, 0, W, H)],
        ]);
        put(bot, [
          [v.on, (g, W, H) => g.drawImage(I.home, 0, 0, W, H)],
          [
            v.on * v.press * 0.35,
            (g, W, H) => {
              g.fillStyle = '#fff';
              g.fillRect(0, 0, W, H);
            },
          ],
          [v.on * v.title, (g, W, H) => g.drawImage(I.title_bot, 0, 0, W, H)],
          [v.on * v.game, (g, W, H) => g.drawImage(I.game_bot, 0, 0, W, H)],
        ]);
      }
      const o = +v.open,
        u = 0.16 / (620 * v.s);
      cam.aspect = w / h;
      cam.position.set(0, 0, (h * u) / 2 / Math.tan(11 * RAD));
      cam.updateProjectionMatrix();
      rig.position.set(lerp(-14, 0, o) * u * v.s, -lerp(-125, 10, o) * u * v.s, 0);
      rig.scale.setScalar(lerp(0.9, 1, o));
      rig.rotation.set(-lerp(48, 36, o) * RAD, 0, lerp(22, 0, o) * RAD);
      lid.rotation.x = lerp(180, 26, o) * RAD;
      const f = v.on * (1 - v.title);
      splicer.visible = f > 0.01;
      splicer.scale.setScalar(0.041 * (0.4 + 0.6 * f));
      splicer.rotation.y = (sec * Math.PI) / 4;
      splicer.position.y = 0.0262 + Math.sin(sec * 1.6) * 0.0008;
      renderer.render(scene, cam);
    },
  };
}
