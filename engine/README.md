# Bootbox engine (QEMU-Wasm)

`qemu-wasm/` is the source of the x86-64 emulator that ships in the app as
`Bootbox/web/vendor/qemu-aload/qemu-system-x86_64.wasm` + `out.js`. The Linux Desktop, Linux Terminal
and Android guests all run on it. It is [ktock/qemu-wasm](https://github.com/ktock/qemu-wasm) (QEMU 8.2
with a WebAssembly TCG backend) plus the Bootbox engine work. QEMU is GPL-2.0, see `qemu-wasm/COPYING`.

The Bootbox changes are mostly in `tcg/wasm32.c`, `tcg/wasm32/tcg-target.c.inc` and `accel/tcg/`:

- lazy wasm modules: a block gets its wasm module only when it turns hot (`lazywasm=1`)
- a compact hot-loop interpreter, the default since 1.0 (`fasttci=1`)
- TCG registers in wasm locals; SSE float ops as native wasm; block chaining
- 16-byte atomics via a spinlock CAS, with no stop-the-world per kernel allocation
- sticky block splits at mid-block device I/O; a 4× per-vCPU jump cache
- a lock-free guest TSC; a pre-grown function table; a cached clock
- the typed helper-call dispatch split into small functions (`tcg/wasm32-tci-calls.c.inc`, generated; the
  generator script was not recovered with this tree, so edit the generated file directly)
- an experimental cross-vCPU module sharing mode (`share=1`, off)
- 1.1: leaner inlined SSE scalar ops (one NaN test on the result, no upper-lane copy when the
  destination is the source, `comiss`/`cvtt*` read each operand once); `fpcheck` stays bit-identical
- 1.1: TCI `br` decodes a zero displacement as "next instruction" (it used to jump to address 0)
- 1.1 (`hammock=1`, off by default): a short forward `jcc` stays inside the TB
  (`target/i386/tcg/translate.c`). Correct, and faster in Chrome (desktop sysbench +38%, 7-Zip +10%), but no
  gain under WebKit/JavaScriptCore (desktop bench-all 11.8 / 33.2 against 12.6 / 35.6 without it). The
  "collapse" first measured under WebKit (CPU-Z 12.1 -> 3.4) was the Mac test rig, not the engine: WebKit
  throttles a page whose window is not on screen, and that run happened while no one was connected

- 1.1: bulk `REP MOVS`/`REP STOS` (`target/i386/tcg/translate.c` `gen_rep_bulk` + `helper_rep_bulk` in
  `mem_helper.c`, `repbulk=0` turns it off). TCG ran one iteration per block exit; the helper does every
  iteration that cannot fault or touch I/O in one call (plain-RAM pages from the TLB, forward direction), the
  ordinary iteration handles the rest with precise faults. Guest memset/memcpy 49 -> 10,800 MB/s; Terminal
  glmark2 30 -> 53 (the clear scene was a third string-op iterations: frame copies, `clear_page`, `copy_user`)
- 1.1: SSE integer shuffles/packs/multiplies and packed float<->int conversions as wasm SIMD
  (`tcg_wasm_out_simd_inline`, `simdinline=0` turns it off); shuffle immediates come from the call's constant
  arguments. The pure SSE helpers are `TCG_CALL_NO_RWG` (the `comis*` helpers now return the flags), so guest
  registers are no longer written back and reloaded around every SSE op: CPU-Z single-thread about +10%
  (Chrome, Terminal guest, paired runs: 16.7 / 15.5 against 15.1 / 14.7). With `gvecool=1` as well, single
  runs reached 17.0 in Chrome and 13.4 on the WebKit desktop (from 11.6)
- 1.1, opt-in (`gvecool=1`): the generic 16-byte vector ops (add/sub/saturating/min/max/logic/compare/shift/
  move) too - `tcg-op-gvec.c` routes them to their out-of-line helper, which the backend emits as one SIMD
  instruction instead of 8-16 64-bit ops. Off by default: it is faster in Chrome but not under WebKit, the
  iPad's engine (Terminal, 3 alternating runs each: CPU-Z 11.6 / 28.3 with it, 11.8 / 28.3 without; glmark2
  33 against 33). The glmark2 "collapses" once blamed on it were the hidden-window throttling above
