// The converter page. The work happens in worker.js; nothing leaves this computer.
const $ = (id) => document.getElementById(id);
const PACKS = ['3ds', 'pif3ds', 'packs'];  // where the app looks on the SD card
const canPick = !!window.showDirectoryPicker;  // Chrome and Edge. Others get one zip.
document.body.classList.toggle('can-pick', canPick);

let game = null, target = null, worker = null, saving = false;
let looking = null;  // the folder being gone through
const say = (text) => { $('msg').textContent = text; };
const KEYS = ['folderBtn', 'zipBtn', 'outBtn'];
const show = (id) => { for (const s of ['ready', 'running', 'done', 'bad']) $(s).hidden = s !== id; };

// --- Help pages
const tabs = [...document.querySelectorAll('[role=tab]')];
function pickTab(tab) {
  for (const t of tabs) {
    t.setAttribute('aria-selected', t === tab);
    t.tabIndex = t === tab ? 0 : -1;
    $(t.getAttribute('aria-controls')).hidden = t !== tab;
  }
}
tabs.forEach((t, i) => {
  t.onclick = () => pickTab(t);
  t.onkeydown = (e) => {
    const d = {ArrowRight: 1, ArrowLeft: -1}[e.key];
    if (!d) return;
    const next = tabs[(i + d + tabs.length) % tabs.length];
    pickTab(next);
    next.focus();
  };
});
function mark(done) {  // done: how many steps are behind the player
  [...document.querySelectorAll('.steps li')].filter((li) => getComputedStyle(li).display !== 'none' || $('p-steps').hidden)
    .filter((li) => !li.matches(canPick ? '.zip' : '.pick'))
    .forEach((li, i) => { li.className = li.className.replace(/ ?(past|now)/g, '') + (i < done ? ' past' : i === done ? ' now' : ''); });
}

function refresh() {
  $('gameName').textContent = game ? game.name : 'Drop it here, or';
  $('gameName').classList.toggle('on', !!game);
  $('gameBall').hidden = !game;
  $('outName').textContent = !canPick ? 'A zip in Downloads' : target ? target.label : 'Pick your SD card';
  $('outName').classList.toggle('on', !canPick || !!target);
  $('outBall').hidden = canPick && !target;
  const ok = game && (target || !canPick);
  $('go').disabled = !ok;
  $('hint').textContent = ok ? 'About 10 minutes' : canPick ? 'Pick both first' : 'Pick your game first';
  mark(!game ? 0 : canPick && !target ? 1 : canPick ? 2 : 1);
}

