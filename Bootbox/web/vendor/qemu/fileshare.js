/* BootboxShare - keeps one folder, Files app > Bootbox > Shared, in step with the running system.
 *
 *   Shared/…            <-> Linux: /share (also ~/Shared)      Android: Download
 *   Shared/Linux/…       <- files made in the Linux home folder, and in Windows (Wine) documents
 *   Shared/Android/…     <- Android's Pictures, Camera (DCIM), Documents, Movies, Music, Recordings
 *
 * A guest's own disk is thrown away when it stops, so the last two are also the way back: they are copied
 * into the guest again on the next start. Nothing is ever deleted on either side: a file deleted in one
 * place stays in the other, and a file changed in both keeps both versions.
 *
 * Linux files cross through the engine's 9p folder; a small script in the guest (AGENT) watches the home
 * folder. Android files cross over adb (the in-app netstack's /adb pipe): its sync service for the
 * contents, a shell command for the listings.
 *
 *   const s = BootboxShare.start({ kind: "linux" | "android", fs, net, phone, onEvent(text, ok) });
 *   s.panel(host); s.flush(ms); s.stop();
 *   BootboxShare.linuxBoot(FS)   before the guest starts: writes the guest-side scripts
 */
(function () {
  "use strict";
  const MB = 1048576, enc = new TextEncoder(), dec = new TextDecoder();
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const nfc = (s) => { try { return s.normalize("NFC"); } catch (e) { return s; } };
  const base = (p) => p.slice(p.lastIndexOf("/") + 1);
  const okPath = (p) => !!p && p.length < 900 && !/[\0-\x1f\x7f]/.test(p) && !/\.part$/i.test(p) &&
    p.split("/").every((x) => x && x[0] !== ".");
  const human = (n) => n < 1024 ? n + " B" : n < MB ? Math.round(n / 1024) + " KB" : (n / MB).toFixed(n < 10 * MB ? 1 : 0) + " MB";
  const q = (s) => "'" + s.replace(/'/g, "'\\''") + "'";

  // ---- the iPad's side -------------------------------------------------------------------------------
  const HDR = { "X-Bootbox": "1" };
  const urlOf = (p) => "/shared/" + p.split("/").map(encodeURIComponent).join("/");
  const host = {
    async list() {
      const l = await window.Bridge.call("binary", "sharedList");
      return (Array.isArray(l) ? l : []).filter((f) => okPath(f.p)).map((f) => ({ p: f.p, s: f.s, m: f.m }));
    },
    async read(p, from, to) {   // [from, to)
      if (to <= from) return new Uint8Array(0);
      const r = await fetch(urlOf(p), { headers: Object.assign({ Range: "bytes=" + from + "-" + (to - 1) }, HDR), cache: "no-store" });
      if (!r.ok) throw new Error("can't read " + p);
      return new Uint8Array(await r.arrayBuffer());
    },
    // one file, in pieces: push(bytes) as often as needed, then end(mtime in ms)
    writer(p) {
      let off = 0, held = [], n = 0;
      const post = async (last, mtime) => {
        const r = await fetch(urlOf(p) + "?off=" + off + (last ? "&last=1" + (mtime ? "&mtime=" + Math.round(mtime) : "") : ""),
          { method: "POST", headers: HDR, body: new Blob(held) });
        if (!r.ok) throw new Error("can't save " + p + " (" + r.status + ")");
        off += n; held = []; n = 0;
      };
      return {
        async push(b) { held.push(b); n += b.length; if (n >= 2 * MB) await post(false); },
        async end(mtime) { await post(true, mtime); return off; },
      };
    },
  };

  // ---- Linux -----------------------------------------------------------------------------------------
  const BOX = "/share/.bootbox";
  // Started before the image's own start command. sh, because the images carry busybox.
  const START = "#!/bin/sh\nsh " + BOX + "/agent.sh </dev/null >/dev/null 2>&1 &\n[ -x \"$1\" ] && exec \"$@\"\nexec /bin/sh -l\n";
  // out/ and in/ hold home/… (the home folder) and windows/… (Wine's Documents, Desktop, Downloads, Pictures).
  // The list of files (size, time, name) is compared with the previous one, so a file that keeps an old
  // date (unpacked, downloaded) is noticed too. Hidden files, development trees and files over 64 MB stay out.
  const AGENT = `#!/bin/sh
B=${BOX}; H=/root; W=/root/.wine/drive_c/users/root; T=/tmp/.bb-files; mkdir -p $T $B/out
[ -e $H/Shared ] || ln -s /share $H/Shared
scan() {
  ( cd $H && find . -mindepth 1 \\( -name '.*' -o -name Shared -o -name node_modules -o -name __pycache__ -o -name site-packages \\) -prune \\
      -o -type f -size -131072 -exec stat -c 'home %s %Y %n' {} + 2>/dev/null | sed 's|^\\(home [0-9]* [0-9]* \\)\\./|\\1|'
    for d in Documents Desktop Downloads Pictures; do
      [ -d $W/$d ] && [ ! -L $W/$d ] && cd $W && find $d -name '.*' -prune -o -type f ! -name desktop.ini -size -131072 -exec stat -c 'windows %s %Y %n' {} + 2>/dev/null
    done ) | head -n 3000 | sort
}
scan > $T/old
n=0; while [ ! -e $B/ready ] && [ $n -lt 180 ]; do sleep 1; n=$((n+1)); done
if [ -d $B/in ]; then
  [ -d $B/in/home ] && cp -Rp $B/in/home/. $H/ 2>/dev/null
  [ -d $B/in/windows ] && [ -d $W ] && cp -Rp $B/in/windows/. $W/ 2>/dev/null
  ( cd $B/in && find . -type f | sed 's|^\\./||' ) > $T/in; rm -rf $B/in
  scan > $T/now; awk 'NR==FNR{r[$0]=1;next}{k=$1; l=$0; sub(/^[^ ]+ [^ ]+ [^ ]+ /,"",l); if ((k "/" l) in r) print}' $T/in $T/now > $T/add
  sort -u $T/old $T/add > $T/o2; mv $T/o2 $T/old
fi
n=0
while :; do
  sleep 2; n=$((n+1)); ask=
  [ -e $B/ask ] && ask=1
  if [ -z "$ask" ]; then
    [ $n -lt 8 ] && continue
    busy=; for f in /tmp/.bb-bench/*; do [ -e "$f" ] && kill -0 "\${f##*/}" 2>/dev/null && busy=1; done
    [ -n "$busy" ] && continue
  fi
  n=0; scan > $T/new
  if ! cmp -s $T/old $T/new; then
    awk 'NR==FNR{s[$0]=1;next}!($0 in s)' $T/old $T/new | while IFS= read -r l; do
      k=\${l%% *}; l=\${l#* }; l=\${l#* }; f=\${l#* }
      [ $k = home ] && src="$H/$f" || src="$W/$f"
      dst="$B/out/$k/$f"; mkdir -p "\${dst%/*}" && cp -p "$src" "$B/out/.tmp" && mv "$B/out/.tmp" "$dst"
    done
    mv $T/new $T/old
  fi
  [ -n "$ask" ] && rm -f $B/ask
done
`;
  function mkdirs(FS, dir) {
    let cur = "";
    for (const part of dir.split("/").filter(Boolean)) { cur += "/" + part; try { FS.mkdir(cur); } catch (e) {} }
  }
  function linuxBoot(FS) {
    mkdirs(FS, BOX);
    FS.writeFile(BOX + "/start.sh", START); FS.writeFile(BOX + "/agent.sh", AGENT);
    return "e:/bin/sh\nc:" + BOX + "/start.sh /usr/local/bin/xstart\n";   // for /pack/info (cmd/init parseInfo)
  }

  const SKIP = ["Linux", "Android", "winetest4.sh", "cpuztest.sh", "gpubench.sh"];   // the last three: the terminal panel's own scripts
  function linuxGuest() {
    const FS = self.Module.FS;
    // host path -> engine path. Shared/Linux/home and /windows are not live folders: they go through in/ and out/.
    const dir = (m) => (m & 0o170000) === 0o040000, reg = (m) => (m & 0o170000) === 0o100000;
    function walk(root, cb) {
      const go = (abs, rel, depth) => {
        let names; try { names = FS.readdir(abs); } catch (e) { return; }
        for (const n of names) {
          if (n[0] === "." || (!rel && root === "/share" && SKIP.includes(n))) continue;
          let st; try { st = FS.lstat(abs + "/" + n); } catch (e) { continue; }
          const r = rel ? rel + "/" + n : n;
          if (dir(st.mode)) { if (depth < 20) go(abs + "/" + n, r, depth + 1); }
          else if (reg(st.mode) && okPath(r)) cb(r, st);
        }
      };
      go(root, "", 0);
    }
    return {
      name: "Linux", own: "Linux/", maxFile: 128 * MB, maxAll: 256 * MB, every: 3000,
      ready: async () => true,
      takes(p) { return !p.startsWith("Android/") && !(this.restored && p.startsWith("Linux/")); },   // Linux/…: only at the start
      async list() {
        const l = [], now = Date.now();
        walk("/share", (r, st) => l.push({ p: r, s: st.size, m: +st.mtime, busy: now - +st.mtime < 2500 }));
        // out/: a finished copy the guest made for us; taken away once it is saved
        walk(BOX + "/out", (r, st) => l.push({ p: "Linux/" + r, s: st.size, m: +st.mtime, once: BOX + "/out/" + r }));
        return l;
      },
      async pull(f, w) {
        const abs = f.once || "/share/" + f.p, st = FS.open(abs, "r");
        try {
          for (let at = 0; at < f.s;) {
            const b = new Uint8Array(Math.min(MB, f.s - at)), n = FS.read(st, b, 0, b.length, at);
            if (n <= 0) break;
            await w.push(b.subarray(0, n)); at += n;
          }
        } finally { FS.close(st); }
        if (f.once) { const now = FS.stat(abs); if (now.size === f.s && +now.mtime === f.m) FS.unlink(abs); }
      },
      async push(p, size, mtime) {
        const own = p.startsWith("Linux/"), abs = own ? BOX + "/in/" + p.slice(6) : "/share/" + p;
        if (own && !/^Linux\/(home|windows)\//.test(p)) return null;
        mkdirs(FS, abs.slice(0, abs.lastIndexOf("/")));
        const tmp = abs.slice(0, abs.lastIndexOf("/") + 1) + ".bb-part", st = FS.open(tmp, "w");
        try { for (let at = 0; at < size; at += MB) { const b = await host.read(p, at, Math.min(size, at + MB)); FS.write(st, b, 0, b.length, at); } }
        finally { FS.close(st); }
        FS.utime(tmp, mtime, mtime); FS.rename(tmp, abs);
        const s = FS.stat(abs);
        return { s: s.size, m: +s.mtime };
      },
      started() { this.restored = true; FS.writeFile(BOX + "/ready", "1\n"); },
      async collect(ms) {   // have the guest look now, and wait for it
        try { FS.writeFile(BOX + "/ask", "1\n"); } catch (e) { return; }
        for (const end = Date.now() + ms; Date.now() < end;) {
          await sleep(200);
          try { FS.lstat(BOX + "/ask"); } catch (e) { return; }
        }
      },
    };
  }

  // ---- Android: adb over the netstack's pipe -----------------------------------------------------------
  const CNXN = 0x4e584e43, OPEN = 0x4e45504f, OKAY = 0x59414b4f, CLSE = 0x45534c43, WRTE = 0x45545257;
  // One connection, one service at a time per stream; a stream reads and writes plain bytes.
  function adbConnect(url, ms) {
    return new Promise((resolve, reject) => {
      const ws = new WebSocket(url); ws.binaryType = "arraybuffer";
      const streams = new Map(); let next = 1, max = 4096, chunks = [], have = 0, dead = false;
      const die = (why) => { if (dead) return; dead = true; clearTimeout(t); streams.forEach((s) => s._end()); streams.clear(); try { ws.close(); } catch (e) {} reject(new Error(why)); };
      const t = setTimeout(() => die("Android does not answer yet"), ms || 8000);
      const send = (cmd, a, b, data) => {
        const d = data || new Uint8Array(0), out = new Uint8Array(24 + d.length), h = new DataView(out.buffer);
        let sum = 0; for (let i = 0; i < d.length; i++) sum = (sum + d[i]) >>> 0;
        [cmd, a, b, d.length, sum, (cmd ^ 0xffffffff) >>> 0].forEach((v, i) => h.setUint32(i * 4, v >>> 0, true));
        out.set(d, 24); if (ws.readyState === 1) ws.send(out);
      };
      const take = (n) => {   // n bytes off the front of the received pieces
        const out = new Uint8Array(n); let at = 0;
        while (at < n) { const c = chunks[0], k = Math.min(c.length, n - at); out.set(c.subarray(0, k), at); at += k; if (k === c.length) chunks.shift(); else chunks[0] = c.subarray(k); }
        have -= n; return out;
      };
      function open(service) {
        const id = next++; let remote = 0, ended = false, inq = [], wakeR = null, wakeW = null, credit = false, opened, failed;
        const isOpen = new Promise((res, rej) => { opened = res; failed = rej; });
        const wake = () => { if (wakeR) { const w = wakeR; wakeR = null; w(); } if (wakeW) { const w = wakeW; wakeW = null; w(); } };
        const s = {
          _okay(r) { if (!remote) { remote = r; opened(); } credit = true; wake(); },
          _data(d) { inq.push(d); wake(); },
          _end() { if (ended) return; ended = true; if (!remote) failed(new Error("Android refused " + service.slice(0, 20))); wake(); },
          async write(b) {
            await isOpen;
            for (let at = 0; at < b.length;) {
              while (!credit && !ended) await new Promise((r) => { wakeW = r; });
              if (ended) throw new Error("connection to Android lost");
              credit = false; const k = Math.min(max, b.length - at); send(WRTE, id, remote, b.subarray(at, at + k)); at += k;
            }
          },
          async some() {   // the next piece, or null at the end. The answer to the sender is what paces it.
            await isOpen;
            while (!inq.length && !ended) await new Promise((r) => { wakeR = r; });
            if (!inq.length) return null;
            const d = inq.shift(); if (d.rest) return d.rest;      // the rest of a piece already answered
            if (!ended) send(OKAY, id, remote);
            return d;
          },
          async exactly(n) {
            const out = new Uint8Array(n); let at = 0;
            while (at < n) {
              const d = await s.some(); if (!d) throw new Error("connection to Android lost");
              const k = Math.min(d.length, n - at); out.set(d.subarray(0, k), at); at += k;
              if (k < d.length) inq.unshift({ rest: d.subarray(k) });
            }
            return out;
          },
          close() { if (!ended) { send(CLSE, id, remote); ended = true; } streams.delete(id); wake(); },
        };
        streams.set(id, s); isOpen.catch(() => {}); send(OPEN, id, 0, enc.encode(service + "\0"));
        return s;
      }
      ws.onopen = () => send(CNXN, 0x01000001, 256 * 1024, enc.encode("host::features=shell_v2,cmd\0"));
      ws.onclose = () => die("connection to Android closed");
      ws.onerror = () => die("can't reach Android");
      ws.onmessage = (e) => {
        const u = new Uint8Array(e.data); chunks.push(u); have += u.length;
        while (have >= 24) {
          const h = new DataView(take(24).buffer), len = h.getUint32(12, true);
          if (have < len) { const b = new Uint8Array(h.buffer); chunks.unshift(b); have += 24; return; }
          const cmd = h.getUint32(0, true), a = h.getUint32(4, true), b = h.getUint32(8, true), d = take(len), s = streams.get(b);
          if (cmd === CNXN) { max = Math.min(256 * 1024, a ? b : 4096); clearTimeout(t); resolve({ open, get dead() { return dead; }, close: () => die("closed") }); }
          else if (cmd === OKAY) { if (s) s._okay(a); }
          else if (cmd === WRTE) { if (s) s._data(d); else send(CLSE, 0, a); }
          else if (cmd === CLSE) { if (s) { s._end(); streams.delete(b); } }
        }
      };
    });
  }
  // sync service: a 4-letter id and a little-endian length, then the bytes
  function syncMsg(id, n, data) {
    const d = typeof data === "string" ? enc.encode(data) : data || new Uint8Array(0), out = new Uint8Array(8 + d.length);
    out.set(enc.encode(id), 0); new DataView(out.buffer).setUint32(4, n === null ? d.length : n, true); out.set(d, 8);
    return out;
  }

  const SD = "/data/media/0/", SDCARD = "/storage/emulated/0/";   // the same files: straight from the disk (listing, reading) / the way apps see them (writing)
  const A_DIRS = ["Pictures", "DCIM", "Documents", "Movies", "Music", "Recordings"];
  function androidGuest(url, phone) {
    let conn = null;
    const adb = async () => { if (!conn || conn.dead) conn = await adbConnect(url); return conn; };
    async function run(cmd, ms) {
      const s = (await adb()).open("exec:" + cmd); let out = [], late = false;
      const t = setTimeout(() => { late = true; s.close(); }, ms || 60000);
      try { for (let d; (d = await s.some());) out.push(d); } finally { clearTimeout(t); s.close(); }
      if (late) throw new Error("Android took too long");
      return dec.decode(new Uint8Array(await new Blob(out).arrayBuffer()));
    }
    const inGuest = (p) => p.startsWith("Android/") ? p.slice(8) : "Download/" + p;
    const changed = new Set();   // top folders with new files the media library has not been told about
    const onHost = (g) => g.startsWith("Download/") ? g.slice(9) : "Android/" + g;
    return {
      name: "Android", own: "Android/", maxFile: (phone ? 64 : 256) * MB, maxAll: (phone ? 96 : 400) * MB, every: 15000, run,
      ready: async () => { try { return /1/.test(await run("getprop sys.boot_completed", 8000)); } catch (e) { return false; } },
      takes: (p) => !p.startsWith("Linux/") && (!p.startsWith("Android/") || A_DIRS.includes(p.split("/")[1])) && !/["*:<>?\\|]/.test(p),
      async list() {
        const t = await run("cd " + SD + " && date +%s && find Download " + A_DIRS.join(" ") +
          " -name '.*' -prune -o -type f -exec stat -c '%s %Y %n' {} + 2>/dev/null | head -n 5000; echo @@end");
        if (!/@@end\s*$/.test(t)) throw new Error("listing cut short");
        const lines = t.split("\n"), now = +lines[0] || 0, l = [];
        for (const x of lines.slice(1)) {
          const m = /^(\d+) (\d+) (.+)$/.exec(x); if (!m) continue;
          const p = onHost(m[3]); if (!okPath(p) || (m[3].startsWith("Download/") && /^(Linux|Android)\//.test(p))) continue;
          l.push({ p, s: +m[1], m: +m[2] * 1000, busy: now - +m[2] >= 0 && now - +m[2] < 4 });
        }
        return l;
      },
      async pull(f, w) {
        const s = (await adb()).open("sync:");
        try {
          await s.write(syncMsg("RECV", null, SD + inGuest(f.p)));
          for (;;) {
            const h = await s.exactly(8), id = dec.decode(h.subarray(0, 4)), n = new DataView(h.buffer).getUint32(4, true);
            if (id === "DONE") break;
            const d = await s.exactly(n);
            if (id !== "DATA") throw new Error(dec.decode(d));
            await w.push(d);
          }
        } finally { s.close(); }
      },
      async push(p, size, mtime) {
        const s = (await adb()).open("sync:"), sec = Math.floor(mtime / 1000), g = inGuest(p);
        try {
          await s.write(syncMsg("SEND", null, SDCARD + g + ",33204"));
          for (let at = 0; at < size; at += MB) {
            const b = await host.read(p, at, Math.min(size, at + MB));
            for (let i = 0; i < b.length; i += 65536) { const c = b.subarray(i, i + 65536); await s.write(syncMsg("DATA", null, c)); }
          }
          await s.write(syncMsg("DONE", sec));
          const h = await s.exactly(8);
          if (dec.decode(h.subarray(0, 4)) !== "OKAY") throw new Error(dec.decode(await s.exactly(new DataView(h.buffer).getUint32(4, true))));
        } finally { s.close(); }
        changed.add(g.split("/")[0]);
        return { s: size, m: sec * 1000 };
      },
      // Gallery and other apps only show what the media library lists: one scan request per folder, not per file
      async pushed() {
        const dirs = [...changed]; changed.clear();
        if (dirs.length) await run("for d in " + dirs.join(" ") + "; do cmd activity broadcast --user 0 -a android.intent.action.MEDIA_SCANNER_SCAN_FILE" +
          " -n com.android.providers.media.module/com.android.providers.media.MediaReceiver -d file://" + SDCARD + "$d; done >/dev/null 2>&1");
      },
      started() {},
      async collect() {},
      async install(p) {
        const f = q(SD + inGuest(p)), t = await run("cmd package install -r -S $(stat -c %s " + f + ") < " + f + " 2>&1", 600000);
        if (!/Success/.test(t)) throw new Error((/\[([^\]]+)\]/.exec(t) || [0, t.trim().slice(0, 160) || "no answer"])[1]);
      },
      stop() { try { conn && conn.close(); } catch (e) {} },
    };
  }

  // ---- keeping the two in step --------------------------------------------------------------------------
  function start(opts) {
    const guest = opts.kind === "android" ? androidGuest(opts.net + "/adb", opts.phone) : linuxGuest();
    const began = Date.now() - 60000, sig = (f) => f.s + ":" + f.m;
    const seen = new Map();     // path -> { h: iPad signature, g: guest signature } as of the last copy
    const tooBig = new Map(), failed = new Map(), saved = new Map();   // path -> size / text / time
    let hostFiles = [], first = true, unfinished = 0, stopped = false, busy = null, note = "Waiting for " + guest.name + "…", timer = 0, view = null;
    const say = (t, ok) => { note = t; try { opts.onEvent && opts.onEvent(t, ok); } catch (e) {} if (view) view(); };
    const rec = (k) => { let r = seen.get(k); if (!r) seen.set(k, r = {}); return r; };

    async function save(f, as) {
      const w = host.writer(as || f.p);
      await guest.pull(f, w);
      return w.end(f.m);
    }
    async function pass() {
      if (first && !(await guest.ready())) return;
      let list = await host.list(); hostFiles = list;
      let inN = 0, outN = 0, outName = "", all = 0, bad = "";
      const H = new Map(list.map((f) => [nfc(f.p), f]));
      const G = new Map(), fromGuest = await guest.list();
      for (const f of fromGuest) if (!f.once) G.set(nfc(f.p), f);

      // guest -> iPad
      unfinished = 0;
      for (const f of fromGuest) {
        if (stopped) return;
        const k = nfc(f.p), r = rec(k), h = H.get(k);
        if (!f.once && r.g === sig(f)) continue;
        if (f.busy) { unfinished++; continue; }      // still being written
        if (first && !f.once && opts.kind === "android" && f.m < began) { r.g = sig(f); if (h) r.h = undefined; continue; }   // came with the image
        if (f.s > 1024 * MB) { tooBig.set(k, f.s); continue; }
        try {
          let as = f.p;
          if (h && r.h !== sig(h)) {   // changed on both sides
            if (!f.once && h.s === f.s && Math.abs(h.m - f.m) < 2000) { r.h = sig(h); r.g = sig(f); continue; }
            const dot = base(f.p).lastIndexOf("."), at = dot > 0 ? f.p.length - base(f.p).length + dot : f.p.length;
            as = f.p.slice(0, at) + " (from " + guest.name + ")" + f.p.slice(at);
          }
          await save(f, as); failed.delete(k);
          r.g = sig(f); outN++; outName = base(as); saved.set(as, Date.now());
          if (as === f.p) r.fresh = true;
        } catch (e) { const why = String((e && e.message) || e); if (failed.get(k) !== why) bad = base(f.p) + ": " + why; failed.set(k, why); }
      }
      if (outN) { list = hostFiles = await host.list(); for (const f of list) { const r = rec(nfc(f.p)); if (r.fresh) { r.h = sig(f); r.fresh = false; } } }

      // iPad -> guest
      for (const f of list) {
        if (stopped) return;
        const k = nfc(f.p), r = rec(k);
        if (!guest.takes(f.p)) continue;
        if (r.h === sig(f)) { if (!tooBig.has(k)) all += f.s; continue; }
        if (f.s > guest.maxFile || all + f.s > guest.maxAll) { tooBig.set(k, f.s); r.h = sig(f); continue; }
        tooBig.delete(k); all += f.s;
        if (first && !G.has(k) && inN === 0) say("Copying your files into " + guest.name + "…");
        try {
          const g = await guest.push(f.p, f.s, f.m);
          r.h = sig(f); failed.delete(k);
          if (g) { r.g = sig(g); inN++; }
        } catch (e) { r.tries = (r.tries || 0) + 1; if (r.tries > 3) r.h = sig(f); failed.set(k, String((e && e.message) || e)); }
      }
      if (first) { first = false; guest.started(); }
      if (inN && guest.pushed) try { await guest.pushed(); } catch (e) { console.log("[share] media library not updated: " + ((e && e.message) || e)); }
      if (outN) say("✓ Saved " + (outN === 1 ? outName : outN + " files") + " to the Shared folder", true);
      else if (inN) say("✓ " + (inN === 1 ? "1 file" : inN + " files") + " copied into " + guest.name, true);
      if (bad) { console.log("[share] not saved: " + bad); say("Not saved - " + bad, false); }
      else if (outN || inN) { /* said above */ }
      else if (/^(Waiting|Copying)/.test(note)) say("Up to date");
      else if (view) view();
    }
    const go = () => {
      if (busy) return busy;
      clearTimeout(timer);
      return (busy = pass().catch((e) => { console.log("[share] " + ((e && e.message) || e)); }).then(() => {
        busy = null; if (!stopped) timer = setTimeout(go, first ? 4000 : view && opts.kind === "android" ? 5000 : guest.every);
      }));
    };
    timer = setTimeout(go, opts.kind === "android" ? 12000 : 500);
    const onHide = () => { if (document.visibilityState === "hidden") { guest.collect(1500).then(go); } };
    document.addEventListener("visibilitychange", onHide);

    async function flush(ms) {   // everything the guest has made so far, saved now (at most ms)
      if (first) return;
      const end = Date.now() + ms, work = (async () => {
        await guest.collect(Math.min(ms, 6000)); if (busy) await busy; await go();
        while (unfinished && Date.now() < end) { await sleep(1200); await go(); }
      })();
      await Promise.race([work, sleep(ms)]);
    }
    async function add(files) {   // picked on the iPad: into the Shared folder, then on to the guest
      let n = 0;
      for (const f of files) {
        const name = f.name.replace(/[\/\0-\x1f]/g, "_").replace(/^\.+/, "") || "file";
        say("Adding " + name + "…");
        try {
          const w = host.writer(name);
          for (let at = 0; at < f.size; at += 2 * MB) await w.push(new Uint8Array(await f.slice(at, at + 2 * MB).arrayBuffer()));
          await w.end(f.lastModified || Date.now()); n++;
        } catch (e) { say("Could not add " + name + ": " + ((e && e.message) || e), false); return; }
      }
      if (n && first) say(n + " added. " + guest.name + " gets " + (n === 1 ? "it" : "them") + " when it has started.");
      if (busy) await busy; await go();
    }

    // ---- the Files panel ----
    function panel(parent) {
      const old = parent.querySelector(".bb-files"); if (old) { old.__close(); return; }
      const el = document.createElement("div"); el.className = "bb-files"; el.style.setProperty("cursor", "auto", "important");
      el.innerHTML = `<style>
        .bb-files,.bb-files div{color:#e6e6ea;white-space:normal;font:14px/1.45 -apple-system,system-ui,sans-serif}
        .bb-files{position:absolute;inset:0;z-index:60;background:rgba(0,0,0,.45);display:flex;align-items:center;justify-content:center}
        .bb-files .c{width:min(560px,94%);max-height:92%;display:flex;flex-direction:column;background:#17171d;border:1px solid #2a2a33;border-radius:12px;overflow:hidden}
        .bb-files .c .h{display:flex;align-items:center;gap:8px;padding:12px 14px 6px;font-weight:600;font-size:16px}
        .bb-files button{height:34px;padding:0 13px;border-radius:7px;border:1px solid #2a2a33;background:#22222b;color:#e6e6ea;font:inherit;white-space:nowrap}
        .bb-files button.p{background:#0067c0;border-color:#1f86e0;color:#fff}.bb-files button:disabled{opacity:.5}
        .bb-files .c .t{padding:0 14px 10px;color:#a9a9b4;font-size:13px}.bb-files .t b{color:#d6d6dc;font-weight:600}
        .bb-files .b{display:flex;gap:8px;padding:0 14px 10px;flex-wrap:wrap}
        .bb-files .c .n{padding:7px 14px;background:#101015;font-size:13px;color:#c8c8d0}
        .bb-files .l{overflow:auto;flex:1;min-height:90px;-webkit-overflow-scrolling:touch}
        .bb-files .r{display:flex;align-items:center;gap:10px;padding:8px 14px;border-top:1px solid #23232b}
        .bb-files .r>div{flex:1;min-width:0}.bb-files .c .r .f{overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
        .bb-files .r small{color:#8f8f9b}.bb-files .r small.e{color:#ff9d9d}</style>
        <div class="c"><div class="h"><span style="flex:1">Files</span><button data-a="x">Done</button></div>
        <div class="t"></div><div class="b"><button class="p" data-a="add">Add files…</button><button data-a="now">Save now</button></div>
        <div class="n"></div><div class="l"></div><input type="file" multiple style="display:none"></div>`;
      const $ = (s) => el.querySelector(s), input = $("input");
      $(".t").innerHTML = opts.kind === "android"
        ? "In the Files app: <b>Bootbox › Shared</b>. In Android: <b>Download</b>. Files you make in Android (downloads, pictures, documents) are saved there by themselves and come back the next time Android starts."
        : "In the Files app: <b>Bootbox › Shared</b>. In Linux: <b>Shared</b> in your home folder (/share). Files you make in the home folder are saved there by themselves and come back the next time Linux starts.";
      let shown = "";
      const draw = () => {
        $(".n").textContent = note;
        const rows = hostFiles.slice().sort((a, b) => (saved.get(b.p) || b.m) - (saved.get(a.p) || a.m)).slice(0, 200);
        const key = JSON.stringify([rows, [...tooBig.keys()], [...failed]]); if (key === shown) return; shown = key;
        const l = $(".l"); l.textContent = "";
        if (!rows.length) { const d = document.createElement("div"); d.className = "r"; d.textContent = "No files yet."; l.appendChild(d); }
        for (const f of rows) {
          const k = nfc(f.p), r = document.createElement("div"); r.className = "r";
          const d = document.createElement("div"), a = document.createElement("div"), s = document.createElement("small");
          a.className = "f"; a.textContent = base(f.p);
          const where = f.p.includes("/") ? f.p.slice(0, f.p.lastIndexOf("/")) + " · " : "";
          s.textContent = where + human(f.s) + (tooBig.has(k) ? " · too big to copy into " + guest.name : failed.has(k) ? " · not copied: " + failed.get(k) : "");
          if (tooBig.has(k) || failed.has(k)) s.className = "e";
          d.append(a, s); r.appendChild(d);
          if (guest.install && /\.apk$/i.test(f.p) && guest.takes(f.p) && !tooBig.has(k)) {
            const b = document.createElement("button"); b.textContent = "Install";
            b.onclick = async () => {
              b.disabled = true; b.textContent = "Installing…"; say("Installing " + base(f.p) + "…");
              try { await guest.install(f.p); b.textContent = "Installed"; say("✓ " + base(f.p) + " is installed", true); }
              catch (e) { b.textContent = "Install"; b.disabled = false; say("Could not install " + base(f.p) + ": " + e.message, false); }
            };
            r.appendChild(b);
          }
          l.appendChild(r);
        }
      };
      el.__close = () => { view = null; el.remove(); };
      el.addEventListener("click", async (ev) => {
        const a = ev.target === el ? "x" : ev.target.dataset && ev.target.dataset.a;
        if (a === "x") el.__close();
        else if (a === "add") input.click();
        else if (a === "now") {
          const b = ev.target; b.disabled = true;
          if (first) say(guest.name + " is still starting."); else { say("Looking for new files…"); await flush(20000); if (/^Looking/.test(note)) say("Up to date"); }
          b.disabled = false;
        }
      });
      for (const t of ["pointerdown", "pointerup", "pointermove", "touchstart", "touchend", "touchmove", "mousedown", "mouseup", "wheel", "keydown", "keyup"])
        el.addEventListener(t, (ev) => ev.stopPropagation());   // nothing done here reaches the guest
      input.onchange = () => { const l = [...input.files]; input.value = ""; if (l.length) add(l); };
      parent.appendChild(el); view = draw; draw(); go();
    }
    return { panel, flush, add, now: go, guest, state: () => ({ first, note, seen: seen.size, tooBig: [...tooBig], failed: [...failed] }),
      stop() { stopped = true; clearTimeout(timer); document.removeEventListener("visibilitychange", onHide); if (guest.stop) guest.stop(); } };
  }
  self.BootboxShare = { start, linuxBoot };
})();
