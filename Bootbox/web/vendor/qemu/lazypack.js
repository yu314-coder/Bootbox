/* Bootbox lazy guest pack.
 *
 * A guest pack (qemu-system-*.data) is one file holding the BIOS, kernel, ROMs, the guest disk
 * (rootfs.bin, 600-900 MB) and sometimes a RAM snapshot (Android's vm.state, 1.2 GB). Emscripten's
 * stock loader fetches the WHOLE pack into page memory before QEMU starts - up to 1.9 GB of
 * JavaScript memory on top of the engine's heap. On an iPad that transfer died with
 * "TypeError: Load failed" and the guest never booted.
 *
 * When the server can serve byte ranges of the pack (Bootbox's LocalServer once the pack has
 * been expanded on disk), this loader instead:
 *   - fetches each small file (<= SMALL bytes) with one Range request, as before into MEMFS;
 *   - turns each big file into a MEMFS node whose reads fetch pieces (256 KB of a disk, 1 MB of a snapshot) on
 *     demand with a synchronous Range request, keeping at most CACHE_MB of them (LRU). QEMU's file I/O is
 *     proxied to the page's main thread, which may do synchronous XHR; binary data comes back
 *     through the x-user-defined charset. Writes go to private copies of the touched 64 KB blocks,
 *     so a writable disk behaves as before (changes last until the guest stops).
 * Anything else (a server without Range, e.g. the gzip-on-the-fly path) keeps the stock loader.
 */
