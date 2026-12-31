#!/usr/bin/env python3
"""gcpatch.py out.js [out.js ...] : post-link patch for the engine's JavaScript glue (run after every engine build).

WebKit frees the machine code of a dropped WebAssembly module only when the context that made it runs a FULL
collection, and only after every other context (the page thread and each pthread worker) has collected too.
Contexts that hold the guest's multi-GB memory have collection thresholds so high that they only ever run
partial collections, so the code of evicted guest blocks was never returned to WebKit's fixed 512 MB pool of
executable memory: it reached ~360 MB after 12-14 minutes of new guest code (6-7 CPU-Z launches) and the
guest fell to a tenth of its speed, at any core count.

Asking for a 4 GB WebAssembly.Memory and dropping it makes WebKit run that full collection (it reports memory
pressure on the request, or - where the request is refused - collects synchronously before failing).

Every context does that every PERIOD ms: from the clock reads each thread already makes, from block
instantiation, and on a message from the page thread to every worker. The page thread also collects while it
reads the guest's disk and RAM snapshot, once per 32 MB (__bbGcNow, called by lazypack.js): the chunks it has
used up are garbage.

The request could block for good: WebKit's marking helpers are shared by all contexts of the page, and stay
with a context that went to sleep (Atomics.wait) in the middle of its own collection. The requesting thread
then waited in JSC::Heap::waitForCollection for a helper, and the sleeper for that thread: the guest was
frozen (seen within minutes of Android use, once a second). So sleeping threads wake up every 100 ms and let a
pending collection go on (util/qemu-thread-posix.c); threads that only run guest code do so at clock reads.
A thread that only sleeps reads no clock: it asks for its own collection at those wake-ups too. Without that
its garbage stayed (1.8 MB/s) and, as one context had not collected, so did the code of all dropped blocks.
Only with share=1 (vCPU threads return to the event loop): run.js loads out.js?nogc=1 without it, and on any
safety-ladder step."""
import sys

PERIOD = 1000    # 3 s: single-core CPU-Z loses about a fifth; 10 s: Android also uses 0.2 GB more

for p in sys.argv[1:]:
    s = open(p).read()
    if 'function __bbGcNudge' in s:      # the engine's own code calls it as well
        print('already patched', p); continue
    def rep(old, new):
        global s
        assert s.count(old) == 1, old[:60]
        s = s.replace(old, new)
    # __bbGcOn: the page loads out.js?nogc=1 to switch the nudge off (every worker loads the same URL).
    # The small array: a thread that is never asleep but only runs guest code makes no objects, so a collection
    # that needs it to stop for a moment would wait (see the comment in util/qemu-thread-posix.c).
    NUDGE = ('var __bbGcL=0,__bbGcP=0,__bbGcA,__bbGcOn=!/[?&]nogc=1/.test(_scriptName||"");function __bbGcNudge(t){'
             'if(!__bbGcOn)return;if(t-__bbGcP>=100){__bbGcP=t;__bbGcA=new Array(4000).fill(0)}'
             'if(t-__bbGcL<%d)return;__bbGcL=t;try{new WebAssembly.Memory({initial:65536})}catch(e){}}' % PERIOD)
    rep('var _emscripten_get_now=()=>performance.timeOrigin+performance.now();',
        NUDGE + 'var _emscripten_get_now=()=>{var t=performance.timeOrigin+performance.now();__bbGcNudge(t);return t};')
    rep('return Module.__bbOrigin+p.now()}', 'var t=Module.__bbOrigin+p.now();__bbGcNudge(t);return t}')
    rep('else if(cmd){err(`worker: received unknown command ${cmd}`);err(msgData)}',
        'else if(cmd==="bbgc"){__bbGcNudge(Date.now())}else if(cmd){err(`worker: received unknown command ${cmd}`);err(msgData)}')
    rep('initMainThread(){var pthreadPoolSize=4;',
        'initMainThread(){globalThis.__bbGcNow=()=>{if(__bbGcOn)try{new WebAssembly.Memory({initial:65536})}catch(e){}};setInterval(()=>{__bbGcNudge(Date.now());for(var w of PThread.unusedWorkers)w.postMessage({cmd:"bbgc"});'
        'for(var w of PThread.runningWorkers)w.postMessage({cmd:"bbgc"})},1000);var pthreadPoolSize=4;')
    rep('function instantiate_wasm(key_tb,gen,share){', 'function instantiate_wasm(key_tb,gen,share){__bbGcNudge(Date.now());')
    open(p, 'w').write(s); print('patched', p)
