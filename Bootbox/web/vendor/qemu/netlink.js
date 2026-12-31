/* The guest's network cable. The engine opens ONE WebSocket for the guest's network card and never opens another,
 * so when iOS cuts it (the app was suspended in the background, the in-app network service restarted) the guest
 * would stay offline until the next boot. BBNetLink stands in for that WebSocket: to the engine it never closes;
 * underneath it reconnects
 *   - when the connection closes or cannot be opened,
 *   - when the app comes back from the background,
 *   - when it was cut without a close event: the guest has sent something, nothing has come back for a while, and
 *     the network service does not answer a test request (ARP: who has the gateway's address) either. Silence alone
 *     proves nothing: Android sends announcements that nobody answers.
 * The stream is QEMU's: a 32-bit big-endian length, then one Ethernet frame. Only whole frames pass in either
 * direction, so a new connection always starts at a frame. Frames sent while offline are dropped, as on an
 * unplugged cable: TCP and DNS in the guest send again. The network service keeps its NAT state over a reconnect.
 */
(function () {
  const RETRY_MS = 300, RETRY_MAX_MS = 3000, OPEN_TIMEOUT_MS = 4000, SILENT_MS = 4000, PROBE_MS = 4000, HIDDEN_MS = 1000, MAX_FRAME = 1 << 20;

  /* ARP request for the gateway 192.168.127.1, from the guest's own card and address (its fixed lease) */
  const PROBE = new Uint8Array([0, 0, 0, 42, 255, 255, 255, 255, 255, 255, 2, 0, 0, 0, 0, 1, 8, 6, 0, 1, 8, 0, 6, 4, 0, 1,
    2, 0, 0, 0, 0, 1, 192, 168, 127, 3, 0, 0, 0, 0, 0, 0, 192, 168, 127, 1]);

  function Frames() { this.buf = null; }
  /* add bytes; returns the whole frames collected so far (null: none), keeps the rest */
  Frames.prototype.push = function (b) {
    if (this.buf) {
      const j = new Uint8Array(this.buf.length + b.length);
      j.set(this.buf); j.set(b, this.buf.length); b = j; this.buf = null;
    }
    let p = 0;
    while (b.length - p >= 4) {
      const n = ((b[p] << 24) | (b[p + 1] << 16) | (b[p + 2] << 8) | b[p + 3]) >>> 0;
      if (n > MAX_FRAME) return null;           // not a frame start: drop it all
      if (b.length - p - 4 < n) break;
      p += 4 + n;
    }
    if (p < b.length) this.buf = b.slice(p);
    return p ? (p === b.length ? b : b.subarray(0, p)) : null;
  };

  function BBNetLink(url, protocols, Native) {
    this.url = url; this.binaryType = "arraybuffer"; this.reconnects = 0;
    this.onopen = this.onclose = this.onerror = this.onmessage = null;
    this._protocols = protocols; this._Native = Native;
    this._ws = null; this._next = null; this._opened = false; this._closed = false;
    this._out = new Frames(); this._delay = RETRY_MS; this._timer = 0; this._waiting = 0;   // the check that runs while an answer is due
    this._hiddenAt = 0;
    this._onVis = () => {
      if (document.hidden) { this._hiddenAt = Date.now(); return; }
      if (this._hiddenAt && Date.now() - this._hiddenAt >= HIDDEN_MS) this._connect("back from the background");
      this._hiddenAt = 0;
    };
    document.addEventListener("visibilitychange", this._onVis);
    this._connect("");
  }
  BBNetLink.prototype = {
    CONNECTING: 0, OPEN: 1, CLOSING: 2, CLOSED: 3,
    get readyState() { return this._closed ? 3 : this._opened ? 1 : 0; },
    get bufferedAmount() { return this._ws ? this._ws.bufferedAmount : 0; },
    /* the old connection stays in use until the new one is open */
    _connect(why) {
      if (this._closed || this._next) return;
      clearTimeout(this._timer); this._timer = 0;
      if (why) { try { console.log("[net] reconnecting: " + why); } catch (e) {} }
      let ws;
      try { ws = new this._Native(this.url, this._protocols); } catch (e) { this._retry(); return; }
      ws.binaryType = "arraybuffer"; this._next = ws;
      const frames = new Frames();
      const late = setTimeout(() => { if (this._next === ws) { drop(); this._retry(); } }, OPEN_TIMEOUT_MS);
      const drop = () => {
        clearTimeout(late); ws.onopen = ws.onmessage = ws.onclose = ws.onerror = null;
        try { ws.close(); } catch (e) {}
        if (this._next === ws) this._next = null;
        if (this._ws === ws) this._ws = null;
      };
      ws._bbDrop = drop;
      ws.onopen = () => {
        clearTimeout(late); this._next = null;
        const old = this._ws; this._ws = ws; if (old) old._bbDrop();
        this._delay = RETRY_MS; this._heard();
        if (!this._opened) { this._opened = true; if (this.onopen) this.onopen({ type: "open" }); }
        else { this.reconnects++; try { console.log("[net] connected again (" + this.reconnects + ")"); } catch (e) {} }
      };
      ws.onmessage = (e) => {
        if (this._ws !== ws || typeof e.data === "string") return;
        this._heard();
        const f = frames.push(new Uint8Array(e.data));
        if (f && this.onmessage) this.onmessage({ data: f.byteLength === f.buffer.byteLength ? f.buffer : f.slice().buffer });
      };
      ws.onclose = ws.onerror = () => { drop(); if (!this._ws) this._retry(); };
    },
    _retry() {
      if (this._closed || this._timer || this._next) return;
      this._timer = setTimeout(() => { this._timer = 0; this._connect(this._opened ? "connection lost" : ""); }, this._delay);
      this._delay = Math.min(RETRY_MAX_MS, this._delay * 2);
    },
    send(data) {
      const b = data instanceof ArrayBuffer ? new Uint8Array(data) : new Uint8Array(data.buffer, data.byteOffset, data.byteLength);
      const f = this._out.push(b);
      if (!f || !this._ws || this._ws.readyState !== 1) return;
      this._ws.send(f);
      if (!this._waiting) this._waiting = setTimeout(() => this._probe(), SILENT_MS);
    },
    _heard() { if (this._waiting) { clearTimeout(this._waiting); this._waiting = 0; } },
    _probe() {
      this._waiting = 0;
      const ws = this._ws;
      if (this._closed || !ws || ws.readyState !== 1) return;
      ws.send(PROBE);
      this._waiting = setTimeout(() => { this._waiting = 0; if (this._ws === ws) this._connect("no answer"); }, PROBE_MS);
    },
    close() {
      if (this._closed) return;
      this._closed = true; clearTimeout(this._timer); this._heard();
      document.removeEventListener("visibilitychange", this._onVis);
      if (this._next) this._next._bbDrop();
      if (this._ws) this._ws._bbDrop();
      if (this.onclose) this.onclose({ type: "close" });
    },
  };

  /* The engine calls `new WebSocket(url)`: only the guest network's exact address gets the stand-in. */
  self.BBNetLink = {
    install(url) {
      if (!self.__bbNativeWebSocket) {
        const Native = self.__bbNativeWebSocket = self.WebSocket;
        const W = function (u, p) {
          if (String(u) === self.__bbNetUrl) return (self.__bbNetLink = new BBNetLink(u, p, Native));
          return p === undefined ? new Native(u) : new Native(u, p);
        };
        W.prototype = Native.prototype;
        W.CONNECTING = 0; W.OPEN = 1; W.CLOSING = 2; W.CLOSED = 3;
        self.WebSocket = W;
      }
      self.__bbNetUrl = url;
    },
  };
})();