(function () {
  const SMALL = 16 << 20;          // files up to this size are fetched whole (a 37 MB kernel would stay in memory for nothing)
  const CHUNK = 1 << 20;           // on-demand read size of a RAM snapshot (read front to back)
  const DISK_CHUNK = 256 << 10;    // ... and of a disk (read here and there: every read leaves ~3x its size as garbage)
  const BLOCK = 64 << 10;          // written data is kept in pieces of this size (a qcow2 disk writes a few KB here and there)
  const CACHE_MB = 32;             // clean data kept in memory per disk (iPad memory limit; the guest kernel
                                   // caches what it re-reads anyway)

  // Does `url` answer a Range request with 206? (LocalServer only does for an expanded pack.)
  async function probe(url) {
    try {
      const r = await fetch(url, { headers: { Range: "bytes=0-0" }, cache: "no-store" });
      const ok = r.status === 206;
      try { await r.arrayBuffer(); } catch (e) {}
      return ok;
    } catch (e) { return false; }
  }

  // One synchronous Range read [start, end), main thread or worker. Binary comes back through the
  // x-user-defined charset (byte b -> U+0000..007F or U+F780..F7FF). Text decoding sniffs a BOM BEFORE
  // honouring that charset, so a range that happens to begin with FE FF / FF FE / EF BB BF is decoded
  // as UTF-16/UTF-8 instead (seen: 524287 chars for 1 MB). Any such mis-decode is detected (length or
  // an out-of-range char) and the range re-requested starting a byte or two earlier, so it no longer
  // begins with a BOM; the extra leading bytes are dropped. (Lazy files never start at offset 0.)
  // A read that gets no answer is repeated: in the background iOS cuts the connection to the app's own server
  // (each try then ends after WebKit's 10 s), and an exception here would leave the engine thread that asked
  // waiting for good - programs hung after a return to the app. After GIVE_UP_MS of trying the guest gets a
  // disk error (time spent suspended does not count: one try counts as 11 s at most).
  const GIVE_UP_MS = 120000;
  let eio = null;                  // makes the engine's own "I/O error" exception (install)
  function rangeRequest(url, from, to) {
    for (let spent = 0, pause = 20; ;) {
      const t = performance.now(), x = new XMLHttpRequest();
      let err = null;
      try {
        x.open("GET", url, false);
        x.overrideMimeType("text/plain; charset=x-user-defined");
        x.setRequestHeader("Range", "bytes=" + from + "-" + (to - 1));
        x.send(null);
      } catch (e) { err = e; }
      if (!err && x.status) return x;
      if (!spent) { try { console.log("[disk] no answer at " + from + ", trying again: " + ((err && err.message) || "no status")); } catch (e) {} }
      for (const u = performance.now() + pause; performance.now() < u;) { /* this thread may not sleep */ }
      pause = Math.min(250, pause * 2);
      spent += Math.min(11000, performance.now() - t);
      if (spent > GIVE_UP_MS) throw (eio ? eio() : (err || new Error("lazy pack: no answer at " + from)));
    }
  }
  function syncRange(url, start, end) {
    for (let pre = 0; pre <= 4 && pre <= start; pre++) {
      const x = rangeRequest(url, start - pre, end);
      if (x.status !== 206 && x.status !== 200) throw new Error("lazy pack read HTTP " + x.status + " at " + start);
      const s = x.responseText, want = end - start + pre;
      if (s.length !== want) continue;
      const out = new Uint8Array(end - start);
      let ok = true;
      for (let i = pre; i < want; i++) {
        const c = s.charCodeAt(i);
        if (c > 0x7f && (c < 0xf780 || c > 0xf7ff)) { ok = false; break; }
        out[i - pre] = c & 0xff;
      }
      if (ok) return out;
    }
    throw new Error("lazy pack: could not read " + start + "-" + end + " as binary");
  }

  // Read progress, for the "loading…" status while a guest boots: the furthest byte read of each
  // lazy file (a RAM snapshot is read front to back) and the total fetched.
  const stats = { files: [], fetched: 0 };
  const GC_EVERY = 32 << 20;
  let gcAt = 0;
  function progress() {
    const snap = stats.files.find((f) => /vm\.state$/.test(f.name));
    return { snapshot: snap ? { read: snap.top, size: snap.size } : null, fetched: stats.fetched };
  }

  // Turn MEMFS node `node` into a window [base, base + size) of the pack at `url`.
  function makeLazy(node, url, base, size, name) {
    // A RAM snapshot (vm.state) is read once, front to back: keep almost nothing of it cached.
    const snap = /vm\.state$/.test(name || ""), PIECE = snap ? CHUNK : DISK_CHUNK;
    const keep = snap ? 2 : ((self.BootboxLazyPack.cacheMB || CACHE_MB) << 20) / PIECE;
    const st = { name: name || "", size, top: 0 };
    stats.files.push(st);
    const cache = new Map();     // chunk index -> clean bytes (Map order = LRU)
    const dirty = new Map();     // block index -> privately written bytes (never evicted)
    let packEnd = size;          // bytes still backed by the pack (a truncate can lower it)
    const chunk = (ci) => {
      let c = cache.get(ci);
      if (c) { cache.delete(ci); cache.set(ci, c); return c; }
      const s = ci * PIECE, e = Math.min(packEnd, s + PIECE);
      c = syncRange(url, base + s, base + e);
      stats.fetched += c.length;
      // Every chunk leaves its response text and an evicted chunk behind, and this page's collector is in
      // no hurry (it counts the guest's memory as its own): reading Android's 1.3 GB snapshot peaked at
      // 6 GB. __bbGcNow (engine/gcpatch.py) collects at once.
      if (stats.fetched - gcAt >= GC_EVERY) { gcAt = stats.fetched; if (self.__bbGcNow) self.__bbGcNow(); }
      cache.set(ci, c);
      if (cache.size > keep) cache.delete(cache.keys().next().value);
      return c;
    };
    // Copy [p, p + n) of the pack (inside one chunk) to `dst`; bytes past the pack read as zeros.
    const fromPack = (dst, at, p, n) => {
      const have = Math.max(0, Math.min(n, packEnd - p));
      if (have) { const o = p % PIECE; dst.set(chunk(Math.floor(p / PIECE)).subarray(o, o + have), at); }
      if (have < n) dst.fill(0, at + have, at + n);
    };
    const ops = node.stream_ops;
    node.usedBytes = size;
    node.contents = null;
    node.stream_ops = Object.assign({}, ops, {
      // `buffer` is emscripten's heap view (an Int8Array): copy through a byte view of the same
      // memory so TypedArray.set is a plain memcpy, not an element-wise Int8<->Uint8 conversion.
      read(stream, buffer, offset, length, position) {
        if (position >= node.usedBytes) return 0;
        const n = Math.min(length, node.usedBytes - position);
        if (position + n > st.top) st.top = position + n;
        const dst = new Uint8Array(buffer.buffer, buffer.byteOffset + offset, n);
        let done = 0;
        while (done < n) {
          const p = position + done;
          if (!dirty.size) {                                       // nothing written: whole chunks
            const k = Math.min(n - done, PIECE - p % PIECE);
            fromPack(dst, done, p, k); done += k; continue;
          }
          const bi = Math.floor(p / BLOCK), o = p - bi * BLOCK, d = dirty.get(bi);
          const k = Math.min(n - done, BLOCK - o);
          if (d) dst.set(d.subarray(o, o + k), done); else fromPack(dst, done, p, k);
          done += k;
        }
        return n;
      },
      // Writes may GROW the file: a qcow2 disk (Android's /data) appends newly allocated clusters at
      // its end. Throwing there (as this did) failed every write that needed new space - the guest
      // saw I/O errors on /data and apps hung. Grown bytes live only in `dirty` (zero-filled blocks).
      write(stream, buffer, offset, length, position) {
        const src = new Uint8Array(buffer.buffer, buffer.byteOffset + offset, length);
        let done = 0;
        while (done < length) {
          const p = position + done, bi = Math.floor(p / BLOCK), o = p - bi * BLOCK;
          const k = Math.min(length - done, BLOCK - o);
          let c = dirty.get(bi);
          if (!c) {
            c = new Uint8Array(BLOCK);
            if (k < BLOCK) fromPack(c, 0, bi * BLOCK, BLOCK);
            dirty.set(bi, c);
          }
          c.set(src.subarray(done, done + k), o);
          done += k;
        }
        if (position + length > node.usedBytes) node.usedBytes = position + length;
        return length;
      },
      allocate(stream, offset, length) {   // fallocate: just extend the logical size
        if (offset + length > node.usedBytes) node.usedBytes = offset + length;
      },
      mmap() { throw new Error("lazy pack: mmap is not supported"); },
    });
    // ftruncate must not fall through to MEMFS (it would allocate node.contents = the whole file).
    const nops = node.node_ops;
    node.node_ops = Object.assign({}, nops, {
      setattr(n, attr) {
        if (attr.size !== undefined && attr.size !== null) {
          const sz = attr.size;
          if (sz < node.usedBytes) {
            if (sz < packEnd) { packEnd = sz; cache.clear(); }
            for (const bi of [...dirty.keys()]) if (bi * BLOCK >= sz) dirty.delete(bi);
            const tail = dirty.get(Math.floor(sz / BLOCK));
            if (tail) tail.fill(0, sz % BLOCK);
          }
          node.usedBytes = sz;
          attr = Object.assign({}, attr); delete attr.size;
        }
        return nops.setattr(n, attr);
      },
    });
  }

  // Create every file of the pack in MEMFS. Small ones are fetched now (resolves when done).
  async function install(Module, url, files) {
    const FS = Module.FS;
    if (FS.ErrnoError) eio = () => new FS.ErrnoError(29);   // EIO
    await Promise.all(files.map(async (f) => {
      const size = f.end - f.start;
      const slash = f.filename.lastIndexOf("/");
      const dir = f.filename.slice(0, slash) || "/", name = f.filename.slice(slash + 1);
      if (size <= SMALL) {
        const r = await fetch(url, { headers: { Range: "bytes=" + f.start + "-" + (f.end - 1) }, cache: "no-store" });
        if (r.status !== 206) throw new Error("lazy pack: " + f.filename + " HTTP " + r.status);
        const data = new Uint8Array(await r.arrayBuffer());
        if (data.length !== size) throw new Error("lazy pack: " + f.filename + " short (" + data.length + "/" + size + ")");
        Module.FS_createDataFile(dir, name, data, true, true, true);
      } else {
        Module.FS_createDataFile(dir, name, new Uint8Array(0), true, true, true);
        makeLazy(FS.lookupPath(f.filename).node, url, f.start, size, name);
      }
    }));
  }

  self.BootboxLazyPack = { probe, install, makeLazy, progress, SMALL, CHUNK, cacheMB: 0 };
})();
