// Runs the converter off the page's main thread. Gets the player's files,
// sends back finished packs.
importScripts('converter.js');

const DIR = 0o40777, FILE = 0o100666;

const crcTable = new Int32Array(256).map((_, n) => {
  for (let k = 0; k < 8; k++) n = n & 1 ? (n >>> 1) ^ 0xEDB88320 : n >>> 1;
  return n;
});
function crc32(crc, b) {
  crc = ~crc;
  for (let i = 0; i < b.length; i++) crc = crcTable[(crc ^ b[i]) & 255] ^ (crc >>> 8);
  return ~crc >>> 0;
}

// Files too big to hold in memory live in the browser's private disk space
// (OPFS). Its handles open asynchronously and the converter can't wait, so
// they are opened before it starts. Private windows may not have that space:
// then these stay in memory too, about 1 GB at the peak.
const BIG = ['mons.scratch', 'mons.pak.tmp', 'audio.pak.tmp', 'battle.pak.tmp'];

// Grows a piece at a time: one big array would be copied each time it grew.
const PIECE = 1 << 20;
class MemoryStore {
  constructor() { this.pieces = []; this.size = 0; }
  each(pos, len, use) {
    for (let done = 0; done < len;) {
      const at = (pos + done) % PIECE, n = Math.min(len - done, PIECE - at);
      use((pos + done - at) / PIECE, at, done, n);
      done += n;
    }
    return len;
  }
  write(src, pos) {
    this.size = Math.max(this.size, pos + src.length);
    while (this.pieces.length * PIECE < this.size) this.pieces.push(new Uint8Array(PIECE));
    return this.each(pos, src.length, (p, at, done, n) => this.pieces[p].set(src.subarray(done, done + n), at));
  }
  read(dst, pos) {
    return this.each(pos, Math.max(0, Math.min(dst.length, this.size - pos)),
                     (p, at, done, n) => dst.set(this.pieces[p].subarray(at, at + n), done));
  }
  truncate(n) {
    if (n !== 0) throw new Error('only emptied, never shortened');
    this.pieces = [];
    this.size = 0;
  }
  blob() { return new Blob(this.pieces.map((p, i) => p.subarray(0, Math.min(PIECE, this.size - i * PIECE)))); }
}

class DiskStore {
  constructor(handle, slot) { this.h = handle; this.slot = slot; this.size = 0; }
  write(src, pos) {
    const n = this.h.write(src, {at: pos});
    this.size = Math.max(this.size, pos + n);
    return n;
  }
  read(dst, pos) { return this.h.read(dst, {at: pos}); }
  truncate(n) { this.h.truncate(n); this.size = n; }
}

// The /out folder: just enough of a file system for the converter.
function outFs(FS, slots, finished) {
  const err = (code) => new FS.ErrnoError(code);
  const node_ops = {
    getattr: (n) => {
      const t = new Date(0);
      return {dev: 1, ino: n.id, mode: n.mode, nlink: 1, uid: 0, gid: 0, rdev: 0, size: n.store ? n.store.size : 0,
              atime: t, mtime: t, ctime: t, blksize: 4096, blocks: 0};
    },
    setattr: (n, a) => { if (a.size !== undefined) n.store.truncate(a.size); },
    lookup: () => { throw err(44); },
    mknod: (parent, name, mode) => {
      const n = make(parent, name, mode);
      n.store = slots[name] || new MemoryStore();
      n.store.truncate(0);  // what an earlier conversion left
      parent.contents[name] = n;
      return n;
    },
    rename: (n, dir, name) => {
      delete n.parent.contents[n.name];
      n.parent.contents[name] = n;
      n.name = name;
      finished(name, n.store);
    },
    unlink: (parent, name) => { delete parent.contents[name]; },
    readdir: (n) => ['.', '..', ...Object.keys(n.contents)],
  };
  const stream_ops = {
    read: (s, buf, off, len, pos) => s.node.store.read(buf.subarray(off, off + len), pos),
    write: (s, buf, off, len, pos) => s.node.store.write(buf.subarray(off, off + len), pos),
    llseek: (s, off, whence) => {
      const p = off + (whence === 1 ? s.position : whence === 2 ? s.node.store.size : 0);
      if (p < 0) throw err(28);
      return p;
    },
  };
  function make(parent, name, mode) {
    const n = FS.createNode(parent, name, mode, 0);
    n.node_ops = node_ops;
    n.stream_ops = stream_ops;
    n.contents = {};
    return n;
  }
  return {mount: () => make(null, '/', DIR)};
}

onmessage = async ({data}) => {
  try {
    const m = await PifConverter();
    const slots = {};
    try {
      const root = await navigator.storage.getDirectory();
      const dir = await root.getDirectoryHandle('pif3ds-work', {create: true});
      for (const name of BIG) {
        const h = await (await dir.getFileHandle(name, {create: true})).createSyncAccessHandle();
        slots[name] = new DiskStore(h, name);
      }
    } catch (e) {
      postMessage({type: 'log', line: 'no private disk space, using memory: ' + e});
      for (const s of Object.values(slots)) s.h.close();
      for (const name of BIG) delete slots[name];
    }
    let crcTime = 0;
    const big = [];
    const finished = (name, store) => {
      const t = performance.now();
      let crc = 0;
      const buf = new Uint8Array(Math.min(PIECE, store.size));
      for (let at = 0, n; (n = store.read(buf, at)) > 0; at += n) crc = crc32(crc, buf.subarray(0, n));
      if (store instanceof DiskStore) {
        big.push({name, slot: store.slot, crc});
      } else {
        postMessage({type: 'pack', name, crc, blob: store.blob()});
        store.sent = true;
        store.pieces = [];  // the converter only asks for its size from here on
      }
      crcTime += performance.now() - t;
    };
    m.FS.mkdir('/game');
    m.FS.mkdir('/out');
    m.FS.mount(m.WORKERFS, {blobs: data.files.map((f) => ({name: f.path, data: f.file}))}, '/game');
    m.FS.mount(outFs(m.FS, slots, finished), {}, '/out');
    const start = performance.now();
    const error = m.ccall('pif_convert', 'string', ['string'], [data.zip || '']);
    for (const s of Object.values(slots)) { s.h.flush(); s.h.close(); }
    if (error) throw new Error(error);
    // sprites.stamp is written in place, not renamed.
    for (const [name, n] of Object.entries(m.FS.lookupPath('/out').node.contents))
      if (n.store instanceof MemoryStore && !n.store.sent) finished(name, n.store);
    postMessage({type: 'done', big, seconds: (performance.now() - start) / 1000, crcSeconds: crcTime / 1000,
                 heap: m.HEAPU8.length});
  } catch (e) {
    postMessage({type: 'error', message: String(e && e.stack || e)});
  }
};
