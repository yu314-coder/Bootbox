#!/usr/bin/env python3
"""fencepatch.py engine.wasm [...] : turns the memory-barrier markers of the engine into atomic.fence (run after every build).

Binaryen's precompute pass (emsdk 4.0.10, part of -O2 and up) deletes atomic.fence, so no smp_mb/smp_rmb/smp_wmb of
QEMU reached the engine, and an ARM device really does reorder memory accesses between threads. include/qemu/atomic.h
therefore writes a store to an address outside the memory, which no pass may touch (and which traps if this step is
forgotten); here the same bytes become the fence and nops."""
import sys

MARK = bytes.fromhex('4198f5f276' '4100' 'fe170200')   # i32.const 0xfedcba98; i32.const 0; i32.atomic.store
FENCE = bytes.fromhex('fe0300') + b'\x01' * (len(MARK) - 3)

for p in sys.argv[1:]:
    b = open(p, 'rb').read()
    n = b.count(MARK)
    b = b.replace(MARK, FENCE)
    left = b.count(MARK[:5])
    if left or b.count(FENCE) < 100:
        sys.exit(f'{p}: {n} markers replaced, {left} not in the expected form')
    open(p, 'wb').write(b)
    print(f'{p}: {n} memory barriers')