// --- Picking the game
const GAME_DIRS = /(^|\/)((?:data|graphics|audio|fonts)\/.*)$/i;
function useFiles(list, name) {  // list: [path, File], paths starting inside the picked folder
  // The game may sit a folder or two down: go by where Data/MapInfos.rxdata is.
  const at = list.map(([p]) => /^(.*\/)?data\/mapinfos\.rxdata$/i.exec(p)).filter(Boolean).sort((a, b) => a[0].length - b[0].length)[0];
  if (!at) {
    say('That folder isn’t the whole game. Pick the one with Data and Graphics in it.');
    return;
  }
  const root = at[1] || '';
  const files = list.filter(([p]) => p.startsWith(root) && /^(data|graphics|audio|fonts)\//i.test(p.slice(root.length)))
    .map(([p, file]) => ({path: p.slice(root.length), file}));
  if (!files.some((f) => /^graphics\//i.test(f.path))) {
    say('That folder has no Graphics folder, so the sprites are missing. Pick the whole game.');
    return;
  }
  game = {name, zip: '', files, size: files.reduce((n, f) => n + f.file.size, 0)};
  refresh();
  picked();
  fusion(files).catch(() => {});
}
function useZip(file) {
  if (!/\.zip$/i.test(file.name)) {
    say('That’s not a zip. Pick the game’s folder, or the zip it came in.');
    return;
  }
  game = {name: file.name, zip: 'game.zip', files: [{path: 'game.zip', file}]};
  refresh();
  picked();
}
const count = (n) => n.toLocaleString('en');
const got = () => (game.zip ? 'Got your game.' : `Got your game: ${count(game.files.length)} files, ${(game.size / 1e9).toFixed(1)} GB, all still on this computer.`);
const picked = () => say(`${got()} ${!canPick ? 'Press Convert! You’ll get one zip to unpack onto the SD card, about 880 MB.'
  : target ? 'Press Convert!' : 'Now pick the 3DS’s SD card, or any folder.'}`);

// Going through a big folder takes a while, so it shows on the meter.
function startLooking(step, text) {
  const look = looking = {};
  for (const n of KEYS) $(n).disabled = true;
  $('cancel').disabled = false;
  $('time').textContent = '';
  show('running');
  progress(step, 0);
  waiting('');
  say(text);
  return look;
}
function stopLooking(text) {
  looking = null;
  for (const n of KEYS) $(n).disabled = false;
  show('ready');
  refresh();
  if (text) say(text);
}

// dir: a folder handle from the picker, or an entry from a drop.
async function* inside(dir) {
  if (dir.values) { for await (const h of dir.values()) yield [h, h.kind === 'directory']; return; }
  const reader = dir.createReader();
  for (;;) {
    const some = await new Promise((ok, no) => reader.readEntries(ok, no));
    if (!some.length) return;
    for (const e of some) yield [e, e.isDirectory];
  }
}
const open = (f) => (f.getFile ? f.getFile() : new Promise((ok, no) => f.file(ok, no)));
async function useFolder(dir) {
  const look = startLooking('Finding files', 'Looking through your game’s folder. The files stay where they are: nothing is uploaded.');
  const found = [], list = [];
  const walk = async (d, path) => {
    for await (const [item, isDir] of inside(d)) {
      if (looking !== look) return;
      if (isDir) await walk(item, path + item.name + '/');
      else if (GAME_DIRS.test(path + item.name)) found.push([path + item.name, item]);
      waiting(`${count(found.length)} files`);
    }
  };
  try {
    await walk(dir, '');
    let next = 0;
    const opener = async () => {
      while (looking === look && next < found.length) {
        const [path, item] = found[next++];
        list.push([path, await open(item)]);
        progress('Checking files', list.length / found.length);
        $('time').textContent = `${count(list.length)} of ${count(found.length)}`;
      }
    };
    await Promise.all(Array.from({length: 32}, opener));
  } catch (err) {
    console.error(err);
    if (looking === look) stopLooking('That folder couldn’t be read. Try picking it again, or drop it on this page.');
    return;
  }
  if (looking !== look) return;
  stopLooking();
  useFiles(list, dir.name);
}

$('folderBtn').onclick = async () => {
  if (!canPick) {  // Firefox and Safari list the files themselves, and tell the page when they are done
    startLooking('Waiting for the browser', 'Pick your game’s folder. If the browser says “upload”, that’s only its word for letting this page read the files: they never leave this computer. Big folders can take a minute to show up here.');
    $('folder').click();
    return;
  }
  // Not the file input: Chrome's window for that says "upload".
  let dir;
  try { dir = await showDirectoryPicker({id: 'pif3ds-game', mode: 'read'}); } catch (e) {
    say(e.name === 'AbortError' ? 'No folder picked. If the browser won’t open yours, drop the folder on this page instead.'
      : 'The browser wouldn’t open that folder. Drop it on this page instead.');
    return;
  }
  useFolder(dir);
};
$('zipBtn').onclick = () => $('zip').click();
$('folder').oncancel = () => { if (looking) stopLooking('No folder picked. Pick your copy of Infinite Fusion to begin.'); };
$('folder').onchange = () => {
  const all = [...$('folder').files];
  stopLooking();
  if (all.length) useFiles(all.map((f) => [f.webkitRelativePath.split('/').slice(1).join('/'), f]), all[0].webkitRelativePath.split('/')[0]);
  else say('That folder is empty. Pick the one with Data and Graphics in it.');
  $('folder').value = '';
};
$('zip').onchange = () => { if ($('zip').files[0]) useZip($('zip').files[0]); $('zip').value = ''; };

// Dropping the folder or zip anywhere works too.
const busy = () => !!worker || saving || !!looking;
addEventListener('dragover', (e) => { e.preventDefault(); if (!busy()) document.body.classList.add('drop'); });
addEventListener('dragleave', (e) => { if (!e.relatedTarget) document.body.classList.remove('drop'); });
addEventListener('drop', async (e) => {
  e.preventDefault();
  document.body.classList.remove('drop');
  const entry = !busy() && e.dataTransfer.items[0] && e.dataTransfer.items[0].webkitGetAsEntry();
  if (!entry) return;
  if (entry.isFile) entry.file(useZip);
  else useFolder(entry);
});

// --- Picking where it goes
$('outBtn').hidden = !canPick;
$('outBtn').onclick = async () => {
  let dir;
  try { dir = await showDirectoryPicker({id: 'pif3ds', mode: 'readwrite'}); } catch (e) {
    if (e.name !== 'AbortError') say('The browser wouldn’t open that folder. Pick another one, or make a new folder and pick that.');
    return;
  }
  // The card itself, or any of the folders on the way to packs.
  const name = dir.name.toLowerCase(), rest = PACKS.slice(PACKS.indexOf(name) + 1);
  const shown = dir.name.replace(/[\\/]+$/, '') || 'SD card';
  target = {dir, rest, label: [shown, ...rest].join('/')};
  refresh();
  if (game) picked();
  else say('Good. Now pick your copy of Infinite Fusion.');
};

// --- A fusion from the player's own game, for company
async function fusion(files) {
  const sheets = files.filter((f) => /spritesheets_custom\/(\d+)\/\1\.png$/i.test(f.path));
  const ctx = $('mon').getContext('2d', {willReadFrequently: true});
  for (let tries = 0; tries < 6 && sheets.length; tries++) {
    const sheet = sheets[Math.floor(Math.random() * sheets.length)];
    const head = +/(\d+)\.png$/i.exec(sheet.path)[1];
    const img = await createImageBitmap(sheet.file);
    for (let n = 0; n < 40; n++) {
      const body = 1 + Math.floor(Math.random() * 251), x = body % 20 * 96, y = Math.floor(body / 20) * 96;
      if (y + 96 > img.height) continue;
      ctx.clearRect(0, 0, 96, 96);
      ctx.drawImage(img, x, y, 96, 96, 0, 0, 96, 96);
      if (!ctx.getImageData(0, 0, 96, 96).data.some((v, i) => i % 4 === 3 && v)) continue;
      const artist = await artistOf(files, `${head}.${body}`);
      if (!artist) continue;  // no credit, no show
      $('credit').textContent = 'Sprite by ' + artist;
      $('mon').hidden = false;
      $('bigBall').hidden = true;
      img.close();
      return;
    }
    img.close();
  }
}
let credits = null;
async function artistOf(files, id) {
  if (!credits) {
    const f = files.find((f) => /^data\/sprites\/sprite[_ ]credits\.csv$/i.test(f.path));
    credits = f ? '\n' + await f.file.text() : '';
  }
  const at = credits.indexOf(`\n${id},`);
  return at < 0 ? '' : credits.slice(at + id.length + 2).split(/[,\r\n]/, 1)[0].trim();
}

// --- Converting
// A stored (uncompressed) zip. Blobs only point at the packs, so the big ones stay on disk.
function zipBlob(packs) {
  const parts = [], dir = [];
  let at = 0;
  for (const {name, blob, crc} of packs) {
    const n = new TextEncoder().encode([...PACKS, name].join('/'));
    const h = new DataView(new ArrayBuffer(30));
    const c = new DataView(new ArrayBuffer(46));
    h.setUint32(0, 0x04034b50, true);
    c.setUint32(0, 0x02014b50, true);
    c.setUint16(4, 20, true);
    c.setUint32(42, at, true);
    for (const [v, o] of [[h, 4], [c, 6]]) {
      v.setUint16(o, 20, true);
      v.setUint16(o + 2, 0x0800, true);
      v.setUint16(o + 8, 0x21, true);  // 1980-01-01
      v.setUint32(o + 10, crc, true);
      v.setUint32(o + 14, blob.size, true);
      v.setUint32(o + 18, blob.size, true);
      v.setUint16(o + 22, n.length, true);
    }
    parts.push(h, n, blob);
    dir.push(c, n);
    at += 30 + n.length + blob.size;
  }
  const end = new DataView(new ArrayBuffer(22));
  end.setUint32(0, 0x06054b50, true);
  end.setUint16(8, packs.length, true);
  end.setUint16(10, packs.length, true);
  end.setUint32(12, dir.reduce((s, p) => s + p.byteLength, 0), true);
  end.setUint32(16, at, true);
  return new Blob([...parts, ...dir, end], {type: 'application/zip'});
}

const workDir = async () => (await navigator.storage.getDirectory()).getDirectoryHandle('pif3ds-work');
const clearWork = async () => { try { await (await navigator.storage.getDirectory()).removeEntry('pif3ds-work', {recursive: true}); } catch (e) { /* nothing there */ } };

function progress(name, part) {
  const pc = Math.floor(part * 100);
  $('stepName').textContent = name.replace('Pokemon', 'Pokémon').replace('Pokedex', 'Pokédex');
  $('percent').textContent = pc + '%';
  $('meter').classList.remove('wait');
  $('meter').setAttribute('aria-valuenow', pc);
  $('meter').firstElementChild.style.width = pc + '%';
}

// Something is happening, but there is no telling how much is left.
function waiting(text) {
  $('percent').textContent = text;
  $('meter').classList.add('wait');
  $('meter').removeAttribute('aria-valuenow');
}

let stop = null;  // rejects the conversion under way
async function convert() {
  let out = null;
  if (target) {
    out = target.dir;
    for (const d of target.rest) out = await out.getDirectoryHandle(d, {create: true});
  }
  const save = async (name, blob) => {
    const w = await (await out.getFileHandle(name, {create: true})).createWritable();
    await blob.stream().pipeTo(w);
  };
  const packs = [];
  let writes = Promise.resolve();
  const result = await new Promise((resolve, reject) => {
    stop = reject;
    worker = new Worker('worker.js');
    worker.onerror = (e) => reject(new Error(e.message || 'the converter could not start'));
    worker.onmessage = ({data: d}) => {
      if (d.type === 'progress') progress(d.step, d.total ? d.done / d.total * .97 : 0);
      if (d.type === 'log') console.log(d.line);
      if (d.type === 'pack') {
        if (out) {
          writes = writes.then(() => save(d.name, d.blob));
          writes.catch(reject);
        } else packs.push(d);
      }
      if (d.type === 'error') reject(new Error(d.message));
      if (d.type === 'done') resolve(d);
    };
    worker.postMessage({zip: game.zip, files: game.files});
  });
  worker.terminate();
  worker = null;
  saving = true;
  $('cancel').disabled = true;
  progress('Saving the big files', .97);
  await writes;
  for (const b of result.big) {
    const blob = await (await (await workDir()).getFileHandle(b.slot)).getFile();
    if (out) await save(b.name, blob);
    else packs.push({name: b.name, blob, crc: b.crc});
  }
  if (!out) {
    const a = document.createElement('a');
    a.href = URL.createObjectURL(zipBlob(packs));
    a.download = 'pif3ds-packs.zip';
    a.click();  // the zip still reads from the work folder, so that is cleared next time
  } else await clearWork();
  progress('Done', 1);
}

function why(e) {
  const m = String(e && e.message || e).split('\n')[0].replace(/^Error: /, '');
  if (e && e.name === 'QuotaExceededError') return 'There isn’t enough free space. Make about 900 MB of room, then try again.';
  if (e && (e.name === 'NotAllowedError' || e.name === 'NoModificationAllowedError')) return 'The browser wasn’t allowed to save there. Pick the SD card again and choose to let it save changes.';
  if (e && (e.name === 'NotFoundError' || e.name === 'NotReadableError')) return 'A file or the SD card went away. Check that the card is still in, pick both again, then try again.';
  if (/memory/i.test(m)) return 'The browser ran out of memory. Close other tabs, or use the desktop converter.';
  const broken = /^((?:Data|Graphics|Audio)\/[^:]+): /i.exec(m);
  if (broken) return `${broken[1]} is damaged. In your game’s folder, run INSTALL_OR_UPDATE.bat to repair it, then try again. Your game was not changed.`;
  return `${m}. Your game was not changed.`.replace('..', '.');
}

$('go').onclick = async () => {
  for (const n of KEYS) $(n).disabled = true;
  $('cancel').disabled = false;
  show('running');
  $('time').textContent = '0:00';
  progress('Starting', 0);
  waiting('');
  mark(canPick ? 2 : 1);
  say('Converting your game. This takes about 10 minutes. Keep this tab open. You can use your computer for other things.');
  const t0 = Date.now();
  const clock = setInterval(() => { const s = Math.floor((Date.now() - t0) / 1000); $('time').textContent = `${Math.floor(s / 60)}:${String(s % 60).padStart(2, '0')}`; }, 500);
  let lock = null;
  const awake = async () => { try { if (document.visibilityState === 'visible') lock = await navigator.wakeLock.request('screen'); } catch (e) { /* only a nicety */ } };
  awake();
  document.addEventListener('visibilitychange', awake);
  try {
    await clearWork();
    await convert();
    show('done');
    mark(canPick ? 3 : 2);
    say(canPick ? 'Your game is converted! Now copy pif3ds.cia into the card’s cias folder. If there is no cias folder, make one first.'
      : 'Your game is converted! The zip is downloading. Keep this tab open until it finishes, then unzip it onto the SD card.');
  } catch (e) {
    if (e === 'cancelled') { show('ready'); refresh(); say('Stopped. Press Convert to start over.'); } else {
      console.error(e);
      show('bad');
      say(why(e));
    }
  } finally {
    if (worker) worker.terminate();
    worker = null;
    saving = false;
    clearInterval(clock);
    document.removeEventListener('visibilitychange', awake);
    if (lock) lock.release();
    for (const n of KEYS) $(n).disabled = false;
  }
};
$('cancel').onclick = () => {
  if (looking) stopLooking('Stopped. Pick your copy of Infinite Fusion to begin.');
  else if (stop) stop('cancelled');
};
$('again').onclick = () => { show('ready'); refresh(); picked(); };
addEventListener('beforeunload', (e) => { if (busy()) e.preventDefault(); });

// The newest version, from version.html. Without an answer the button still downloads the latest.
addEventListener('message', (e) => {
  const v = e.source === $('ask').contentWindow && /^v?(\d+\.\d+\.\d+)$/.exec(e.data && e.data.version);
  if (v) $('version').textContent = `Latest version: ${v[1]}`;
});

refresh();
if (matchMedia('(pointer: coarse) and (max-width: 860px)').matches) say('Hi! Converting needs a computer. Open this page on one, with your copy of Infinite Fusion. The steps below show what happens next.');