- build 14 (`gflush=3`, default; `gflush=0` = stock QEMU): a guest address-space switch (CR3 write) no longer
  throws away the kernel's global TLB entries. Stock QEMU flushes the whole software TLB on every CR3 write,
  ignoring x86 global pages (CR4.PGE), so every process switch re-walked the kernel's page tables. The page walk
  marks global leaf entries (`attrs.target_tlb_bit0`), they are recorded as they are filled, and the flush
  re-inserts only those (~1,400) after the normal fast flush. Walking whole TLB tables (`gflush=1`) or the jump
  cache (`gflush=2`) per switch was slower in wasm than the refills. Desktop, Chrome, 3 alternating rounds:
  fork/exec loop -36%, Python start -23%, pipes -21%, xterm start -14%, find -9%; CPU-Z unchanged; checksum +
  multiprocessing stress identical; Android and WebKit boots fine. Idea from Henge (TLB entries surviving
  macOS's frequent flushes). `tlbstats=1` logs CR3 writes / TLB fills per second to the console
- 1.3 (23), `tso=7` (default; bits: 1 stores of a constant, 2 stores, 4 loads): accesses that are not relative to
  the stack pointer get an `atomic.fence`, as x86's memory order asks, and the guest's own barriers are no longer
  dropped from compiled code. `gcsink=1` (default): in a loop of direct jumps, registers held in locals are stored
  only where the CPU state must be exact. Binaryen's `precompute` pass (emsdk 4.0.10) deletes every `atomic.fence`,
  so `smp_mb()` and its relatives emit a marker that `fencepatch.py` turns into the fence after the link
- 1.3 (32), `aot=1` (x86): guest code translated in advance (`accel/tcg/bb-aot.c`, `engine/aot/`). `regdump=1` prints the
  blocks of hot regions with their TCG ops; `engine/aot/gen.py` turns connected blocks into C, clang optimizes that as a
  whole, and `engine/aot/pack.py OUT RECORDING..` writes `pack.idx`, one file that lies next to `out.js`. The engine finds
  a unit by a hash of the guest's bytes, compares every byte of all its blocks, and enters it in place of the block's own
  module; a write to any of the blocks takes the unit out of use. Only what was recorded gets faster. A function over
  100,000 bytes is refused: WebKit never runs its optimizing compiler on one
- 1.3 (36), `aot=2` (x86): the same for every program, on the device. Hot regions of user programs are written as text into
  shared memory; `engine/aot/unitc.js`, a worker of the page, turns whole loops into one WebAssembly function per entry, with
  guest registers, flags and SSE registers in locals, and the processors switch over at the next entry. CPU-Z without any
  pack: 52 / 127 -> 120 / 250 (single / multi, 4 cores, Mac); programs without long numeric loops are unchanged. Code that is
  the same at another address shares a unit, so a unit computes instruction addresses from where it was entered
- 1.3 (36), `mcpy=1` (default, x86): musl's `memcpy` and `memmove` are recognized by their bytes, and copies of 4 to 64 bytes
  that do not overlap are done in place instead of with string instructions: 95-137 ns -> 10-20 ns; glmark2 `buffer` +40%
- 1.3 (33), `engine/desktop-state`: the saved desktop in the Linux image v30. `capture.py` starts the image in a native QEMU
  with the app's devices, lets it settle and saves it while it runs. `helper.sh` runs outside the container: it disconnects
  both shared folders before the save (9p handles do not survive one); after it continues it renews the kernel's random
  number generator (all copies continue with the same one), sets the clock, switches off the cores that were not asked for,
  connects `/share` and gives the desktop its size. `vm.state` is appended to the image's files, so the same image still
  boots. The browser is not started in the saved desktop, because its own random number state would be the same everywhere.
  `virtio-gpu` tells the guest about the window's size once the machine runs
- Correctness rigs for these (all identical to native QEMU and to Docker x86): `fpcheck`, `simdtest`
  (every inlined op, all shuffle immediates, all rounding modes), `reptest` (overlaps, DF=1, addr32, the
  register state at a page fault mid-copy)

Runtime switches are read from `/bootbox-tune` (written by `Bootbox/web/vendor/qemu/run.js`).

## Building

`Dockerfile.engine` is the container2wasm build recipe the engine is built with (emscripten 4.0.10,
1 MB stacks, growable memory up to 3392 MB, symbol map). Point its `qemu-repo` stage at this source:

```bash
docker buildx build --platform linux/amd64 --load -t bootbox-engine \
  --build-context qemu-repo=engine/qemu-wasm \
  --target qemu-emscripten-engine-amd64 -f engine/Dockerfile.engine .
id=$(docker create bootbox-engine true)
docker cp $id:/qemu/build/qemu-system-x86_64.wasm Bootbox/web/vendor/qemu-aload/
docker cp $id:/qemu/build/qemu-system-x86_64      Bootbox/web/vendor/qemu-aload/out.js
cp Bootbox/web/vendor/qemu-aload/out.js Bootbox/web/vendor/qemu-desktop/out.js
docker rm $id
```

Then run `engine/fencepatch.py` on the `.wasm` (without it the engine traps at the first memory barrier) and
`engine/gcpatch.py` on `out.js`.

For day-to-day work, keep the build tree from that stage in a long-lived container, copy changed
source files in, and run `emmake make qemu-system-x86_64` there; an incremental build takes minutes,
a clean one about half an hour.
