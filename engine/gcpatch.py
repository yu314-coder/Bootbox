#!/usr/bin/env python3
"""gcpatch.py out.js [out.js ...] : post-link patch for the engine's JavaScript glue (run after every engine build).

WebKit frees the machine code of a dropped WebAssembly module only when the context that made it runs a FULL
collection, and only after every other context (the page thread and each pthread worker) has collected too.
Contexts that hold the guest's multi-GB memory have collection thresholds so high that they only ever run
partial collections, so the code of evicted guest blocks was never returned to WebKit's fixed 512 MB pool of
executable memory: it reached ~360 MB after 12-14 minutes of new guest code (6-7 CPU-Z launches) and the
guest fell to a tenth of its speed, at any core count.

Asking for a 4 GB WebAssembly.Memory and dropping it makes WebKit run that full collection (it reports memory
pressure on the request, or - where the request is refused - collects synchronously before failing). The patch
does that once a second in every context: from the clock reads each thread already makes, from block
instantiation, and by a message from the page thread to every worker. Measured on the Mac (WebKit, 8 vCPUs,
ten CPU-Z passes in one boot, four runs): pool flat at ~92 MB instead of 360+ MB, all passes at full speed.

CAUTION - only with share=1 (vCPU threads return to the event loop). With sharing off, 4 of 5 runs FROZE:
threads parked for good in JSC::Heap::waitForCollection under constructJSWebAssemblyMemory (the request
took WebKit's synchronous-collection path and the collection never finished). run.js therefore loads
out.js?nogc=1 unless the guest tune has share=1, and on any safety-ladder step."""
import sys

for p in sys.argv[1:]:
    s = open(p).read()
    if '__bbGcNudge' in s:
        print('already patched', p); continue
    def rep(old, new):
        global s
        assert s.count(old) == 1, old[:60]
        s = s.replace(old, new)
    # __bbGcOn: the page loads out.js?nogc=1 to switch the nudge off (every worker loads the same URL).
    NUDGE = ('var __bbGcL=0,__bbGcOn=!/[?&]nogc=1/.test(_scriptName||"");function __bbGcNudge(t){if(!__bbGcOn||t-__bbGcL<1000)return;__bbGcL=t;'
             'try{new WebAssembly.Memory({initial:65536})}catch(e){}}')
    rep('var _emscripten_get_now=()=>performance.timeOrigin+performance.now();',
        NUDGE + 'var _emscripten_get_now=()=>{var t=performance.timeOrigin+performance.now();__bbGcNudge(t);return t};')
    rep('return Module.__bbOrigin+p.now()}', 'var t=Module.__bbOrigin+p.now();__bbGcNudge(t);return t}')
    rep('else if(cmd){err(`worker: received unknown command ${cmd}`);err(msgData)}',
        'else if(cmd==="bbgc"){__bbGcNudge(Date.now())}else if(cmd){err(`worker: received unknown command ${cmd}`);err(msgData)}')
    rep('initMainThread(){var pthreadPoolSize=4;',
        'initMainThread(){setInterval(()=>{__bbGcNudge(Date.now());for(var w of PThread.unusedWorkers)w.postMessage({cmd:"bbgc"});'
        'for(var w of PThread.runningWorkers)w.postMessage({cmd:"bbgc"})},1000);var pthreadPoolSize=4;')
    rep('function instantiate_wasm(key_tb,gen,share){', 'function instantiate_wasm(key_tb,gen,share){__bbGcNudge(Date.now());')


    open(p, 'w').write(s); print('patched', p)
