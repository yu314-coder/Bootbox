/*
 * unitc.js - turns hot guest blocks into large WebAssembly functions ("units").
 *
 * Input: the engine's description of each block (tune regdump=1): its guest bytes and its TCG operations. Blocks that lead
 * to each other become one unit; a unit has one function for each block control can enter it at. Registers, flags and SSE
 * registers live in wasm locals from one end of a unit to the other, and loops of the guest are loops of the function.
 * Everything unusual (a TLB miss, a NaN, an operation not handled here) leaves with the state of the start of that guest
 * instruction, and the engine goes on from there.
 *
 * Runs in a worker of the app and in node (see the end). Binary layout of the context, units and instances: accel/tcg/bb-aot.c
 * and tcg/wasm32.h.
 */
'use strict';
const TELL = false;      // for tests: says what it makes
const LOOPS = true;      // only loops that run inside their unit
(function (root) {
const I32 = 0x7f, I64 = 0x7e, V128 = 0x7b, MAXM = 48, MAXCODE = 90000;
const XLO = 0x350, XHI = 0x750, XT = 0xb50;                 // the guest's SSE registers in env, and the scratch ones
const isSlot = (o) => (o >= XLO && o < XHI) || (o >= XT && o < XT + 0x40);

/* ---- encoding ---- */
function uleb(a, v) { v >>>= 0; while (v > 127) { a.push((v & 127) | 128); v >>>= 7; } a.push(v); }
function sleb(a, v) { v |= 0; for (;;) { const b = v & 127; v >>= 7; if ((v === 0 && !(b & 64)) || (v === -1 && (b & 64))) { a.push(b); return; } a.push(b | 128); } }
function sleb64(a, v) { v = BigInt.asIntN(64, v); for (;;) { const b = Number(v & 127n); v >>= 7n; if ((v === 0n && !(b & 64)) || (v === -1n && (b & 64))) { a.push(b); return; } a.push(b | 128); } }
const str = (a, s) => { uleb(a, s.length); for (let i = 0; i < s.length; i++) a.push(s.charCodeAt(i)); };

class Skip extends Error {}
const skip = (s) => { throw new Skip(s); };

/* ---- input ---- */
function parse(texts) {
  const all = new Map(); let base = 0;
  for (const text of texts) {
    const raw = [], page = new Map(), tcs = new Map();
    for (const l of text.split('\n')) {
      const i = l.indexOf(' ops='); if (i < 0 || !l.endsWith('|')) continue;
      const h = l.slice(0, i), id = /^\[regdump\] (\d+) (\d+)\/(\d+)/.exec(h); if (!id) continue;
      const m = {}; for (const w of h.split(' ')) { const e = w.indexOf('='); if (e > 0) m[w.slice(0, e)] = w.slice(e + 1); }
      if (m.ok !== '1') continue;
      raw.push([+id[2], m, l.slice(i + 5)]);
    }
    for (const [k, m] of raw) { if (!k) page.set(parseInt(m.phys, 16) >>> 12, BigInt('0x' + m.pc) >> 12n); tcs.set(m.tc, parseInt(m.phys, 16)); }
    for (const [, m] of raw) for (const n of ['ind0', 'ind1']) if (m[n]) {
      const t = m[n].split(','), p = tcs.get(t[0]); if (p !== undefined && !page.has(p >>> 12)) page.set(p >>> 12, BigInt('0x' + t[4]) >> 12n);
    }
    for (const [k, m, ops] of raw) {
      const ph = parseInt(m.phys, 16); if (!page.has(ph >>> 12) || (ph & 0xfff) + +m.size > 0x1000) continue;
      const key = base + ph; let b = all.get(key); if (!b) all.set(key, b = { ind: new Set(), head: false });
      b.pc = (page.get(ph >>> 12) << 12n) | BigInt(ph & 0xfff); b.size = +m.size; b.icount = +m.icount; b.flags = parseInt(m.flags, 16);
      b.cs = m.cs; b.code = m.code; b.ops = ops; b.head = b.head || !k; b.tlb = +m.tlb; b.jc = +m.jc; b.tc = parseInt(m.tc, 16); b.id = m.phys + m.flags + m.code;
      for (const n of ['ind0', 'ind1']) if (m[n]) for (const t of m[n].split(',').slice(0, 4)) if (tcs.has(t)) b.ind.add(base + tcs.get(t));
    }
    base += 2 ** 36;
  }
  const byPc = new Map();
  for (const b of all.values()) { b.key = b.pc + ':' + b.flags; if (!byPc.has(b.key)) byPc.set(b.key, b); }
  for (const b of byPc.values()) b.ind = new Set([...b.ind].filter((p) => all.has(p)).map((p) => all.get(p).key));
  return byPc;
}

/* a block's text -> temporaries, globals and operations grouped by guest instruction */
const PURE = /^(mov|add|sub|mul|and|or|xor|shl|shr|sar|rotl|rotr|andc|neg|not|ext8u|ext16u|ext32u|ext8s|ext16s|ext32s|extu_i32|ext_i32|extrl_i64|extrh_i64|extract|sextract|extract2|deposit|setcond|negsetcond|movcond|clz|ctz|ctpop|muls2|mulu2|bswap64|bswap32|ld|ld8u|ld8s|ld16u|ld16s|ld32u|ld32s)_i(32|64)$/;
/* an instruction's operations with the common SSE forms as one operation: copies and loads of whole registers, loads that clear the rest */
const num = (x) => /^.(0x)?[0-9a-f]+$/.test(x) ? Number(BigInt.asIntN(32, BigInt(x.slice(1)))) : NaN, is0 = (x) => x === '$0x0';
/* is the temporary t read by these operations before it gets another value? */
function reads(t, ops) {
  for (const [op, a] of ops) {
    if (!a.includes(t)) continue; if (op === 'call') { const n = Number(a[2].slice(1)); if (a.slice(3 + n).includes(t)) return true; return false; }
    if (a.indexOf(t, 1) > 0 || /^(st|qemu_st|brcond|bb_|uc_|mb)/.test(op)) { if (!/^mul[su]2/.test(op) || a.indexOf(t, 2) > 0) return true; } return false;
  }
  return false;
}
/* rest: the operations of the instructions after this one; the translator hands values from one instruction to the next */
function fold(ops, rest) {
  const o = [], ok = (x) => x % 16 === 0 && isSlot(x);
  const at = (L, k, a) => {                                   // the place in env that operation k of L means with a
    if (a[1] === 'env') return num(a[2]);
    for (let j = k - 1; j >= 0; j--) { const [op, b] = L[j]; if (b[0] === a[1] && !/^(st|qemu_st|brcond|bb_|uc_)/.test(op)) return op === 'add_i32' && b[1] === 'env' && b[2][0] === '$' ? num(b[2]) + num(a[2]) : NaN; }
    return NaN;
  };
  for (let i = 0; i < ops.length; i++) {
    const g = (k) => ops[i + k] || ['', []], n = (k) => g(k)[0], w = (k) => at(ops, i + k, g(k)[1]);
    if (n(0) === 'ld_i64' && n(1) === 'mov_i64' && n(2) === 'st_i64' && n(3) === 'ld_i64' && n(4) === 'mov_i64' && n(5) === 'st_i64' && g(1)[1][1] === g(0)[1][0] && g(2)[1][0] === g(1)[1][0] && g(4)[1][1] === g(3)[1][0] && g(5)[1][0] === g(4)[1][0]) {
      const s = w(0), d = w(2);
      if (ok(s) && ok(d) && w(3) === s + 8 && w(5) === d + 8) {
        const q = o[o.length - 1], left = ops.slice(i + 6), val = new Map([[g(0)[1][0], d], [g(1)[1][0], d], [g(3)[1][0], d + 8], [g(4)[1][0], d + 8]]); i += 5;
        if (![...val.keys()].every((t) => /^(loc|tmp)/.test(t))) { o.push(...ops.slice(i - 5, i + 1)); continue; }
        if (s >= XT && q && q[0] === 'bb_ld128_env' && num(q[1][2]) === s && !left.some((x) => x[1].some((z) => z[0] === '$' && num(z) >= XT && num(z) < XT + 64))) o[o.length - 1] = ['bb_ld128_env', [q[1][0], q[1][1], '$' + d]];
        else o.push(['uc_mov', ['$' + d, '$' + s]]);
        for (const [t, f] of val) if (reads(t, left.concat(rest))) o.push(['ld_i64', [t, 'env', '$' + f]]);
        continue;
      }
    }
    if (n(0) === 'st_i64' && n(1) === 'st_i64' && is0(g(0)[1][0]) && is0(g(1)[1][0])) {
      const d = w(0); if (ok(d) && w(1) === d + 8) { o.push(['uc_zero', ['$' + d]]); i++; continue; }
    }
    o.push(ops[i]);
  }
  /* a 32 or 64-bit load that only goes to the low lane of a register which is otherwise 0, or of the scratch register */
  for (let i = 0; i < o.length; i++) {
    const m = /^qemu_ld_a64_i(32|64)$/.exec(o[i][0]); if (!m) continue; const t = o[i][1][0], w = /leul$/.test(o[i][1][2]) ? 32 : /leq$/.test(o[i][1][2]) ? 64 : 0; if (!w || !/^(loc|tmp)/.test(t)) continue;
    let j = i + 1, z = -1, zi = -1; for (; j < o.length; j++) { if (o[j][0] === 'uc_zero' && z < 0) { z = num(o[j][1][0]); zi = j; continue; } if (o[j][0] === 'add_i32' && o[j][1][1] === 'env') continue; break; }
    const s = o[j]; if (!s || !(w === 64 ? s[0] === 'st_i64' : s[0] === 'st_i32' || s[0] === 'st32_i64') || s[1][0] !== t) continue; const d = at(o, j, s[1]);
    if (!ok(d) || (z >= 0 ? z !== d : d < XT)) continue;
    const live = reads(t, o.slice(j + 1).concat(rest));
    o[i] = ['bb_ld128z', [o[i][1][1], o[i][1][2], o[i][1][3], '$' + d, w]]; o.splice(j, 1); if (live) o.splice(j, 0, [w === 64 ? 'ld_i64' : m[1] === '64' ? 'ld32u_i64' : 'ld_i32', [t, 'env', '$' + d]]); if (zi >= 0) o.splice(zi, 1);
  }
  return o;
}

function lex(b) {
  if (b.insns) return;
  b.type = new Map(); b.glob = new Map(); b.insns = [{ st: null, ops: [] }];
  for (let l of b.ops.split('|')) {
    if (l.startsWith('T ')) { const p = l.split(' '); if (p[3] === '2') { b.glob.set(p[1], { t: p[2] === '1' ? I64 : I32, off: +p[5] }); b.type.set(p[1], p[2]); } else if (p[3] < '2') b.type.set(p[1], p[2]); continue; }
    l = l.trim(); if (!l) continue;
    if (l.startsWith('----')) { const w = l.split(/\s+/); b.insns.push({ st: [BigInt('0x' + w[1]), parseInt(w[2], 16)], ops: [] }); continue; }
    const i = l.indexOf(' '); b.insns[b.insns.length - 1].ops.push(i < 0 ? [l, []] : [l.slice(0, i), l.slice(i + 1).split(',')]);
  }
  b.ops = null; { const all = b.insns.map((x) => x.ops); b.insns.forEach((x, i) => { x.dead = 0; x.ops = fold(x.ops, all.slice(i + 1).flat()); }); }
  /* backwards: results that are written again before anything reads them or control can leave */
  const gone = new Set();
  for (let i = b.insns.length - 1; i >= 0; i--) {
    const ops = b.insns[i].ops;
    for (let j = ops.length - 1; j >= 0; j--) {
      const [op, a] = ops[j], cc = op === 'call' && /^(cc_compute_(all|c)|mulsh_i64|muluh_i64)$/.test(a[0]);
      if (op === 'discard') { gone.add(a[0]); continue; }
      if (op === 'mb') continue;
      if (!cc && !PURE.test(op)) { gone.clear(); continue; }
      const d = cc ? [a[3]] : /^mul[su]2/.test(op) ? [a[0], a[1]] : [a[0]], u = cc ? a.slice(4) : a.slice(d.length);
      if (d.every((x) => gone.has(x)) && d[0] !== 'rip') { ops.splice(j, 1); continue; }
      d.forEach((x) => gone.add(x)); u.forEach((x) => gone.delete(x));
    }
  }
  // blocks it goes to directly: jumps whose target is the block's start plus a constant
  b.succ = new Set(); let k = 0n, gtb = false; const at = new Map();
  /* what cc_op is where the block ends: a number, -1 as it was at the start, null not known; the same at its labels */
  let c = -1; const cat = new Map(), join = (l) => { if (!cat.has(l)) cat.set(l, c); else if (cat.get(l) !== c) cat.set(l, null); }; b.ccTo = new Map(); b.ccInd = null;
  for (const { st, ops } of b.insns) for (const [op, a] of ops) {
    if (op === 'mov_i32' && a[0] === 'cc_op') c = a[1][0] === '$' ? Number(a[1].slice(1)) : null;
    else if (a[0] === 'cc_op' && PURE.test(op) || (op === 'call' && !(Number(a[1].slice(1)) & 1))) c = null;
    else if (op.startsWith('brcond')) join(a[3]); else if (op === 'br') join(a[0]);
    else if (op === 'set_label') { if (k !== undefined) join(a[0]); c = cat.has(a[0]) ? cat.get(a[0]) : null; }
    else if (op === 'goto_ptr') b.ccInd = c;
    if (st && st[1] && c === null) c = st[1];
    if (op === 'add_i64' && a[0] === 'rip') k = k !== null && a[1] === 'rip' && a[2][0] === '$' ? k + BigInt.asIntN(64, BigInt(a[2].slice(1))) : null;
    else if (a[0] === 'rip' && !/^(st|qemu_st|brcond)/.test(op)) k = null;
    else if (op.startsWith('brcond')) { if (!at.has(a[3])) at.set(a[3], k); else if (at.get(a[3]) !== k) at.set(a[3], null); }
    else if (op === 'br') { if (!at.has(a[0])) at.set(a[0], k); else if (at.get(a[0]) !== k) at.set(a[0], null); k = undefined; }
    else if (op === 'set_label') { if (k !== undefined) { if (!at.has(a[0])) at.set(a[0], k); else if (at.get(a[0]) !== k) at.set(a[0], null); } const q = at.get(a[0]); k = k === undefined ? (q === undefined ? null : q) : (q === undefined || q === k ? k : null); }
    else if (op === 'goto_tb') gtb = true;
    else if (op === 'exit_tb') { if (gtb && typeof k === 'bigint') { const t = (b.pc + k) + ':' + b.flags; b.succ.add(t); b.ccTo.set(t, b.ccTo.has(t) && b.ccTo.get(t) !== c ? null : c); } gtb = false; k = undefined; }
    else if (op === 'goto_ptr') k = undefined;
  }
  b.lab = at;
}

/* ---- a function: basic blocks first, then structured control flow ---- */
class Fn {
  constructor(un, bs, en, reach, poll, pos, helpers) {
    this.un = un; this.bs = bs; this.en = en; this.reach = reach; this.poll = poll; this.pos = pos; this.helpers = helpers;
    this.locals = new Map(); this.ltypes = []; this.nodes = []; this.vars = new Map(); this.written = new Set(); this.mmus = new Set(); this.fp = false; this.memo = new Map(); this.stats = { cut: new Map() };
  }
  loc(n, t) { let i = this.locals.get(n); if (i === undefined) { i = this.ltypes.length + 1; this.ltypes.push(t); this.locals.set(n, i); } return i; }
  node() { const n = { id: this.nodes.length, c: [], term: null }; this.nodes.push(n); return n; }
  o(...x) { for (const b of x) this.c.push(b); }
  get(n) { this.c.push(0x20); uleb(this.c, n); }
  set(n) { this.c.push(0x21); uleb(this.c, n); }
  tee(n) { this.c.push(0x22); uleb(this.c, n); }
  i32(v) { this.c.push(0x41); sleb(this.c, v); }
  i64(v) { this.c.push(0x42); sleb64(this.c, BigInt(v)); }
  mem(op, off, al = 0) { this.c.push(op); uleb(this.c, al); uleb(this.c, off); }
  simd(op, ...r) { this.c.push(0xfd); uleb(this.c, op); for (const x of r) this.c.push(x); }
  /* env is at a fixed local; offsets may be negative */
  envp(off) { this.get(this.E); if (off < 0) { this.i32(off); this.o(0x6a); return 0; } return off; }

  /* guest state: a TCG global or an SSE register */
  v(name) { let x = this.vars.get(name); if (!x) { const g = this.b.glob.get(name); this.vars.set(name, x = { name, t: g.t, off: g.off, home: this.loc('g_' + name, g.t) }); } return x; }
  slot(o) { const k = 'X' + o; let x = this.vars.get(k); if (!x) this.vars.set(k, x = { name: k, t: V128, off: o, home: this.loc(k, V128) }); return x; }
  rd(x) { const p = this.pend.get(x.name); this.get(p === undefined ? x.home : p); }
  /* the value on the stack becomes x's. Before the instruction's last way out it is kept aside: the way out needs the old one */
  wr(x) {
    this.written.add(x.name); this.dirty = true;
    if (this.i < this.lastOut) { const p = this.loc('p_' + x.name, x.t); this.pend.set(x.name, p); this.set(p); } else { this.pend.delete(x.name); this.set(x.home); }
  }
  commit() { for (const [n, p] of this.pend) { this.get(p); this.set(this.vars.get(n).home); } this.pend.clear(); }

  /* rip is not kept up to date: while it is known (ripk) it is put into its local only where code leaves */
  ripOf(k) { this.get(this.RB); this.i64(this.b.pc - this.bs[0].pc + k); this.o(0x7c); }
  ripOut(k = this.ripk) { if (typeof k === 'bigint') { this.ripOf(k); this.set(this.v('rip').home); } }
  push(a, t) {
    if (a === 'rip' && typeof this.ripk === 'bigint') { this.ripOf(this.ripk); this.conv(I64, t); return; }                                            // operand of type t (I32 / I64)
    if (a[0] === '$') { const v = BigInt(a.slice(1)); if (t === I64) this.i64(v); else this.i32(Number(BigInt.asIntN(32, v))); return; }
    if (a === 'env') { this.get(this.E); return; }
    if (this.b.glob.has(a)) { const x = this.v(a); this.rd(x); this.conv(x.t, t); return; }
    if (this.ptr.has(a)) { const o = this.ptr.get(a); this.get(this.E); this.i32(o); this.o(0x6a); return; }
    const d = this.b.type.get(a) === '1' ? I64 : I32; this.get(this.loc((d === I64 ? 'l' : 'i') + a, d)); this.conv(d, t);
  }
  /* the low half of a 64-bit value is used as it is by 32-bit operations */
  conv(from, to) { if (from !== to) this.o(to === I32 ? 0xa7 : 0xad); }
  pop(a, t) {
    if (this.b.glob.has(a)) { const x = this.v(a); this.conv(t, x.t); this.wr(x); return; }
    const d = this.b.type.get(a) === '1' ? I64 : I32; this.ptr.delete(a); this.conv(t, d); this.set(this.loc((d === I64 ? 'l' : 'i') + a, d));
  }
  /* leaves this instruction for the engine when the i32 on the stack is not 0 */
  out() { if (this.i > this.lastOut) throw new Error('way out after the last one'); if (this.mixed) skip('state'); this.brif(this.outNode()); }
  outNode() {
    const k = 'out' + this.bi + '_' + this.ii; let n = this.memo.get(k); if (n) return n;
    n = this.node(); this.memo.set(k, n); n.cold = true; const save = this.c; this.c = n.c; const { st } = this.b.insns[this.ii]; this.ripOut(this.ripk0);
    if (this.ii === this.firstInsn) { this.i32(this.bi); this.set(this.T); n.term = ['xf']; } else { this.at(st); n.term = ['xb']; }
    this.c = save; return n;
  }
  /* the state of the instruction st. Its address counts from where the block is now: the same bytes can be elsewhere in memory too */
  at(st) { const rip = this.v('rip'); this.written.add('rip'); this.ripOf(st[0] - (this.b.pc & 0xfffn)); this.set(rip.home); if (st[1]) { const cc = this.v('cc_op'); this.written.add('cc_op'); this.i32(st[1]); this.set(cc.home); } }
  brif(n) { const nx = this.node(); this.cur.term = ['if', n, nx]; this.cur = nx; this.c = nx.c; }
  label(l) { const k = this.bi + l; let n = this.memo.get(k); if (!n) { n = this.node(); n.label = l; n.undef = true; this.memo.set(k, n); } return n; }
  start(n) { this.cur = n; this.c = n.c; }
  dead() { this.start(this.node()); }
  end(...t) { this.commit(); if (t[0] !== 'to') this.ripOut(); this.cur.term = t; this.dead(); }

  /* ---- values in env ---- */
  off(a, b) { const o = Number(BigInt.asIntN(32, BigInt(b.slice(1)))); if (a === 'env') return o; if (this.ptr.has(a)) return this.ptr.get(a) + o; skip('env pointer'); }
  ldenv(o, w, sg, t) {
    if (isSlot(o)) {
      const sz = w / 8, l = (o & 15) / sz; if (l % 1) skip('slot'); this.rd(this.slot(o & ~15));
      if (w === 128) return; if (w === 64) this.simd(0x1d, l); else { this.simd(w === 32 ? 0x1b : w === 16 ? (sg ? 0x18 : 0x19) : (sg ? 0x15 : 0x16), l); if (t === I64) this.o(sg ? 0xac : 0xad); }
      return;
    }
    const f = this.envp(o);
    if (w === 128) { this.c.push(0xfd); uleb(this.c, 0); uleb(this.c, 0); uleb(this.c, f); return; }
    this.mem(t === I64 ? { 8: sg ? 0x30 : 0x31, 16: sg ? 0x32 : 0x33, 32: sg ? 0x34 : 0x35, 64: 0x29 }[w] : { 8: sg ? 0x2c : 0x2d, 16: sg ? 0x2e : 0x2f, 32: 0x28 }[w], f);
  }
  /* val() pushes the value: i64 for 64 bits, v128 for 128, else t */
  stenv(o, w, t, val) {
    if (isSlot(o)) {
      const sz = w / 8, l = (o & 15) / sz, x = this.slot(o & ~15); if (l % 1) skip('slot');
      if (w === 128) val(); else { this.rd(x); val(); if (w < 64 && t === I64) this.o(0xa7); this.simd({ 8: 0x17, 16: 0x1a, 32: 0x1c, 64: 0x1e }[w], l); }
      this.wr(x); return;
    }
    const f = this.envp(o); val();
    if (w === 128) { this.c.push(0xfd); uleb(this.c, 11); uleb(this.c, 0); uleb(this.c, f); return; }
    this.mem(t === I64 ? { 8: 0x3c, 16: 0x3d, 32: 0x3e, 64: 0x37 }[w] : { 8: 0x3a, 16: 0x3b, 32: 0x36 }[w], f);
  }
  need(a) { if (a[0] === '$') return Number(BigInt.asIntN(32, BigInt(a.slice(1)))); if (!this.ptr.has(a)) skip('operand'); return this.ptr.get(a); }
  fl(a, d) { const o = this.need(a); if (isSlot(o)) { this.rd(this.slot(o & ~15)); this.simd(d ? 0x21 : 0x1f, (o & 15) / (d ? 8 : 4)); } else { const f = this.envp(o); this.mem(d ? 0x2b : 0x2a, f); } }
  /* the float in local r goes to a, the other lanes come from base */
  flst(a, d, r, base) {
    const o = this.need(a), p = base === undefined ? o : this.need(base);
    if (isSlot(o)) { if (!isSlot(p)) skip('lanes'); this.rd(this.slot(p & ~15)); this.get(r); this.simd(d ? 0x22 : 0x20, (o & 15) / (d ? 8 : 4)); this.wr(this.slot(o & ~15)); return; }
    if (p !== o) skip('lanes'); const f = this.envp(o); this.get(r); this.mem(d ? 0x39 : 0x38, f);
  }
  q(a) { this.ldenv(this.need(a), 128); }
  qst(a, r) { this.stenv(this.need(a), 128, V128, () => this.get(r)); }

  /* ---- guest memory: the address is checked against the TLB entry; leaves ea (host address) in a local ---- */
  tlb(ad, mmu, field, sz, al, both) {
    this.mmus.add(mmu); const A = this.loc('a', I64), e = this.loc('e', I32), h = this.loc('h', I32);
    this.push(ad, I64); this.tee(A); this.i64(7); this.o(0x88, 0xa7); this.get(this.loc('tm' + mmu, I32)); this.o(0x71); this.get(this.loc('tt' + mmu, I32)); this.o(0x6a); this.tee(e);
    this.mem(0x29, field); this.get(A); if (al < sz) { this.i64(sz - al); this.o(0x7c); } this.i64(~0xfffn | BigInt(al - 1)); this.o(0x83, 0x52);
    if (both) { this.get(e); this.mem(0x29, 0); this.get(A); this.i64(~0xfffn); this.o(0x83, 0x52, 0x72); }
    this.out();
    this.get(A); this.o(0xa7); this.get(e); this.mem(0x28, 24); this.o(0x6a); this.set(h); return h;
  }
  memop(s) {
    const m = /^(?:(?:noat|w16|w16p|sub|pair)\+)?(un|al\d*)\+(ub|sb|leuw|lesw|leul|lesl|leq)$/.exec(s); if (!m) skip('memory ' + s);
    const w = { b: 8, w: 16, l: 32, q: 64 }[m[2][m[2].length - 1]]; return { w, sg: m[2] !== 'leq' && m[2].includes('s'), al: m[1] === 'un' ? 1 : m[1] === 'al' ? w / 8 : +m[1].slice(2) };
  }

  cmp(c, t) { const k = { eq: 0, ne: 1, lt: 2, ltu: 3, gt: 4, gtu: 5, le: 6, leu: 7, ge: 8, geu: 9 }[c]; if (k === undefined) skip('condition ' + c); this.o((t === I64 ? 0x51 : 0x46) + k); }

  /* call_indirect of an engine helper by name */
  hf(name, sig, args, res) {
    const f = this.loc('f', I32); this.helperFn(name); this.out();
    args(); this.get(f); this.c.push(0x11); uleb(this.c, this.helpers.type(sig, res)); uleb(this.c, 0);
  }

  op(op, a) {
    const t = op.endsWith('i64') ? I64 : I32, W = t === I64, n = op.lastIndexOf('_'), k = n > 0 ? op.slice(0, n) : op; let m;
    const two = (o32, o64) => { this.push(a[1], t); this.push(a[2], t); this.o(W ? o64 : o32); this.pop(a[0], t); };
    switch (k) {
    case 'discard': return;
    case 'mov': { const s = a[1][0] === '$' || this.b.glob.has(a[1]) ? undefined : this.ptr.get(a[1]); if (s !== undefined) { this.ptr.set(a[0], s); return; } this.push(a[1], t); this.pop(a[0], t); if (a[0] === 'rip') this.ripk = null; return; }
    case 'add':
      if (op === 'add_i32' && a[1] === 'env' && a[2][0] === '$') { this.ptr.set(a[0], Number(BigInt.asIntN(32, BigInt(a[2].slice(1))))); return; }
      if (a[0] === 'rip' && a[1] === 'rip' && a[2][0] === '$' && typeof this.ripk === 'bigint') { this.ripk += BigInt.asIntN(64, BigInt(a[2].slice(1))); return; }
      two(0x6a, 0x7c); if (a[0] === 'rip') this.ripk = null; return;
    case 'sub': return two(0x6b, 0x7d); case 'mul': return two(0x6c, 0x7e);
    case 'and': return two(0x71, 0x83); case 'or': return two(0x72, 0x84); case 'xor': return two(0x73, 0x85);
    case 'shl': return two(0x74, 0x86); case 'sar': return two(0x75, 0x87); case 'shr': return two(0x76, 0x88);
    case 'rotl': return two(0x77, 0x89); case 'rotr': return two(0x78, 0x8a);
    case 'div': return two(0x6d, 0x7f); case 'divu': return two(0x6e, 0x80); case 'rem': return two(0x6f, 0x81); case 'remu': return two(0x70, 0x82);
    case 'andc': this.push(a[1], t); this.push(a[2], t); if (W) { this.i64(-1); this.o(0x85, 0x83); } else { this.i32(-1); this.o(0x73, 0x71); } return this.pop(a[0], t);
    case 'neg': if (W) this.i64(0); else this.i32(0); this.push(a[1], t); this.o(W ? 0x7d : 0x6b); return this.pop(a[0], t);
    case 'not': this.push(a[1], t); if (W) { this.i64(-1); this.o(0x85); } else { this.i32(-1); this.o(0x73); } return this.pop(a[0], t);
    case 'ext8u': case 'ext16u': case 'ext32u': { const q = { ext8u: 0xffn, ext16u: 0xffffn, ext32u: 0xffffffffn }[k]; this.push(a[1], t); if (W) { this.i64(q); this.o(0x83); } else { this.i32(Number(q)); this.o(0x71); } return this.pop(a[0], t); }
    case 'ext8s': this.push(a[1], t); this.o(W ? 0xc2 : 0xc0); return this.pop(a[0], t);
    case 'ext16s': this.push(a[1], t); this.o(W ? 0xc3 : 0xc1); return this.pop(a[0], t);
    case 'ext32s': this.push(a[1], t); this.o(0xc4); return this.pop(a[0], t);
    case 'extu_i32': this.push(a[1], I32); this.o(0xad); return this.pop(a[0], I64);
    case 'ext_i32': this.push(a[1], I32); this.o(0xac); return this.pop(a[0], I64);
    case 'extrl_i64': this.push(a[1], I64); this.o(0xa7); return this.pop(a[0], I32);
    case 'extrh_i64': this.push(a[1], I64); this.i64(32); this.o(0x88, 0xa7); return this.pop(a[0], I32);
    case 'extract': case 'sextract': {
      const of = +a[2].slice(1), ln = +a[3].slice(1), N = W ? 64 : 32, c = (v) => W ? this.i64(v) : this.i32(Number(BigInt.asIntN(32, BigInt(v)))); this.push(a[1], t);
      if (k === 'extract') { c(of); this.o(W ? 0x88 : 0x76); c((1n << BigInt(ln)) - 1n); this.o(W ? 0x83 : 0x71); } else { c(N - ln - of); this.o(W ? 0x86 : 0x74); c(N - ln); this.o(W ? 0x87 : 0x75); }
      return this.pop(a[0], t);
    }
    case 'extract2': { const of = +a[3].slice(1), N = W ? 64 : 32, c = (v) => W ? this.i64(v) : this.i32(v); this.push(a[1], t); c(of); this.o(W ? 0x88 : 0x76); this.push(a[2], t); c(N - of); this.o(W ? 0x86 : 0x74, W ? 0x84 : 0x72); return this.pop(a[0], t); }
    case 'deposit': {
      const of = BigInt(a[3].slice(1)), ln = BigInt(a[4].slice(1)), mk = ((1n << ln) - 1n) << of, c = (v) => W ? this.i64(v) : this.i32(Number(BigInt.asIntN(32, v)));
      this.push(a[1], t); c(~mk); this.o(W ? 0x83 : 0x71); this.push(a[2], t); c(of); this.o(W ? 0x86 : 0x74); c(mk); this.o(W ? 0x83 : 0x71, W ? 0x84 : 0x72); return this.pop(a[0], t);
    }
    case 'setcond': case 'negsetcond':
      if (k[0] === 'n') { if (W) this.i64(0); else this.i32(0); }
      this.push(a[1], t); this.push(a[2], t); this.cmp(a[3], t); if (W) this.o(0xad); if (k[0] === 'n') this.o(W ? 0x7d : 0x6b); return this.pop(a[0], t);
    case 'movcond': this.push(a[3], t); this.push(a[4], t); this.push(a[1], t); this.push(a[2], t); this.cmp(a[5], t); this.o(0x1b); this.pop(a[0], t); if (a[0] === 'rip') this.ripk = null; return;
    case 'clz': case 'ctz': { const x = this.loc('c' + t, t); this.push(a[1], t); this.tee(x); this.o(k === 'clz' ? (W ? 0x79 : 0x67) : (W ? 0x7a : 0x68)); this.push(a[2], t); this.get(x); this.o(W ? 0x50 : 0x45, 0x45, 0x1b); return this.pop(a[0], t); }
    case 'ctpop': this.push(a[1], t); this.o(W ? 0x7b : 0x69); return this.pop(a[0], t);
    case 'muls2': case 'mulu2': {
      if (W) { const x = this.loc('m1', I64), y = this.loc('m2', I64); this.push(a[2], t); this.set(x); this.push(a[3], t); this.set(y); this.get(x); this.get(y); this.o(0x7e); this.pop(a[0], t); return this.mulh(x, y, k === 'muls2', a[1]); }
      const p = this.loc('m1', I64), e = k === 'muls2' ? 0xac : 0xad; this.push(a[2], t); this.o(e); this.push(a[3], t); this.o(e, 0x7e); this.set(p); this.get(p); this.o(0xa7); this.pop(a[0], t); this.get(p); this.i64(32); this.o(0x88, 0xa7); return this.pop(a[1], t);
    }
    case 'bswap64': { const x = this.loc('v', V128); this.push(a[1], I64); this.simd(0x12); this.tee(x); this.get(x); this.simd(13, 7, 6, 5, 4, 3, 2, 1, 0, 7, 6, 5, 4, 3, 2, 1, 0); this.simd(0x1d, 0); return this.pop(a[0], I64); }
    case 'bswap32': if (W) skip(op); { const x = this.loc('v', V128); this.push(a[1], I32); this.simd(0x11); this.tee(x); this.get(x); this.simd(13, 3, 2, 1, 0, 3, 2, 1, 0, 3, 2, 1, 0, 3, 2, 1, 0); this.simd(0x1b, 0); return this.pop(a[0], I32); }
    }
    if (op === 'mb') { if (parseInt(a[0].slice(0), 16) & 0xc0 || parseInt(a[0], 16) & 0xc0) this.o(0xfe, 3, 0); return; }
    if ((m = /^(ld|st)(8|16|32)?(s|u)?$/.exec(k))) {
      const w = m[2] ? +m[2] : W ? 64 : 32, o = this.off(a[1], a[2]);
      if (this.ii === 0 && (o === -8 || o === -4)) return;   // the block's own interrupt test: see poll
      if (m[1] === 'ld') { this.ldenv(o, w, m[3] === 's', t); return this.pop(a[0], t); }
      return this.stenv(o, w, t, () => this.push(a[0], t));
    }
    if (k.startsWith('qemu_')) {
      const ld = k[5] === 'l', { w, sg, al } = this.memop(a[2]), h = this.tlb(a[1], +a[3], ld ? 0 : 8, w / 8, al);
      if (ld) { this.get(h); this.mem(W ? { 8: sg ? 0x30 : 0x31, 16: sg ? 0x32 : 0x33, 32: sg ? 0x34 : 0x35, 64: 0x29 }[w] : { 8: sg ? 0x2c : 0x2d, 16: sg ? 0x2e : 0x2f, 32: 0x28 }[w], 0); return this.pop(a[0], t); }
      this.get(h); this.push(a[0], t); return this.mem(W ? { 8: 0x3c, 16: 0x3d, 32: 0x3e, 64: 0x37 }[w] : { 8: 0x3a, 16: 0x3b, 32: 0x36 }[w], 0);
    }
    if (op === 'bb_ld128_env' || op === 'bb_st128_env') {
      const ld = op[3] === 'l', oi = Number(a[1].slice(1)), x = (oi >> 9) & 7, h = this.tlb(a[0], oi & 15, ld ? 0 : 8, 16, x === 7 ? 16 : 1 << x), o = this.need(a[2]);
      if (ld) return this.stenv(o, 128, V128, () => { this.get(h); this.simd(0, 0, 0); });
      this.get(h); this.ldenv(o, 128); return this.simd(11, 0, 0);
    }
    if (op === 'uc_mov') return this.stenv(num(a[0]), 128, V128, () => this.ldenv(num(a[1]), 128));
    if (op === 'uc_zero') return this.stenv(num(a[0]), 128, V128, () => { this.simd(12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0); });
    if (op === 'bb_ld128z') { const { w, al } = this.memop(a[1]), h = this.tlb(a[0], +a[2], 0, w / 8, al); return this.stenv(num(a[3]), 128, V128, () => { this.get(h); this.simd(w === 32 ? 0x5c : 0x5d, 0, 0); }); }
    if (op === 'bb_mov128_env') { const r = this.loc('v', V128); this.q(a[1]); this.set(r); return this.qst(a[0], r); }
    if (k === 'brcond') {
      if (this.ii === 0 && a[2] === 'lt') return;
      const l = this.label(a[3]); this.note(l); this.cut(); this.push(a[0], t); this.push(a[1], t); this.cmp(a[2], t); return this.brif(l);
    }
    if (op === 'br') { const l = this.label(a[0]); this.note(l); this.cut(); this.cur.term = ['go', l]; this.live = false; return this.dead(); }
    if (op === 'set_label') {
      const l = this.label(a[0]); this.cut(); if (l.from !== undefined && l.from < this.ii && this.i < this.lastOut) skip('label'); l.undef = false; if (this.live) this.note(l); this.cur.term = ['go', l]; this.start(l); this.ptr.clear(); { const k = this.b.lab.get(l.label); this.ripk = typeof k === 'bigint' ? k : null; } this.live = true; return;
    }
    if (op === 'goto_tb') { this.gtb = Number(a[0].slice(1)); return; }
    if (op === 'exit_tb') {
      const v = Number(BigInt(a[0].slice(1)) & 3n); this.live = false;
      if (this.gtb !== undefined) {
        const n = this.gtb, j = typeof this.ripk === 'bigint' ? this.pos.get((this.b.pc + this.ripk) + ':' + this.b.flags) : undefined; this.gtb = undefined;
        if (j !== undefined && this.reach.has(j)) return this.end('to', j);
        return this.end('gtb', this.bi, n);
      }
      return this.end(v === 3 ? 'irq' : 'exit0', this.bi);
    }
    if (op === 'goto_ptr') { this.live = false; return this.end('ptr', this.bi); }
    if (op === 'call') return this.call(a[0], Number(a[2].slice(1)), a.slice(3), a[1]);
    skip(op);
  }
  note(l) { if (l.from === undefined) l.from = this.ii; if (typeof this.b.lab.get(l.label) !== 'bigint') this.ripOut(); }
  /* control flow inside an instruction: what it wrote is final from here on, so it must not need a way out any more */
  cut() { this.commit(); if (this.dirty && this.i < this.lastOut) this.mixed = true; }
  mulh(x, y, sg, d) {
    const L = (n) => this.loc('mh' + n, I64), g = (n) => this.get(L(n)), lo = 0xffffffffn;
    this.get(x); this.i64(lo); this.o(0x83); this.set(L('al')); this.get(x); this.i64(32); this.o(0x88); this.set(L('ah')); this.get(y); this.i64(lo); this.o(0x83); this.set(L('bl')); this.get(y); this.i64(32); this.o(0x88); this.set(L('bh'));
    g('al'); g('bh'); this.o(0x7e); this.set(L('lh')); g('ah'); g('bl'); this.o(0x7e); this.set(L('hl'));
    g('al'); g('bl'); this.o(0x7e); this.i64(32); this.o(0x88); g('lh'); this.i64(lo); this.o(0x83, 0x7c); g('hl'); this.i64(lo); this.o(0x83, 0x7c); this.i64(32); this.o(0x88);
    g('ah'); g('bh'); this.o(0x7e, 0x7c); g('lh'); this.i64(32); this.o(0x88, 0x7c); g('hl'); this.i64(32); this.o(0x88, 0x7c);
    if (sg) { this.get(x); this.i64(63); this.o(0x87); this.get(y); this.o(0x83, 0x7d); this.get(y); this.i64(63); this.o(0x87); this.get(x); this.o(0x83, 0x7d); }
    this.pop(d, I64);
  }

  call(h, nout, q, fl) {
    let m; const F = (d) => this.loc(d ? 'd0' : 'f0', d ? 0x7c : 0x7d), nan = (r, d) => { this.get(r); this.get(r); this.o(d ? 0x62 : 0x5c); this.out(); };
    if (h === 'lookup_tb_ptr') return;
    if (h === 'muluh_i64' || h === 'mulsh_i64') { const x = this.loc('m1', I64), y = this.loc('m2', I64); this.push(q[1], I64); this.set(x); this.push(q[2], I64); this.set(y); return this.mulh(x, y, h[3] === 's', q[0]); }
    if (h === 'cc_compute_c' || h === 'cc_compute_all') return this.flags(h[11] === 'a', q);
    if ((m = /^(add|sub|mul|div|sqrt)(ss|sd)$/.exec(h))) {
      const d = m[2] === 'sd', r = F(d); this.fp = true;
      if (m[1] === 'sqrt') { this.fl(q[3], d); this.o(d ? 0x9f : 0x91); } else { this.fl(q[2], d); this.fl(q[3], d); this.o((d ? 0xa0 : 0x92) + ['add', 'sub', 'mul', 'div'].indexOf(m[1])); }
      this.set(r); nan(r, d); return this.flst(q[1], d, r, q[2]);
    }
    if ((m = /^(min|max)(ss|sd)$/.exec(h))) { const d = m[2] === 'sd', r = F(d); this.fp = true; const x = m[1] === 'min' ? [q[2], q[3]] : [q[3], q[2]]; this.fl(q[2], d); this.fl(q[3], d); this.fl(x[0], d); this.fl(x[1], d); this.o(d ? 0x63 : 0x5d, 0x1b); this.set(r); return this.flst(q[1], d, r, q[2]); }
    if ((m = /^(add|sub|mul|div|sqrt)(ps|pd)_xmm$/.exec(h))) {
      const d = m[2] === 'pd', r = this.loc('v', V128), bo = d ? { add: 0xf0, sub: 0xf1, mul: 0xf2, div: 0xf3, sqrt: 0xef } : { add: 0xe4, sub: 0xe5, mul: 0xe6, div: 0xe7, sqrt: 0xe3 }; this.fp = true;
      this.q(q[2]); if (m[1] !== 'sqrt') this.q(q[3]); this.simd(bo[m[1]]); this.set(r); this.nans(r, d); return this.qst(q[1], r);
    }
    if ((m = /^cmp(eq|lt|le|unord|neq|nlt|nle|ord)(ss|sd)$/.exec(h))) {
      const d = m[2] === 'sd', B = d ? 0x61 : 0x5b, x = () => this.fl(q[2], d), y = () => this.fl(q[3], d); this.fp = true; if (this.need(q[1]) !== this.need(q[2])) skip('compare');
      this.stenv(this.need(q[1]), d ? 64 : 32, d ? I64 : I32, () => {
        if (d) this.i64(0); else this.i32(0);
        if (/ord/.test(m[1])) { x(); x(); this.o(B); y(); y(); this.o(B, 0x71); if (m[1][0] === 'u') this.o(0x45); } else { x(); y(); this.o(B + { eq: 0, neq: 1, lt: 2, nlt: 2, le: 4, nle: 4 }[m[1]]); if (m[1] === 'nlt' || m[1] === 'nle') this.o(0x45); }
        if (d) this.o(0xad, 0x7d); else this.o(0x6b);
      }); return;
    }
    if (/^u?comis[sd]$/.test(h)) {
      const d = h.endsWith('d'), x = this.loc(d ? 'd1' : 'f1', d ? 0x7c : 0x7d), y = this.loc(d ? 'd2' : 'f2', d ? 0x7c : 0x7d), B = d ? 0x61 : 0x5b, t = this.b.type.get(q[0]) === '1' ? I64 : I32, c = (v) => t === I64 ? this.i64(v) : this.i32(v); this.fp = true;
      this.fl(q[2], d); this.set(x); this.fl(q[3], d); this.set(y); c(1); c(0x40); c(0); c(0x45); this.get(x); this.get(y); this.o(B + 3, 0x1b); this.get(x); this.get(y); this.o(B, 0x1b); this.get(x); this.get(y); this.o(B + 2, 0x1b); return this.pop(q[0], t);
    }
    if ((m = /^cvtts([sd])2s([iq])$/.exec(h))) {
      const d = m[1] === 'd', x = this.loc('d1', 0x7c), L = m[2] === 'q'; this.fp = true; this.fl(q[2], d); if (!d) this.o(0xbb); this.set(x);
      const f64 = (v) => { this.o(0x44); this.c.push(...new Uint8Array(new Float64Array([v]).buffer)); };
      this.get(x); this.o(0xfc, L ? 6 : 2); if (L) this.i64(1n << 63n); else this.i32(0x80000000 | 0);
      this.get(x); f64(L ? -9223372036854775808 : -2147483649); this.o(L ? 0x66 : 0x64); this.get(x); f64(L ? 9223372036854775808 : 2147483648); this.o(0x63, 0x71, 0x1b); return this.pop(q[0], L ? I64 : I32);
    }
    if ((m = /^cvts([iq])2s([sd])$/.exec(h))) { const d = m[2] === 'd', r = F(d), L = m[1] === 'q'; this.fp = true; this.push(q[2], L ? I64 : I32); this.o(d ? (L ? 0xb9 : 0xb7) : (L ? 0xb4 : 0xb2)); this.set(r); return this.flst(q[1], d, r); }
    if (h === 'cvtss2sd' || h === 'cvtsd2ss') { const d = h === 'cvtss2sd', r = F(d), s = q.length > 3 ? q[3] : q[2]; this.fp = true; this.fl(s, !d); this.o(d ? 0xbb : 0xb6); this.set(r); nan(r, d); return this.flst(q[1], d, r, q.length > 3 ? q[2] : undefined); }
    if (h === 'cvtdq2ps_xmm') { const r = this.loc('v', V128); this.fp = true; this.q(q[2]); this.simd(0xfa, 1); this.c.splice(this.c.length - 1, 1); this.set(r); return this.qst(q[1], r); }
    if (h === 'cvttps2dq_xmm') {
      const r = this.loc('v', V128), x = this.loc('v2', V128); this.fp = true; this.q(q[2]); this.tee(x); this.simd(0xf8); this.i32(0x80000000 | 0); this.simd(0x11); this.get(x); this.simd(0xe0); this.o(0x43, 0, 0, 0, 0x4f); this.simd(0x13); this.simd(0x43); this.simd(0x52); this.set(r); return this.qst(q[1], r);
    }
    if ((m = /^punpck([lh])(bw|wd|dq|qdq)_xmm$/.exec(h))) {
      const sz = { bw: 1, wd: 2, dq: 4, qdq: 8 }[m[2]], n = 16 / sz, f = m[1] === 'h' ? n / 2 : 0, ix = [], r = this.loc('v', V128); for (let i = 0; i < n; i++) for (let j = 0; j < sz; j++) ix.push((f + (i >> 1)) * sz + j + (i & 1 ? 16 : 0));
      this.q(q[2]); this.q(q[3]); this.simd(13, ...ix); this.set(r); return this.qst(q[1], r);
    }
    if (h === 'cvtps2pd_xmm' || h === 'cvtpd2ps_xmm') { const r = this.loc('v', V128), d = h === 'cvtps2pd_xmm'; this.fp = true; this.q(q[2]); this.simd(d ? 0x5f : 0x5e); this.set(r); this.nans(r, d); return this.qst(q[1], r); }
    if ((m = /^(i?)div([lq])_EAX$/.exec(h))) return this.divide(m[1] === 'i', m[2] === 'q', q[1]);
    if ((m = /^atomic_(cmpxchg|xchg|fetch_(?:add|and|or|xor)|(?:add|and|or|xor)_fetch)(b|[wlq]_le)$/.exec(h))) return this.atomic(m[1], { b: 1, w: 2, l: 4, q: 8 }[m[2][0]], q);
    if (!(Number(fl.slice(1)) & 1) || nout > 1 || h === 'flush_page') skip('call ' + h);
    /* a helper that reads and writes no globals: called by name. SSE registers it is given pass through env */
    const sig = [], through = []; for (const z of q.slice(nout)) {
      if (z === 'env') sig.push(I32); else if (this.ptr.has(z)) { const o = this.ptr.get(z); sig.push(I32); if (o >= 0) for (let k = o & ~15, e = o + (/(_xmm|ss|sd|32|64)$/.test(h) && !h.startsWith('gvec') ? 16 : 32); k < e; k += 16) if (isSlot(k)) through.push(k); } else if (z[0] === '$' || this.b.type.get(z) === undefined) skip('call ' + h); else sig.push(this.b.type.get(z) === '1' ? I64 : I32);
    }
    const rt = nout ? (this.b.type.get(q[0]) === '1' ? I64 : I32) : 0; this.fp = true;
    this.hf(h, sig, () => { for (const o of through) { const x = this.slot(o); const f = this.envp(o); this.rd(x); this.simd(11, 0); uleb(this.c, f); } q.slice(nout).forEach((z, i) => z === 'env' ? this.get(this.E) : this.push(z, sig[i])); }, rt);
    const keep = nout && (this.loc('r' + rt, rt)); if (nout) this.set(keep);
    for (const o of new Set(through)) { const f = this.envp(o); this.simd(0, 0); uleb(this.c, f); this.wr(this.slot(o)); }
    if (nout) { this.get(keep); this.pop(q[0], rt); }
  }
  nans(r, d) { this.get(r); this.get(r); this.simd(d ? 0x48 : 0x42); this.simd(0x53); this.out(); }
  ccNext(op, a, cc) { return op === 'mov_i32' && a[0] === 'cc_op' ? [a[1][0] === '$' ? Number(a[1].slice(1)) : null] : op === 'set_label' || (a[0] === 'cc_op' && PURE.test(op)) || (op === 'call' && !(Number(a[1].slice(1)) & 1)) ? [null] : cc; }
  /* the kinds of last operation a flags helper's cc_op operand stands for */
  kinds(z) { return z[0] === '$' ? [Number(z.slice(1))] : z === 'cc_op' ? this.cco : [null]; }
  ccCan(all, op) { const K = (op - 2) >> 2; return op !== null && ((op >= 6 && op < 42 && K !== 2 && K !== 4) || op === 1 || op === 49); }
  /* flags from the last operation of kind op, its result, and operand(s): pushes the value, as target/i386/tcg/cc_helper.c has it */
  ccPush(all, op, q) {
    const S = (op - 2) & 3, K = (op - 2) >> 2, bits = 8 << S, mk = [0xffn, 0xffffn, 0xffffffffn, -1n][S], m = () => { if (S < 3) { this.i64(mk); this.o(0x83); } }, d = () => this.push(q[1], I64), a = () => this.push(q[2], I64), one = () => { this.i64(1); this.o(0x83); };
    if (op === 1) { a(); if (!all) one(); return; } if (op === 49) { this.i64(all ? 0x44 : 0); return; }
    const carry = () => {
      if (K === 1) { d(); m(); a(); m(); this.o(0x54, 0xad); }                                     // add
      else if (K === 3) { d(); a(); this.o(0x7c); m(); a(); m(); this.o(0x54, 0xad); }             // sub
      else if (K === 5) this.i64(0);                                                              // logic
      else if (K === 6 || K === 7) { a(); if (all) m(); }                                         // inc, dec
      else if (K === 8) { a(); this.i64(bits - 1); this.o(0x88); one(); }                         // shl
      else { a(); one(); }                                                                        // sar
    };
    carry(); if (!all) return;
    /* zero, sign, parity */
    d(); m(); this.o(0x50, 0xad); this.i64(6); this.o(0x86, 0x84); d(); this.i64(bits - 1); this.o(0x88); one(); this.i64(7); this.o(0x86, 0x84); d(); this.i64(255); this.o(0x83, 0x7b); this.i64(-1); this.o(0x85); one(); this.i64(2); this.o(0x86, 0x84);
    const ovf = () => { this.i64(bits - 1); this.o(0x88); one(); this.i64(11); this.o(0x86, 0x84); }, x3 = (f) => { f(); this.i64(16); this.o(0x83, 0x84); };
    if (K === 1) { const b = () => { d(); a(); this.o(0x7d); }; x3(() => { d(); a(); this.o(0x85); b(); this.o(0x85); }); a(); b(); this.o(0x85); this.i64(-1); this.o(0x85); a(); d(); this.o(0x85, 0x83); ovf(); }
    else if (K === 3) { const A = () => { d(); a(); this.o(0x7c); }; x3(() => { d(); A(); this.o(0x85); a(); this.o(0x85); }); A(); a(); this.o(0x85); A(); d(); this.o(0x85, 0x83); ovf(); }
    else if (K === 6 || K === 7) { const u = K === 6; x3(() => { d(); d(); this.i64(1); this.o(u ? 0x7d : 0x7c, 0x85); this.i64(1); this.o(0x85); }); d(); m(); this.i64(u ? 1n << BigInt(bits - 1) : (1n << BigInt(bits - 1)) - 1n); this.o(0x51, 0xad); this.i64(11); this.o(0x86, 0x84); }
    else if (K === 8 || K === 9) { a(); d(); this.o(0x85); ovf(); }
  }
  /* cc_compute_c, cc_compute_all: worked out here for the kinds known to come here, the engine's helper for any other */
  flags(all, q) {
    const ks = this.kinds(q[4]), can = ks.filter((k) => this.ccCan(all, k)), rest = can.length !== ks.length, n = all ? 'cc_compute_all' : 'cc_compute_c', f = this.loc('f', I32);
    if (rest) { this.helperFn(n); this.out(); }
    let open = 0; can.forEach((k, i) => { if (rest || i < can.length - 1) { this.push(q[4], I32); this.i32(k); this.o(0x46, 4, I64); open++; this.ccPush(all, k, q); this.o(5); } else this.ccPush(all, k, q); });
    if (rest) { for (const z of q.slice(1, 4)) this.push(z, I64); this.push(q[4], I32); this.get(f); this.c.push(0x11); uleb(this.c, this.helpers.type([I64, I64, I64, I32], I64)); uleb(this.c, 0); }
    while (open--) this.o(0x0b); this.pop(q[0], I64);
  }
  helperFn(name) { let i = this.helpers.names.get(name); if (i === undefined) this.helpers.names.set(name, i = this.helpers.first + this.helpers.names.size); this.get(this.R); this.mem(0x28, 28); this.mem(0x28, 4 * i); this.tee(this.loc('f', I32)); this.o(0x45); }
  divide(sg, wide, d) {
    const a = this.v('rax'), c = this.v('rdx'), N = this.loc('m1', I64), Y = this.loc('m2', I64), Q = this.loc('mq', I64), lo = 0xffffffffn;
    if (wide) {
      this.rd(a); this.set(N); this.push(d, I64); this.set(Y);
      if (sg) { this.rd(c); this.get(N); this.i64(63); this.o(0x87, 0x52); this.get(Y); this.i64(1); this.o(0x7c); this.i64(2); this.o(0x54, 0x72); } else { this.rd(c); this.o(0x50, 0x45); this.get(Y); this.o(0x50, 0x72); }
      this.out(); this.get(N); this.get(Y); this.o(sg ? 0x7f : 0x80); this.wr(a); this.get(N); this.get(Y); this.o(sg ? 0x81 : 0x82); return this.wr(c);
    }
    this.rd(c); this.i64(32); this.o(0x86); this.rd(a); this.i64(lo); this.o(0x83, 0x84); this.set(N); this.push(d, I64); if (sg) this.o(0xc4); else { this.i64(lo); this.o(0x83); } this.set(Y);
    if (sg) { this.get(Y); this.i64(1); this.o(0x7c); this.i64(2); this.o(0x54); this.out(); this.get(N); this.get(Y); this.o(0x7f); this.tee(Q); this.get(Q); this.o(0xc4, 0x52); this.out(); } else { this.get(Y); this.get(N); this.i64(32); this.o(0x88, 0x58); this.out(); this.get(N); this.get(Y); this.o(0x80); this.set(Q); }
    this.get(Q); this.i64(lo); this.o(0x83); this.wr(a); this.get(N); this.get(Y); this.o(sg ? 0x81 : 0x82); this.i64(lo); this.o(0x83); this.wr(c);
  }
  atomic(k, sz, q) {
    const mmu = Number(BigInt(q[q.length - 1].slice(1)) & 15n), t = sz === 8 ? I64 : I32, h = this.tlb(q[2], mmu, 8, sz, sz, true), al = Math.log2(sz), ix = { 8: 1, 4: 0, 1: 2, 2: 3 }[sz];
    const mk = () => { if (sz < 4) { this.i32(sz === 1 ? 0xff : 0xffff); this.o(0x71); } }; this.get(h); this.push(q[3], t); mk();
    if (k === 'cmpxchg') { this.push(q[4], t); mk(); this.o(0xfe); this.c.push(0x48 + ix, al, 0); } else { const n = k.includes('add') ? 0x1e : k.includes('and') ? 0x2c : k.includes('xor') ? 0x3a : k.includes('or') ? 0x33 : 0x41; this.o(0xfe); this.c.push(n + ix, al, 0); if (k.endsWith('_fetch')) { this.push(q[3], t); this.o(t === I64 ? { 0x1e: 0x7c, 0x2c: 0x83, 0x33: 0x84, 0x3a: 0x85 }[n] : { 0x1e: 0x6a, 0x2c: 0x71, 0x33: 0x72, 0x3a: 0x73 }[n]); mk(); } }
    this.pop(q[0], t);
  }
  /* can this operation leave? */
  leaves(op, a) { return /^(qemu_|bb_ld128|bb_st128)/.test(op) || (op === 'call' && a[0] !== 'lookup_tb_ptr' && !/^((mulsh|muluh)_i64|(min|max|cmp(eq|lt|le|unord|neq|nlt|nle|ord)|u?comi)(ss|sd)|cvtts[sd]2s[iq]|cvts[iq]2s[sd]|punpck[lh](bw|wd|dq|qdq)_xmm|cvtdq2ps_xmm|cvttps2dq_xmm)$/.test(a[0]) && !(/^cc_compute_(all|c)$/.test(a[0]) && this.kinds(a[7]).every((k) => this.ccCan(a[0][11] === 'a', k)))); }

  /* the values cc_op can have at the start of each block: a set of numbers, null among them for anything */
  ccFlow() {
    this.ccIn = new Map([...this.reach].map((i) => [i, new Set()])); this.ccIn.get(this.en).add(null); const q = [...this.reach];
    while (q.length) {
      const i = q.shift(), b = this.bs[i], from = this.ccIn.get(i);
      const go = (key, v) => { const j = this.pos.get(key); if (j === undefined || !this.reach.has(j)) return; const t = this.ccIn.get(j), n = t.size; if (v === -1) for (const x of from) t.add(x); else t.add(v); if (t.size !== n && !q.includes(j)) q.push(j); };
      for (const k of b.succ) go(k, b.ccTo.get(k)); for (const k of b.ind) go(k, b.ccInd);
    }
  }
  block(bi) {
    const b = this.b = this.bs[bi]; this.bi = bi; this.ptr = new Map(); this.pend = new Map(); this.ripk = 0n; this.live = true; this.gtb = undefined; this.cco = [...this.ccIn.get(bi)]; if (this.cco.length > 5) this.cco = [null]; this.firstInsn = b.insns.length > 1 ? 1 : 0;
    this.start(this.label('M')); this.cur.undef = false; this.cur.head = bi;
    const rip = this.v('rip'); this.v('cc_op'); this.written.add('rip'); 
    if (this.poll.has(bi)) {
      const irq = this.node(); irq.term = ['irq', bi]; { const c = this.c; this.c = irq.c; this.ripOut(0n); this.c = c; } const lv = this.node(); lv.term = ['again', bi]; irq.cold = lv.cold = true;
      this.get(this.E); this.i32(-8); this.o(0x6a); this.mem(0x28, 0); this.i32(0); this.o(0x48); this.brif(irq); const lc = this.loc('lc', I32); this.get(lc); this.i32(1); this.o(0x6a); this.tee(lc); this.i32(4000); this.o(0x4a); this.brif(lv);
    }
    for (this.ii = 0; this.ii < b.insns.length; this.ii++) {
      const { st, ops } = b.insns[this.ii]; this.lastOut = -1; if (st && st[1]) this.cco = [st[1]]; const cc0 = this.cco; let cc = cc0; this.ripk0 = this.ripk; ops.forEach(([o, a], i) => { this.cco = cc; if (this.leaves(o, a)) this.lastOut = i; cc = this.ccNext(o, a, cc); }); this.cco = cc0;
      const s = { nn: this.nodes.length, cur: this.cur, cl: this.c.length, memo: new Map(this.memo), ptr: new Map(this.ptr), ripk: this.ripk, live: this.live, lab: new Map() };
      for (const [k, n] of this.memo) s.lab.set(k, { undef: n.undef, rip: n.rip, from: n.from, term: n.term, l: n.c.length });
      this.dirty = this.mixed = false; this.pend.clear();
      try {
        let st_ = false; for (const [o, a] of ops) { const mem = /^(qemu_|bb_ld128|bb_st128)/.test(o); if (mem && st_ && ops.some(([x]) => /^(qemu_ld|bb_ld128)/.test(x))) skip('memory order'); if (mem && /_st/.test(o)) st_ = true; }
        for (this.i = 0; this.i < ops.length; this.i++) { if (this.pend.size && this.i > this.lastOut) this.commit(); this.op(ops[this.i][0], ops[this.i][1]); this.cco = this.ccNext(ops[this.i][0], ops[this.i][1], this.cco); }
        this.commit();
      } catch (e) {
        if (!(e instanceof Skip)) throw e; (this.cutIn = this.cutIn || new Set()).add(bi); this.stats.cut.set(e.message, (this.stats.cut.get(e.message) || 0) + 1); if (!st) return false;
        this.nodes.length = s.nn; this.memo = s.memo; for (const [k, x] of s.lab) { const n = this.memo.get(k); n.undef = x.undef; n.rip = x.rip; n.from = x.from; n.term = x.term; n.c.length = x.l; } this.cur = s.cur; this.c = s.cur.c; this.c.length = s.cl; this.cur.term = null; this.pend.clear();
        this.cur.term = ['go', this.outNode()];
        /* jumps past this point: the way out of the instruction that begins there */
        for (const [k, n] of [...this.memo]) if (n.undef && k.startsWith(bi + '$')) { const j = b.insns.findIndex((x) => x.ops.length && x.ops[0][0] === 'set_label' && x.ops[0][1][0] === n.label); if (j < 1) return false; const c = this.c; this.c = n.c; this.ripOut(b.lab.get(n.label)); this.at(b.insns[j].st); n.term = ['xb']; n.undef = false; this.c = c; }
        return true;
      }
    }
    this.cur.term = ['exit0', bi]; return true;
  }

  build() {
    this.C = 0; this.E = this.loc('E', I32); this.R = this.loc('R', I32); this.T = this.loc('T', I32); this.RB = this.loc('rb', I64);
    this.ccFlow();
    for (const i of this.reach) if (!this.block(i)) return null;
    /* nodes reached, in reverse post order; edges into unit blocks resolved */
    const S = (n) => { const t = n.term; return !t ? [] : t[0] === 'if' ? [t[2], t[1]] : t[0] === 'go' ? [t[1]] : t[0] === 'to' ? [this.memo.get(t[1] + 'M')] : t[0] === 'ptr' ? t[2] || (t[2] = [...this.bs[t[1]].ind].map((k) => this.pos.get(k)).filter((j) => j !== undefined && this.reach.has(j)).slice(0, 8).map((j) => this.memo.get(j + 'M'))) : []; };
    const root = this.memo.get(this.en + 'M'), post = [], col = new Map([[root, 1]]), st = [[root, S(root), 0]];
    while (st.length) { const f = st[st.length - 1]; if (f[2] < f[1].length) { const y = f[1][f[2]++]; if (!col.has(y)) { col.set(y, 1); st.push([y, S(y), 0]); } } else { st.pop(); post.push(f[0]); } }
    const rpo = post.reverse(); rpo.forEach((n, i) => { n.r = i; n.pred = []; n.kids = []; n.loop = false; }); for (const n of rpo) for (const y of S(n)) y.pred.push(n);
    /* immediate dominators */
    root.dom = root; let ch = true; const meet = (a, b) => { while (a !== b) { while (a.r > b.r) a = a.dom; while (b.r > a.r) b = b.dom; } return a; }; for (const n of rpo) if (n !== root) n.dom = null;
    while (ch) { ch = false; for (const n of rpo) if (n !== root) { let d = null; for (const p of n.pred) if (p.dom) d = d ? meet(p, d) : p; if (d !== n.dom) { n.dom = d; ch = true; } } }
    for (const n of rpo) if (n !== root) n.dom.kids.push(n);
    const doms = (a, b) => { while (b.r > a.r) b = b.dom; return a === b; }; this.S = S; for (const n of rpo) { n.fwd = 0; for (const p of n.pred) { if (p.r < n.r) n.fwd++; else if (doms(n, p)) n.loop = true; } }
    this.doms = doms; const B = this.c = []; this.emitHead(B); this.ctx = [];
    /* the shared ways out are the code after these blocks */
    const outs = ['leave', 'ptr', 'exit', 'xf', 'xb']; for (const x of outs) { this.o(2, 0x40); this.ctx.push(x); } this.tree(root); this.o(0);
    const sync = () => { for (const n of this.written) { const x = this.vars.get(n); if (x.t === V128 && x.off >= XT) continue; this.get(this.E); this.get(x.home); if (x.t === V128) { this.simd(11, 0); uleb(B, x.off); } else this.mem(x.t === I64 ? 0x37 : 0x36, x.off); } };
    const put = (f, v) => { this.get(0); v(); this.mem(0x36, f); }, mp = (o) => { this.get(this.R); this.get(this.T); this.i32(3); this.o(0x74, 0x6a); this.mem(0x28, 32 + o); };
    for (const x of outs.slice().reverse()) {
      this.o(0x0b); this.ctx.pop();
      if (x === 'xb') { sync(); put(8, () => this.i32(0)); put(16, () => this.i32(1)); this.i32(0); this.o(0x0f); }
      if (x === 'xf') { sync(); put(8, () => mp(0)); put(16, () => this.i32(1)); put(44, () => this.i32(1)); this.i32(0); this.o(0x0f); }
      if (x === 'exit') { sync(); put(8, () => this.i32(0)); this.get(this.T); this.o(0x0f); }
      if (x === 'ptr') { sync(); this.get(this.E); this.get(this.R); this.mem(0x28, 4); this.c.push(0x11); uleb(B, this.helpers.type([I32], I32)); uleb(B, 0); this.set(this.T); this.jump(put); }
      if (x === 'leave') { sync(); this.jump(put); }
    }
    this.o(0x0b); return B;
  }
  /* go on at the block T (a TB's code): in its compiled code if it has some and the chain is not too long */
  jump(put) {
    const s = this.loc('s', I32), T = this.T; put(8, () => this.get(T)); put(16, () => this.i32(1)); this.o(2, 0x40); this.get(T); this.o(0x45, 0x0d, 0);
    const bu = this.loc('bu', I32); this.get(0); this.get(0); this.mem(0x28, 36); this.i32(1); this.o(0x6b); this.tee(bu); this.mem(0x36, 36); this.get(bu); this.i32(1); this.o(0x48, 0x0d, 0);
    this.get(T); this.get(0); this.mem(0x28, 32); this.o(0x6a); this.mem(0x28, 0); this.tee(s); this.o(0x45, 0x0d, 0); this.get(s); this.mem(0x28, 0); this.get(T); this.o(0x47, 0x0d, 0);
    this.get(s); this.i32(1); this.mem(0x36, 8); this.get(0); this.get(s); this.mem(0x28, 4); this.c.push(0x11); uleb(this.c, this.helpers.type([I32], I32)); this.o(0, 0x0f, 0x0b); this.i32(0); this.o(0x0f);
  }
  emitHead() {
    const b0 = this.bs[0], ret = (w) => { this.o(4, 0x40); this.get(0); this.i32(1); this.mem(0x36, 16); this.get(0); this.i32(w); this.mem(0x36, 44); this.i32(0); this.o(0x0f, 0x0b); };
    this.get(0); this.mem(0x28, 0); this.set(this.E); this.c.push(0x23); uleb(this.c, 0); this.mem(0x28, 0); this.mem(0x28, 4 * this.un); this.set(this.R);
    this.get(this.E); this.i32(-4); this.o(0x6a); this.i32(0); this.mem(0x3a, 0);
    this.get(this.R); this.mem(0x28, 0); this.get(this.R); this.mem(0x28, 32 + 8 * this.en); this.get(0); this.mem(0x28, 8); this.o(0x47, 0x72); ret(2);
    if (this.fp) { [16, 20, 24].forEach((f, i) => { this.get(this.E); this.get(this.R); this.mem(0x28, f); this.o(0x6a); this.mem(0x2d, 0); if (i) this.o(0x72); }); ret(1); }
    for (const m of this.mmus) { this.get(this.E); this.i32(b0.tlb + 8 * m); this.o(0x6a); this.tee(this.loc('tm' + m, I32)); this.mem(0x28, 4); this.set(this.loc('tt' + m, I32)); this.get(this.loc('tm' + m, I32)); this.mem(0x28, 0); this.set(this.loc('tm' + m, I32)); }
    for (const x of this.vars.values()) { const f = this.envp(x.off); if (x.t === V128) { this.simd(0, 0); uleb(this.c, f); } else this.mem(x.t === I64 ? 0x29 : 0x28, f); this.set(x.home); }
    this.get(this.vars.get('rip').home); this.i64(this.bs[this.en].pc - b0.pc); this.o(0x7d); this.set(this.RB);
  }
  tree(x) {
    const ks = x.kids.filter((k) => k.fwd > 1).sort((a, b) => b.r - a.r), go = () => this.within(x, ks, 0);
    if (x.loop) { this.o(3, 0x40); this.ctx.push(x); go(); this.ctx.pop(); this.o(0x0b); } else go();
  }
  within(x, ks, i) {
    if (i < ks.length) { this.o(2, 0x40); this.ctx.push({ after: ks[i] }); this.within(x, ks, i + 1); this.ctx.pop(); this.o(0x0b); this.tree(ks[i]); return; }
    for (let j = 0; j < x.c.length; j++) this.c.push(x.c[j]); this.term(x);
  }
  depth(f) { for (let i = this.ctx.length - 1; i >= 0; i--) if (f(this.ctx[i])) return this.ctx.length - 1 - i; throw new Error('no such block'); }
  br(name) { this.o(0x0c); uleb(this.c, this.depth((c) => c === name)); }
  /* the jump from x to y; a loop entered in its middle cannot be written down here: through the engine instead */
  goTo(x, y) {
    if (y.r <= x.r) { if (this.doms(y, x)) { this.o(0x0c); uleb(this.c, this.depth((c) => c === y)); return; } if (y.head === undefined) throw new Error('jump'); this.again(y.head); return; }
    if (y.fwd > 1) { this.o(0x0c); uleb(this.c, this.depth((c) => c.after === y)); return; }
    this.tree(y);
  }
  tcOf(i, f) { this.get(this.R); this.mem(0x28, 32 + 8 * i + f); }
  again(i) { const rip = this.vars.get('rip'); this.get(this.RB); this.i64(this.bs[i].pc - this.bs[0].pc); this.o(0x7c); this.set(rip.home); this.tcOf(i, 0); this.set(this.T); this.br('leave'); }
  term(x) {
    const t = x.term, ex = () => { this.set(this.T); this.br('exit'); };
    switch (t[0]) {
    case 'if': this.o(4, 0x40); this.ctx.push('if'); this.goTo(x, t[1]); this.o(5); this.goTo(x, t[2]); this.ctx.pop(); this.o(0x0b); return;
    case 'go': return this.goTo(x, t[1]);
    case 'to': return this.goTo(x, this.memo.get(t[1] + 'M'));
    case 'again': return this.again(t[1]);
    case 'irq': this.tcOf(t[1], 4); this.i32(3); this.o(0x72); return ex();
    case 'exit0': this.i32(0); return ex();
    case 'xf': return this.br('xf'); case 'xb': return this.br('xb');
    case 'gtb': this.tcOf(t[1], 4); this.get(this.R); this.mem(0x28, 8); this.o(0x6a); this.mem(0x28, 4 * t[2]); this.tee(this.T); this.o(4, 0x40); this.ctx.push('if'); this.br('leave'); this.ctx.pop(); this.o(0x0b); this.tcOf(t[1], 4); this.i32(t[2]); this.o(0x72); return ex();
    case 'ptr': {
      const c = t[2], rip = this.vars.get('rip').home;
      if (c.length) {
        const j = this.loc('j', I32), h = this.loc('e', I32), f = this.loc('T2', I32); this.get(rip); this.get(rip); this.i64(5); this.o(0x88, 0x85, 0xa7); this.set(h);
        const o = this.envp(this.bs[0].jc); this.mem(0x28, o); this.get(this.R); this.mem(0x28, 12); this.o(0x6a); this.get(h); this.i32(5); this.o(0x76); this.i32(0x3f80); this.o(0x71); this.get(h); this.i32(127); this.o(0x71, 0x72); this.i32(4); this.o(0x74, 0x6a); this.tee(j);
        this.mem(0x29, 8); this.get(rip); this.o(0x51, 4, 0x40); this.ctx.push('if'); this.get(j); this.mem(0x28, 0); this.set(f);
        for (const y of c) { this.get(f); this.tcOf(y.head, 4); this.o(0x46); this.get(rip); this.get(this.RB); this.i64(this.bs[y.head].pc - this.bs[0].pc); this.o(0x7c, 0x51, 0x71, 4, 0x40); this.ctx.push('if'); this.goTo(x, y); this.ctx.pop(); this.o(0x0b); }
        this.ctx.pop(); this.o(0x0b);
      }
      return this.br('ptr');
    }
    }
    throw new Error('end ' + t);
  }
}

/* ---- units ---- */
function walk(r, succ) {
  const back = new Set(), col = new Map([[r, 1]]), st = [[r, succ(r), 0]];
  while (st.length) { const f = st[st.length - 1]; if (f[2] < f[1].length) { const y = f[1][f[2]++]; if (col.get(y) === 1) back.add(y); else if (!col.has(y)) { col.set(y, 1); st.push([y, succ(y), 0]); } } else { col.set(f[0], 2); st.pop(); } }
  return [new Set(col.keys()), back];
}
function group(byPc, want) {
  const near = (a, b) => { const d = a - b; return d < 1n << 30n && d > -(1n << 30n); }, order = [...byPc.values()].filter(want).sort((a, b) => (b.head - a.head) || (a.pc < b.pc ? -1 : 1)), done = new Set(), units = [], pred = new Map();
  for (const b of order) for (const k of [...b.succ, ...b.ind]) { if (!pred.has(k)) pred.set(k, []); pred.get(k).push(b); }
  for (const s of order) {
    if (done.has(s.key)) continue; const u = [], q = [s]; done.add(s.key);
    const add = (b) => { if (b && !done.has(b.key) && want(b) && near(b.pc, s.pc)) { done.add(b.key); q.push(b); return true; } return false; };
    while (q.length && u.length < MAXM) { const x = q.shift(); u.push(x); for (const k of [...[...x.succ].sort(), ...[...x.ind].sort()]) add(byPc.get(k)); if (!q.length) out: for (const m of u) for (const z of pred.get(m.key) || []) if (add(z)) break out; }
    for (const x of q) done.delete(x.key); units.push(u);
  }
  return units;
}

/*
 * Is block en the head of a loop that runs inside its unit? Entering and leaving a unit stores and loads the guest's registers,
 * so code that comes and goes is better off in the engine's own regions.
 */
function selfContained(en, reach, poll, succ, u, pos, cut) {
  if (!poll.has(en)) return false; let n = 0, bad = 0;
  for (const i of reach) {
    if (!walk(i, succ)[0].has(en)) continue;                  // not part of the loop
    if (cut && cut.has(i)) return false;
n++; const b = u[i]; if ([...b.ind].some((k) => !pos.has(k))) bad++;      // a jump nobody has taken yet counts as never taken
  }
  return bad * 8 <= n;
}

function compile(texts, opt = {}) {
  const byPc = parse(Array.isArray(texts) ? texts : [texts]), un0 = opt.unit || 0; if (opt.done) for (const [k, b] of byPc) if (opt.done.has(b.id)) byPc.delete(k); for (const b of byPc.values()) lex(b);
  const names = opt.names || new Map(), cut = new Map(), out = []; let refused = 0;
  const unit = (u) => {
    const un = un0 + out.length, pos = new Map(u.map((b, i) => [b.key, i])), succ = (i) => [...new Set([...u[i].succ, ...u[i].ind])].map((k) => pos.get(k)).filter((j) => j !== undefined);
    const ind = new Set(); u.forEach((b, i) => succ(i).forEach((j) => { if (j !== i) ind.add(j); })); const ent = new Set(u.map((_, i) => i).filter((i) => !ind.has(i))), cov = new Set();
    for (const r of [...ent]) { const [o, b] = walk(r, succ); o.forEach((x) => cov.add(x)); b.forEach((x) => ent.add(x)); }
    for (let i = 0; i < u.length; i++) if (!cov.has(i)) { ent.add(i); const [o, b] = walk(i, succ); o.forEach((x) => cov.add(x)); b.forEach((x) => ent.add(x)); }
    for (;;) { let more = false; for (const r of [...ent]) for (const x of walk(r, succ)[1]) if (!ent.has(x)) { ent.add(x); more = true; } if (!more) break; }
    const types = [], tkey = new Map(), T = (p, r) => { const k = p + '>' + r; let i = tkey.get(k); if (i === undefined) { i = types.length; const t = [0x60]; uleb(t, p.length); t.push(...p); uleb(t, r ? 1 : 0); if (r) t.push(r); types.push(t); tkey.set(k, i); } return i; }, main = T([I32], I32), fns = [];
    for (const en of [...ent].sort((a, b) => a - b)) {
      const [reach, poll] = walk(en, succ), f = new Fn(un, u, en, reach, poll, pos, { names, type: T, first: opt.name0 || 0 }), c = f.build(); for (const [k, n] of f.stats.cut) cut.set(k, (cut.get(k) || 0) + n); if (!c || (opt.loops && !selfContained(en, reach, poll, succ, u, pos, f.cutIn))) { ent.delete(en); continue; }
      if (c.length > MAXCODE) return false; const body = []; uleb(body, f.ltypes.length); for (const t of f.ltypes) body.push(1, t); fns.push([en, body, c]);
    }
    if (!fns.length) { refused++; return true; }
    const m = [0, 0x61, 0x73, 0x6d, 1, 0, 0, 0], sec = (id, a) => { m.push(id); uleb(m, a.length); for (let i = 0; i < a.length; i++) m.push(a[i]); }; let s = [];
    uleb(s, types.length); types.forEach((t) => s.push(...t)); sec(1, s);
    s = []; uleb(s, 3); str(s, 'env'); str(s, 'memory'); s.push(2, 3); uleb(s, 0); uleb(s, 65536); str(s, 'env'); str(s, '__indirect_function_table'); s.push(1, 0x70, 0, 0); str(s, 'GOT.mem'); str(s, 'UT'); s.push(3, I32, 1); sec(2, s);
    s = []; uleb(s, fns.length); fns.forEach(() => uleb(s, main)); sec(3, s);
    s = []; uleb(s, fns.length); fns.forEach(([en], i) => { str(s, 'u' + un + '_' + en); s.push(0); uleb(s, i); }); sec(7, s);
    s = []; uleb(s, fns.length); fns.forEach(([, a, c]) => { uleb(s, a.length + c.length); for (const x of a) s.push(x); for (let i = 0; i < c.length; i++) s.push(c[i]); }); sec(10, s);
    out.push({ m: u.map((b, i) => ({ d: Number(b.pc - u[0].pc), size: b.size, icount: b.icount, flags: b.flags, cs: parseInt(b.cs, 16), code: b.code, pc: b.pc.toString(16), tc: b.tc, id: b.id, vex: opt.live, e: +ent.has(i) })), wasm: Uint8Array.from(m) }); return true;
  };
  const todo = group(byPc, opt.want || (() => true)); while (todo.length) { const u = todo.shift(); if (!unit(u)) { const h = u.length >> 1; if (h) todo.unshift(u.slice(0, h), u.slice(h)); else refused++; } }
  return { units: out, names: [...names.keys()], cut, refused };
}

/* units -> the file (or message) accel/tcg/bb-aot.c reads */
function pack({ units, names }, live) {
  const nm = units.reduce((a, u) => a + u.m.length, 0), hex = (s) => Uint8Array.from(s.match(/../g) || [], (x) => parseInt(x, 16)), codes = units.flatMap((u) => u.m.map((m) => hex(m.code))), cl = codes.reduce((a, c) => a + c.length, 0), nt = names.map((n) => n + '\0').join('') + '\0';
  let off = (20 + 20 * units.length + 32 * nm + cl + nt.length + 15) & ~15; const total = off + units.reduce((a, u) => a + ((u.wasm.length + 15) & ~15), 0), o = new Uint8Array(total), d = new DataView(o.buffer); let p = 0; const w = (v) => { d.setUint32(p, v >>> 0, true); p += 4; };
  [0x32544f41, units.length, nm, cl, nt.length].forEach(w); let first = 0; for (const u of units) { w(u.m.length); w(first); w(off); w(u.wasm.length); w(0); o.set(u.wasm, off); off += (u.wasm.length + 15) & ~15; first += u.m.length; }
  let c = 0, k = 0; for (const u of units) for (const m of u.m) { w(m.d); w(m.size); w(m.icount); w(m.flags & (m.vex ? -1 : ~(1 << 28))); w(m.cs); w(m.e); w(c); w(live ? m.tc : 0); c += codes[k++].length; }
  for (const x of codes) { o.set(x, p); p += x.length; } for (let i = 0; i < nt.length; i++) o[p++] = nt.charCodeAt(i); return o;
}
/*
 * In the app: a worker that turns what the engine finds hot into units while the guest runs. Both directions go through
 * buffers in the engine's memory (aot_mail in accel/tcg/bb-aot.c): lock, text, tlen, back, blen, units taken, names taken.
 */
function serve({ memory, mail, cap }) {
  const M = new Int32Array(memory.buffer, mail, 8), names = new Map(), done = new Set(), ready = [], MAXU = 16000, MAXM = 120000, KEEP = 160; let unit = M[5], name0 = M[6], known = 0, blocks = 0, quiet = 0, fresh = false, next = 0, since = 0;
  /* what the engine told, region by region. A loop can come in several pieces: they are kept until they are in a unit */
  const pool = new Map(), idOf = (l) => { const m = {}; for (const w of l.slice(0, l.indexOf(' ops=')).split(' ')) { const e = w.indexOf('='); if (e > 0) m[w.slice(0, e)] = w.slice(e + 1); } return m.phys + m.flags + m.code; };
  const take = () => {
    while (Atomics.exchange(M, 0, 1)) { /* held for a copy only */ }
    const n = M[2] >>> 0, u = n ? new Uint8Array(memory.buffer, M[1] >>> 0, n).slice() : null; M[2] = 0; Atomics.store(M, 0, 0); let s = ''; if (u) for (let i = 0; i < n; i += 8192) s += String.fromCharCode.apply(null, u.subarray(i, i + 8192)); return s;
  };
  const step = () => {
    const t = take(); if (t) { quiet = 0; if (!fresh) since = performance.now(); fresh = true; for (const l of t.split('\n')) { const h = /^\[regdump\] (\d+) /.exec(l); if (!h) continue; let r = pool.get(h[1]); if (!r) pool.set(h[1], r = { text: '', ids: [] }); r.text += l + '\n'; r.ids.push(idOf(l)); } } else quiet++;
    if (fresh && (quiet > 2 || performance.now() > since + 1000) && performance.now() > next && ready.length < 4 && unit < MAXU && blocks < MAXM) {
      for (const [k, r] of pool) if (r.ids.every((x) => done.has(x))) pool.delete(k); while (pool.size > KEEP) pool.delete(pool.keys().next().value);
      const t0 = performance.now(), r = compile([...pool.values()].map((x) => x.text).join(''), { unit, names, name0, done, live: true, loops: LOOPS }); fresh = false; unit += r.units.length;
      for (const u of r.units) for (const m of u.m) { done.add(m.id); blocks++; }
      if (r.units.length) { const all = [...names.keys()]; r.names = all.slice(known); known = all.length; ready.push(pack(r, true)); }
      next = performance.now() + 20 * (performance.now() - t0);        // a twentieth of a core at most
      if (TELL && r.units.length) self.postMessage('[units] ' + Math.round(performance.now() - t0) + ' ms, regions kept ' + pool.size + ', refused ' + r.refused + ', made ' + r.units.map((u) => u.m[0].pc + ':' + u.m.length).join(' '));
    } else if (unit >= MAXU || blocks >= MAXM) pool.clear();
    if (ready.length && !Atomics.load(M, 4)) { const p = ready.shift(); if (p.length <= cap) { new Uint8Array(memory.buffer, M[3] >>> 0, p.length).set(p); Atomics.store(M, 4, p.length); } else unit = MAXU; }
  };
  setInterval(() => { try { step(); } catch (e) { fresh = false; pool.clear(); self.postMessage('[units] ' + (e.stack || e)); } }, 150);
}
root.unitc = { compile, pack };
if (typeof WorkerGlobalScope === 'function' && typeof importScripts === 'function') self.onmessage = (e) => { if (e.data && e.data.mail) serve(e.data); };
if (typeof module === 'object' && module.exports) module.exports = root.unitc;
})(typeof globalThis === 'object' ? globalThis : self);

/* node unitc.js OUT.idx REC.txt.. */
if (typeof require === 'function' && typeof module === 'object' && require.main === module) {
  const fs = require('fs'), [, , out, ...rec] = process.argv, t0 = performance.now(), r = globalThis.unitc.compile(rec.map((f) => fs.readFileSync(f, 'latin1')), { loops: !!process.env.LOOPS }), p = globalThis.unitc.pack(r); let bad = 0;
  r.units.forEach((u, i) => { try { new WebAssembly.Module(u.wasm); } catch (e) { if (bad++ < 6) { console.log('unit', i, u.m[0].pc, String(e).slice(0, 260)); fs.writeFileSync(out + '.bad' + bad + '.wasm', u.wasm); } } });
  fs.writeFileSync(out, p); console.log('units', r.units.length, 'invalid', bad, 'refused', r.refused, 'bytes', p.length, 'ms', Math.round(performance.now() - t0)); console.log('left to the engine:', [...r.cut].sort((a, b) => b[1] - a[1]).slice(0, 25).map(([k, n]) => k + '*' + n).join(' '));
}
