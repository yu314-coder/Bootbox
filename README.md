# Bootbox

<p align="center">
  <img src="docs/bootbox-icon.png" alt="Bootbox" width="180">
</p>

<p align="center">
  A virtual PC for iPad and iPhone. It boots real 64-bit <b>Linux</b> (a desktop with a WebKit browser,
  or a terminal with Python 3.12 and Wine) on a complete x86-64 computer and <b>Android 12</b> on an
  ARM64 one, both emulated on-device in WebAssembly, with real internet, real multi-core and your files in the Files app.
  No jailbreak, no servers, no sign-in.
</p>

<p align="center">
  <a href="https://apps.apple.com/app/id6782149582"><img src="https://img.shields.io/badge/Download_on_the-App_Store-000000?style=for-the-badge&logo=apple&logoColor=white" alt="Download on the App Store" height="40"></a>
</p>

<p align="center">
  <a href="https://apps.apple.com/app/id6782149582"><img src="https://img.shields.io/badge/App%20Store-v1.2-0D96F6?logo=appstore&logoColor=white" alt="App Store v1.2"></a>
  <img src="https://img.shields.io/badge/platform-iPadOS%2016+-blue" alt="iPadOS 16+">
  <img src="https://img.shields.io/badge/platform-iOS%2016+-blue" alt="iOS 16+">
  <img src="https://img.shields.io/badge/Swift-5-orange" alt="Swift 5">
  <img src="https://img.shields.io/badge/engine-QEMU%20%E2%86%92%20WebAssembly-purple" alt="QEMU to WebAssembly">
  <img src="https://img.shields.io/badge/guests-Linux%20%C2%B7%20Android-green" alt="Linux and Android">
</p>

<p align="center">
  <img src="docs/screenshots/ipad-desktop.jpg" alt="Linux desktop with the WebKit browser on iPad" width="300">
  <img src="docs/screenshots/ipad-terminal-python.jpg" alt="Linux terminal running Python on iPad" width="300">
</p>
<p align="center">
  <img src="docs/screenshots/iphone-desktop.jpg" alt="Linux desktop on iPhone" width="190">
  <img src="docs/screenshots/iphone-terminal.jpg" alt="Python in the Linux terminal on iPhone" width="190">
  <img src="docs/screenshots/iphone-boot-menu.jpg" alt="Boot menu on iPhone" width="190">
</p>

<p align="center">
  <a href="#whats-new-in-13">What's new</a> ·
  <a href="#what-it-boots">What it boots</a> ·
  <a href="#performance">Performance</a> ·
  <a href="#feature-highlights">Features</a> ·
  <a href="#building-the-app">Build</a> ·
  <a href="#engineering-notes-the-fun-bugs">Engineering notes</a> ·
  <a href="#privacy">Privacy</a>
</p>

---

## How it works

Bootbox emulates a whole x86-64 PC in software: QEMU's CPU emulator is compiled to WebAssembly
and runs inside a `WKWebView`, so WebKit's own JIT turns guest code into native code. There is
no Hypervisor.framework or JIT entitlement on iOS, and Bootbox needs neither. Every guest
instruction is translated in software, which makes it far slower than a real computer; it's
built for learning Linux, scripting, retro computing and experiments.

```
┌────────────────────────────────────────────────────────────┐
│  iPad / iPhone (iOS)                                       │
│  ┌──────────────────────────────────────────────────────┐  │
│  │ Bootbox.app (Swift)                                  │  │
│  │  HostView ── WKWebView (cross-origin isolated)       │  │
│  │  LocalServer       · in-app HTTP w/ COOP/COEP + gzip │  │
│  │  Iosnet.xcframework · gVisor netstack → real TCP/IP  │  │
│  │  BinaryBridge/Downloader · guest images on demand    │  │
│  │  FileProviderExtension   · guest files in Files.app  │  │
│  │  ┌────────────────────────────────────────────────┐  │  │
│  │  │ web/ — the "firmware" UI (boot menu + UEFI     │  │  │
│  │  │ setup) and the engines:                        │  │  │
│  │  │  · QEMU-Wasm x86-64 (SMP, ACPI, virtio, 9p)    │  │  │
│  │  │  · QEMU-Wasm aarch64 (ARM64: Android)          │  │  │
│  │  │  · v86 (32-bit x86: your own images and ISOs)  │  │  │
│  │  │  · noVNC (Linux desktop + direct Android UI)   │  │  │
│  │  └────────────────────────────────────────────────┘  │  │
│  └──────────────────────────────────────────────────────┘  │
└────────────────────────────────────────────────────────────┘
```

### How a guest's CPU and GPU reach the iPad

![How guest code and guest OpenGL reach the iPad's CPU and GPU](docs/diagrams/wiring.png)

- **CPU (left).** Each piece of guest code is translated once
  ([step by step](#the-translator-step-by-step)). A block first runs in a fast
  interpreter that counts its runs; after 10,000 runs it becomes a small WebAssembly module (up to 8
  blocks joined as a region), which WebKit compiles to ARM64 code. Each guest core is one Web Worker
  thread.
- **Screen (middle).** Guest memory is one shared WebAssembly memory, so the app page reads the
  desktop's pixels straight out of it and draws them on its canvas.
- **GPU (right).** The guest keeps Mesa's OpenGL front end; Bootbox's own driver writes draw commands
  into a memory region the device in QEMU reads directly, and a renderer thread replays them as
  WebGL2 calls, which WebKit runs on Metal. Finished frames go on top of the desktop at the
  window's position.

The diagram's source is [docs/diagrams/wiring.tex](docs/diagrams/wiring.tex) (TikZ); the GPU side is
described in [docs/GPU_BRIDGE.md](docs/GPU_BRIDGE.md).

### The translator, step by step

The numbers are the ones in the CPU column of the diagram above. QEMU 8.2 supplies the instruction decoder and the TCG optimizer (grey). Everything after them is
Bootbox's own (orange): the code generator, the three tiers, how blocks hand over to one another and
how the cache is kept small.

1. **Block lookup.** Each core looks the program counter up in its own 16,384-entry jump cache, then
   in a shared hash table.
2. **Decoder.** On a miss QEMU's front end turns guest instructions into TCG operations, one block at
   a time. Bootbox keeps short forward conditional jumps inside the block and turns `rep movs`/`rep
   stos` into one bulk-copy call.
3. **Optimizer.** QEMU folds constants and removes dead code.
4. **Code generator.** Every block is written in two forms: a compact one for the interpreter, with
   common sequences fused into single operations, and a WebAssembly function body with guest registers
   in locals, the memory-access check inline (on a miss the interpreter does that access and the rest
   of the block), SSE/AVX float math as `f32`/`f64` operations and vector operations as `v128` SIMD.
   Blocks with two or more scalar float operations also keep the SSE registers they use in locals.
5. **Tiers.** A block starts in the fast interpreter, which counts its runs. After 10,000 runs its
   WebAssembly body becomes a module; up to 8 hot blocks that follow one another are then compiled
   together as a region.
6. **Leaving a block.** Direct jumps are chained: on the iPad an ordinary call into the next block, at
   most 32 in a row before the engine's main loop takes over (in a desktop browser a tail call), or a
   branch inside a region. Indirect jumps look the target up in the jump cache in compiled code and call
   a helper only on a miss.
7. **WebKit** compiles each module to ARM64 code, first with its baseline compiler, then with its
   optimizing one. At most 40,000 modules are live; each engine thread asks for a full collection once
   a second so the code of dropped blocks is freed.

---

## What's new in 1.3

1.3 is in TestFlight; the App Store has 1.2.

- **The Linux desktop is there in seconds** (build 33): its image now contains a started desktop, and the app continues
  from that point instead of booting. Side by side on a busy Mac: 7.5 s from the start to the desktop on screen, against
  31 s for a boot. The clock, `/share`, the network, the number of cores and the screen size are set when it continues.
  This needs all processor features, GPU acceleration and 1536 MB of memory, which are the standard settings; with other
  settings Linux boots as before. iPhones have their own image with 896 MB of memory (build 35): 4 s instead of 23 s in
  the iPhone simulator, with up to 4 cores
- **Less memory at the start, in every system** (build 35): the engine asks for all its memory at once instead of letting
  it grow, because iOS fills every added part with zeroes and counts it as used. In the iPhone simulator the highest use
  during a start fell by 200-350 MB in Linux and 190 MB in Android (iOS stops a page that uses 2 GB on an iPhone)
- **CPU-Z's own test loop runs code translated in advance** (Linux Desktop, build 32): the engine can now take compiled
  code from a file in the app instead of translating a block while the program runs. An optimizing compiler has seen
  the whole loop, so the result is much better: side by side on a busy Mac, CPU-Z went from 35.5 to 108.8 on one core
  and from 80.5 to 162.7 on four. **This counts only for code that is in the file, and today that is CPU-Z's test
  loop: other programs run as fast as before, so this score no longer says how fast they run.** A translation is used
  only when every byte of the guest's code matches. The same was tried for graphics (22 glmark2 scenes, the kernel
  and the graphics driver included) and brought nothing, so it is not in the app.
- **Programs start faster in Linux** (Linux Desktop image v29, Linux Terminal image v6): the guest's kernel is built for speed, without its
  internal debug checks and without the workarounds for side channels in real CPUs, which do nothing on an
  emulated one; stack overflow checks and random stack offsets stay. Starting a program takes 42% fewer
  instructions, touching new memory 43%, opening and reading a file 31%. Side by side on the Mac: 300 small programs
  28% less time on the desktop and 37-44% less in the Terminal, the text editor 26%, a Python start with several
  modules 18-22%. CPU-Z and glmark2 do not change. The Terminal download is 16 MB smaller. The setup page's switch
  for the kernel's CPU vulnerability workarounds is gone: neither Linux image contains them any more.
- **Function calls keep their speed in Linux and on your own images:** the list of targets an indirect jump
  remembers can no longer be wiped by a jump that runs once, so a busy function and its callers are compiled
  together every time. A small call test takes about 20% less time than in build 19 (Mac) and no longer varies
  from run to run as much. The shortcut for the last page read, added in build 19, is gone again: programs that
  read from changing places, such as a sort, are a little faster without it. CPU-Z does not change.
- **Memory order between cores is now correct in every 64-bit system:** a program expects other cores to see its
  writes in order (x86), or in order at its barriers (Android's ARM code). The translator did not do this, and the
  build tool's optimizer had removed every memory barrier from the engine, so an ARM device could show them out of
  order. In a test with four cores and 1.6 million lock operations per round, Linux lost 4 to 683 updates and
  Android 11 to 95; now none are lost, and no read is out of order.
  Compiled code, the interpreter and the engine itself have their barriers back. Loops also write the guest's
  registers to memory only where something can read them, which pays for the barriers: sysbench, Python, 7-Zip,
  CPU-Z and Android app starts are level with the build before (Mac).
- **Android's first apps open with about half the processor work:** Android compiles its apps in the background ten
  minutes after a boot. The saved state Android resumes from is about that old, so the compile began a minute into
  every start, while the first apps were opening. The app now cancels it, and ends a clock helper in the image that
  has nothing left to do once the time is set. Opening Settings, Clock and Files after a fresh start: 163-195 s of
  processor time instead of 303-392 s, each app in 20-33 s instead of 28-67 s (Mac under load).
- **Android no longer fills the memory and slows down over time:** one thread of the engine that only sleeps never
  cleaned up after itself, so its garbage grew by 1.8 MB a second, and WebKit kept the machine code of every dropped
  block. After 14 minutes of opening apps the page held 5.2 GB and 360 MB of code, and app starts had gone from
  about 8 s to 14-19 s. Now, after 16 minutes: 2.7 GB, 55 MB, and app starts still take 7-10 s (Mac). Present since build 9; Linux
  was not affected.
- **The network comes back by itself:** the guest had one connection to the app's network service, opened at boot and
  never again. If it was cut, for example because iOS suspended the app in the background, every address lookup
  failed until the next boot. The connection is now replaced when it drops, stops answering, or the app returns from
  the background, and the service itself starts again if it stops. All 64-bit systems and own images; tested on the
  Mac by cutting, freezing and withdrawing the link. The guest's disk had the same weakness: a read that got no answer
  in the background left programs hanging after the return; it is now repeated until it succeeds.
- **More speed on several cores with the default CPU settings:** with AVX on, the emulated CPU promises that aligned
  16-byte accesses are indivisible, and the engine took a lock for each one, also for the plain SSE instructions in
  nearly every program. Only the AVX forms, which are what programs relying on the promise use, still take it.
  Compiled groups of blocks also test for interrupts once per loop instead of once per block. CPU-Z with 4 cores and
  the default features, median of two sets of side-by-side runs: 44.9 instead of 35.1 and 42.9 instead of 31.7; one
  core unchanged (Mac).
  Sorting and function calls take 5-10% less time.
- **Programs that use SSE run up to three times as fast:** each 16-byte load or store called a function of the engine,
  and around every such call compiled code had to put the registers back into memory. They are now one address lookup
  and one 16-byte move in compiled code; accesses with the AVX forms keep the old way where they have to be
  indivisible. CPU-Z, median of ten runs side by side with build 27 (Mac, 4 cores): 46.5 instead of 17.3 with one
  core, 113 instead of 43 with all four. Checked with 94,400 accesses at every alignment, across pages and with
  faults half way, and 300 random SSE routines whose results are the same bit for bit.
- **Linux moves data over the network several times as fast:** the guest's network card and the app's network service
  exchanged packets of 1500 bytes, and each one costs the emulated kernel the same work whatever its size. They now
  carry up to 64 KB. Between the guest and the Mac it runs on: about 100 MB/s down instead of 16, and 54 up instead of
  15. Android and your own images keep 1500.
- **Everything within reach on an iPhone held upright:** the running system's tools and keys take two full rows, the
  picture shrinks to fit when a keyboard opens, the Linux desktop is sized from the real screen area, and UEFI Setup
  shows all its tabs.
- **Tight loops run faster in Linux and on your own images:** inside a loop the guest's registers
  stay in WebAssembly locals, a jump between blocks compiled together no longer reads its link
  from memory, an indirect jump remembers four targets instead of one, and blocks that use the most time
  are compiled again in groups of up to 16. 32-bit divides run without a branch to a second path.
  Six small test programs against build 18 (Mac): number loops about +20%, table lookups +10%, sorting +25-30%,
  memory scans +20%, function calls 1.6 to 2.4 times as fast, float loops about the same. In two side-by-side
  runs sysbench was +22% on one thread and +21% and +36% on four, and a Python loop took about 30% less time.
  CPU-Z does not change.
- **Shorter jumps between compiled blocks:** inside a group of blocks compiled together, a jump forward goes
  straight to its target and skips the target's entry code. It is used in groups where fewer than half of the
  blocks use float registers, because it slowed CPU-Z when used everywhere. sysbench about +11% on one thread
  and +19% on four; Python and 7-Zip about the same, CPU-Z within its normal spread (Mac, side by side).
- **GPU programs wait less** (Linux Desktop image v28): the driver lets several short frames run ahead of the
  display, where it used to stop until the previous frame was on the page, and makes two device accesses per
  frame, not four. glmark2 scenes at 320x240 ran 7-81% faster than with the old driver
  (five scenes, two sessions, old and new side by side).
- **Faster division:** 32- and 64-bit divides run inside the compiled block instead of calling a helper
  (64-bit 7.2 -> 4.0 ns, 32-bit 8.1 -> 5.1 ns). sysbench, which mostly divides, about +35% on one thread and
  +20% on four (measured on a busy Mac). CPU-Z does not change.
- **Programs that use much memory run faster:** the address lookup table grows while a program runs, up to 8192
  entries, not only at a switch between programs. 7-Zip on one thread +12%.
- **Fixed:** dividing the lowest negative number by -1 stopped an emulated core and hung the system. The
  program now gets the divide error a real PC gives.
- **Faster single-core math in Linux and on your own images:** inside a compiled block the scalar SSE
  registers stay in WebAssembly locals instead of going through memory at every operation, in blocks with at
  least two float operations. CPU-Z single-core +22% on the Mac against the same engine without it (four
  runs each, side by side); multi-core about the same. Results are bit-identical (300 random SSE routines).
- **Cheaper switches between programs:** a switch clears only the address lookups the last program added and
  leaves the kernel's in place. Opening the first programs after a start takes 16% fewer host cycles.
- **Files move by themselves:** Files app › Bootbox › **Shared** is one folder for the iPad, Linux (`~/Shared`)
  and Android (Download), kept in step while a system runs. What you make in Linux's home folder or in
  Android's Pictures, Camera, Documents, Movies and Music is saved there too (`Shared/Linux`,
  `Shared/Android`) and is put back the next time that system starts - a guest's own disk is not kept. The
  **Files** button under the guest's screen adds files from the iPad, shows what is saved and installs APKs.
  A deletion never spreads to the other side; a file changed on both sides is kept twice. Not copied into
  Linux: files over 128 MB; into Android: over 256 MB (iPhone 64 MB).
- **Linux can create files in the shared folder:** the engine answered "no such file" with a number Linux does
  not know, so every new file or folder there failed.
- **No more freezes during a memory clean-up:** a guest, Android most of all, could stop for good after
  some minutes of use. A thread that fell asleep in the middle of WebKit's garbage collection kept the
  collector's helpers, and a thread asking for a collection waited for them for ever. Every sleep in the
  engine now wakes up ten times a second and lets a pending collection go on.
- **Android on iPhone:** iOS ends a web page at 2 GB on every iPhone, however much memory the phone has, and
  Android went past that after a few apps. iPhones now get their own image (768 MB of guest memory instead of
  1 GB) and keep fewer compiled blocks: about 1.7 GB at most in ten minutes of opening every app and web
  pages (iPad simulator), where it used to pass 2 GB. The engine's speed settings are the same.
- **Less memory for guest disks on every device:** written data is kept in 64 KB pieces instead of 1 MB, the
  disk is read 256 KB at a time, and the kernel file is no longer held in memory.
- **Android needs about 265 MB less memory** (home screen: 2,135 → 1,870 MB, measured in the iPad
  simulator). Its saved state lists 394 MB of empty pages; the engine read each of them to see that it was
  empty, and WebKit commits memory on a read. They are skipped now.
- **Smaller memory peaks:** the engine started up to 64 disk threads, each a web worker with its own copy of
  the engine's glue. Four do the same work. Opening Android's browser peaks at about 2,360 MB instead of 2,610 MB.
- **Linux (Desktop) always shows its taskbar and terminal** (image v27): the window manager could sleep on the
  first windows' requests, leaving only the wallpaper until a tap.
- **Less compiling:** a core sends each block it compiles to all other cores, which keep it for ten
  minutes and use it before compiling it themselves. A guest that moves its programs between cores
  compiles about half as much. Benchmark scores are the same as in 1.2.

## What's new in 1.2

- **Faster multi-core:** WebKit compiles a WebAssembly atomic load to a locked read-modify-write, so
  eight guest cores queued behind reads that never needed a lock. The hot reads are plain loads now:
  sysbench with 8 threads 850 → 2,212 events/s, CPU-Z multi-core 36 → 61–67 on the Mac.
- **Faster single-core:** short forward jumps stay inside one compiled block (sysbench +30% under
  WebKit), an indirect jump (a return, a call through a table) finds its target in compiled code
  instead of calling a helper (a Python workload takes 7% fewer host cycles), and the interpreter that
  runs code before it is compiled does the commonest instruction sequences in one step (desktop
  programs start 15% faster).
- **Faster 3D:** the Linux desktop's GPU driver no longer waits on the display server or the GPU
  every frame and reuses its buffers; glmark2 on an iPad Air (M3) went from 244 to 5,129. Vertex-shader
  textures and face culling into textures work, so more scenes draw correctly.
  See [The GPU bridge](#the-gpu-bridge).
- **Your own CD and disk images as a multi-core PC:** UEFI Setup › Advanced › **CPU Cores – Your
  Images** (2–8) runs an imported `.iso`/`.img` on the 64-bit engine as a standard PC (VGA, IDE,
  1 GB RAM), with the image read on demand. With 1 core they run on the 32-bit engine as before.
- **A download screen** with speed, time left, the steps, **Cancel** and **Try again**; the boot menu
  shows each system's whole description and the free space.
- **Android image v15:** typing from the keyboard works again, a **Web** browser is in the guest, and
  the clock and the default route are set by a service in the guest.
- **Linux Desktop images v23–v26:** the GPU driver work above, a CPU-Z window that opens sooner, and
  one Web browser entry (the guest's own browser).
- **iPhone:** the upright Linux desktop fills the screen; UEFI Setup's header and footer no longer
  overlap.
- Guest images are listed in a hosted index, so new Linux and Android images arrive without an app
  update.

## What's new in 1.1

- **A redesigned UEFI Setup:** touch-sized controls, real version and device information, only
  settings that do something: CPU cores, instruction set, guest RAM, the engine's interpreter and
  compile threshold, the engine's crash-fallback level (with a reset), the Linux kernel's
  vulnerability mitigations and extra kernel parameters, default system, auto-boot, boot order,
  network and background running; a **Storage** tab that lists and deletes downloaded images, your
  files and saved states; and a **Tools** tab with the Files-app diagnostics. **Quick Setup** on its
  first tab: one tap to the recommended settings (this iPad's performance cores, every instruction,
  the fast engine), the main controls, an unsaved-changes marker and **Save & Boot**. The emulator
  toolbar has a matching dark theme.
- **Easier to start:** the boot menu shows which systems are downloaded (**READY**) or how big the
  download is, the selected system's settings with a **Change** shortcut, and boots with a second tap
  on the selected system. The Linux desktop and Android show a **start-up card** with the real steps
  (engine → kernel → system → desktop, or the saved-state load) instead of a black screen. The
  power-on splash is shorter.
- **More in the Files app:** besides your own files and folders (sub-folders now work), the Bootbox
  location has **System Images** (the downloaded guest images; delete one to free space),
  **Saved States** and **Logs**.
- **An on-screen PC keyboard** (the **Keys** button) with F1–F12, Esc, Tab, arrows and
  Ctrl/Alt/Shift/Win, for every system.
- **Every x86 instruction set at once** for the 64-bit Linux systems, by default: SSE4.1/4.2, POPCNT,
  AVX, AVX2, FMA, F16C, BMI1/2, LZCNT, MOVBE, AES-NI, PCLMULQDQ, SHA-NI, ADX and RDSEED, so one session
  runs programs built for any of them, at the same speed as plain SSE3: AVX's 16-byte atomic accesses
  no longer queue every core behind one lock (CPU-Z multi-core with AVX on: 11.8 → 40 on the Mac), and
  AVX float math runs as WebAssembly SIMD. UEFI Setup → Advanced → Instruction Set → Custom picks
  each extension on its own.
- **A faster engine:** `rep movs`/`rep stos` copies run in bulk, and SSE integer shuffles, packs and
  multiplies run as WebAssembly SIMD. See [Performance](#performance).
- **Android:** the fast interpreter (app launches 1.5–3× faster), a **▤ Shell** button that opens a
  root Android terminal, and a display that keeps reconnecting instead of freezing on its last frame.
- The Terminal's GPU benchmark warms the shader cache first, so it measures drawing, not compiling.
- **Linux Desktop image v16:** closing the Linux browser (✕ or its last tab) quits it instead of
  leaving ~220 MB of WebKit processes running; the pre-started browser's first page draws; the
  Benchmarks hub stops re-rendering every 4 s; the desktop GPU benchmark also warms up first.
- The CPU-Z test and the cores menu show how many cores the guest is really running with, and a new
  core count says "on reboot" until the system restarts.

---

## What it boots

| System | Arch | Cores | Highlights | Download |
|---|---|---|---|---|
| **Linux (Desktop)** | x86-64 | **1–8 (default 2)** | Openbox + tint2 desktop · **WebKit web browser** · PCManFM · terminal · Python 3.12 · **Benchmarks hub** (CPU-Z, 7-Zip, sysbench, glmark2, web) | ~410 MB, once |
| **Linux (Terminal)** | x86-64 | **1–8 (default 2)** | Alpine · Python 3.12 + pip · real internet · file browser · `mc` · **wine-staging 11.5, esync on by default, warm prefix** | ~294 MB, once |
| **Android 12 AOSP** | **ARM64** | 4 | Full Android framework + ART (arm64-v8a, so apps with ARM-only code run) · drawn on the device's GPU · direct multi-touch · Lawnchair home · **web browser** (tabs, address / search bar) · **▤ Shell** (root terminal) · internet · resumes from a home-screen snapshot in seconds · writable `/data` | ~1 GB, once |
| **Your own images** | i686 (v86), or x86-64 PC with 2–8 cores | **1–8 (default 1)** | Import `.iso`/`.img` (for example your own Windows install media) via the Files app; with 1 core, paired save-states resume in ~1 s; with 2–8 cores (UEFI Setup › Advanced) the image runs as a multi-core PC on the 64-bit engine | — |

The **app itself is ~68 MB.** Guest images are **not bundled** — each system downloads
once from GitHub Releases and is cached (delete it in the Files app › Bootbox › System Images, or
UEFI Setup › Storage, to reclaim space). The
64-bit engines (x86-64 for Linux, ARM64 for Android) ship inside the app; the multi-hundred-MB
guest images are fetched on demand.

---

## Performance

Measured with 1.2 (the same code as TestFlight 1.3 builds 6–8), Linux Desktop guest with 8 cores,
in WebKit, the engine the iPad runs. Scores move with heat and with what else the device is doing:
the same iPad scored 11.4 / 40.1 in CPU-Z right after a GPU run.

| Benchmark | iPad Air (M3), 19 December 2026 | Apple M4 Mac, 21 December 2026 |
|---|---|---|
| CPU-Z, single / multi thread | **13.5 / 67.3** | **18–20 / 75–82** |
| sysbench CPU, 1 / 8 threads | – | **600–610 / 2,880–3,100** events/s |
| GPU: glmark2 on the Bootbox GPU bridge | **5,129** | **4,900–7,800** |
| Android 12 (ARM64) CoreMark, 1 copy / 4 copies | – | **3,200–3,400 / 9,700–11,200** |

The same iPad Air over the releases:

| Build | CPU-Z single / multi | glmark2 |
|---|---|---|
| 1.1 (build 31) | 8.5 / 22.0 | 199 |
| 1.1 (build 39) | 9.8 / 31.8 | 244 |
| 1.2 (build 1) | 10.1 / 31.7 | 5,650 |
| 1.2 (build 7) | 13.5 / 67.3 | 5,129 |

The scores hold over ten passes in a row; before build 41 they fell to a tenth after about 12 minutes.

### The GPU bridge

Guest OpenGL is drawn by the device's own GPU. The bridge is Bootbox's own code, App Store safe
(no JIT, public WebKit APIs only), with no virglrenderer and no virgl protocol:

```
guest app (OpenGL 2.1 / GLES 2)
  → Mesa GL front end (unchanged)
  → bbgpu Gallium driver in the guest      shaders become GLSL ES 3.00 once, in the guest
  → command ring + data heap in a PCI BAR  mapped from user space: no kernel driver
  → bbgpu device in the QEMU engine
  → renderer on WebGL2 (its own thread, OffscreenCanvas)
  → WebKit WebGL2 → Metal → GPU
```

- **Only what WebGL2 really does is reported** to the guest (OpenGL 2.1, GLES 2.0–3.0 class);
  nothing is emulated on the host. glmark2 shows the renderer as `Bootbox GPU (WebGL2)`.
- **Frames go straight to the screen.** A GL window is not read back into the guest: the renderer
  hands each finished frame to the page, which draws it where the window is on the desktop, so
  menus and windows on top stay correct.
- **Frame hand-off does not block the app:** at most two frames are in flight, a newer one replaces
  a waiting one.
- **No waits per frame** (Desktop image v23). The guest used to ask the X server three times per
  frame where and how big its window is, and wait for the GPU to finish before starting the next
  frame; one such question costs about a fifth of a simple frame on the emulated CPU. Position and
  size are now asked every 100 ms and one frame stays in flight: glmark2 on the same Mac went from
  225–235 to 1927 with the Mac busy, about 8200 with it idle.
- **Buffer memory is reused** (Desktop image v24). Programs that draw from vertex arrays in their
  own memory made the driver allocate a fresh 1 MB buffer every couple of frames, and each fresh
  buffer cost about 250 page faults in the guest kernel (70% of the frame). Freed buffers are now
  kept for the next one of the same size: glmark2 `build:use-vbo=false` went from 139 to about
  1800 frames per second. Installed images get v24 as an update on the boot menu.
- **Textures in vertex shaders** (Desktop image v26). Of the 16 texture units, 12 go to the fragment
  shader and 4 to the vertex shader, so programs that shape geometry from a texture run (glmark2's
  terrain scene). Drawing into a texture with face culling on used to cull every face; that is
  fixed in the engine.
- **Fallback:** without WebGL2 the guest uses Mesa's software renderer (llvmpipe), where every
  pixel is drawn by the emulated CPU.

Design and protocol: [docs/GPU_BRIDGE.md](docs/GPU_BRIDGE.md).

### Translation overhead

Guest speed as a share of native speed, all on the same Apple M4 Mac (guest in WebKit, 8 cores).
7-Zip was run natively on that Mac with the guest's own command (`7zz b 1 -md16`); the Mac was
busy during both runs. CPU-Z cannot run natively on a Mac, so its baseline is the typical
700–900 a modern core scores, an estimate.

| What | Guest | Native on the Mac | Share of native |
|---|---|---|---|
| CPU, integer: 7-Zip, 1 thread | 422 MIPS | 5,265–6,655 MIPS | **6–8%** |
| CPU, integer: 7-Zip, 8 threads | 1,992 MIPS | 22,841 MIPS | **about 9%** |
| CPU, floating point: CPU-Z single thread | 15–18 | 700–900 (estimate) | **about 2%** |
| WebAssembly engine against native QEMU | 15–18 | 15–22 | **85–90%** |
| Android (ARM64 guest) against native QEMU | – | – | **about 22%** |
| GPU: glmark2 score, frames issued without waiting | 2,884–3,457 | 36,602–43,690 | **about 8%** |
| GPU: typical scene (median of 32 scenes), same mode | – | – | **about 14%** |
| GPU: scenes limited by shading (blinn-phong, phong, high-poly bump) | – | – | **62–71%** |
| GPU: terrain (vertex texture fetch) / refract | 61–64 / 252–294 FPS | 195–273 / 660–783 FPS | **27% / 39%** |
| GPU: scenes that send new data every frame (buffer, ideas, desktop) | – | – | **1–12%** |

So 91–98% of CPU speed is lost to translating x86 instructions, and only 10–15% of what is left is
lost to running inside WebKit.

The GPU rows are glmark2 2023.01 at 320x240, the whole default suite, run inside Bootbox (WebKit,
Desktop image v26) and natively on the same Mac (the same glmark2 source built for macOS OpenGL),
two rounds each on a busy Mac (12 December 2026). The drawing itself is native: where the GPU's
shading sets the pace Bootbox reaches about two thirds of the Mac. The host's drawing is made to keep up
with the guest every 8 ms, so frames the host has not yet drawn are not counted. The overhead is a fixed cost of about 0.1 ms per
frame, plus the emulated CPU's time for every draw call and every buffer the guest uploads, so
trivial frames top out near 10,000 a second where the Mac issues 30,000 to 200,000.

The comparison only works without a wait at the end of each frame (`--frame-end none`). With the
wait, macOS's own OpenGL takes 1.2–1.8 ms per frame and scores 245–773, below Bootbox's 894–2,543
in the same modes; that measures macOS's wait, not the bridge. Not covered: the shadow scene, which
does not run on macOS.

### How the CPU side got here

For scale: a modern native CPU core scores roughly 700–900 in CPU-Z single-thread, so the emulated PC
runs at a few percent of native. Native QEMU on the same Mac, emulating the same guest without
WebAssembly, scores 15–22 single-thread, so most of the remaining gap is QEMU's x86 translator rather
than the WebAssembly layer. What made the difference, build by build:

- **Compiled blocks no longer wait for the garbage collector** (Build 85). Evicted block instances
  stayed counted against the live-instance cap until JavaScript's GC ran, so big guests quietly ran
  fully interpreted. CPU-Z ×18.
- **Registers in wasm locals, SSE float ops as native wasm, chained blocks** (Builds 86–93).
- **Compile threshold 10,000 on iPad** (Build 99). WebKit pays a costly module compile per block,
  so first-run code (opening apps and menus, booting) got 2–4× faster.
- **Lazy wasm modules** (Build 107). Every translated block stored a wasm module, so the 256 MB
  translation cache filled and flushed every ~8 s. A block now gets its module only once it's hot:
  CPU-Z +16% single / +32% multi; Android app launches ~30% faster.
- **16-byte atomics without stopping the world** (Build 108). Every guest kernel allocation used to
  freeze all vCPUs.
- **No longjmp per run of blocks that touch a device** (Build 109): sticky block splits at mid-block
  MMIO; APIC recompiles fell from 541,738 to 13 per CPU-Z run.
- **WebKit-only hot spots** (Builds 110–111), found by sampling WebKit itself: wasm table growth
  one slot at a time, `performance` lookups, and a 43 KB call switch WebKit's optimizing compiler
  chewed on for seconds during every boot.
- **Fast interpreter by default** (Build 112). A compact interpreter loop WebKit can fully
  optimize; the classic one sometimes stayed slow (2 of 3 test runs were 3–4× slower).
- **Leaner inlined SSE float ops** (1.1): one NaN test on the result instead of on each input, and no
  upper-lane copy when the destination is also the source.
- **Bulk string copies** (1.1): `rep movs`/`rep stos` used to cost one block run per iteration
  ([note 11](#engineering-notes-the-fun-bugs)).
- **SSE integer ops as WebAssembly SIMD, no register save/reload around SSE helpers** (1.1):
  CPU-Z single-thread about +10% ([note 12](#engineering-notes-the-fun-bugs)).
- **Android on the fast interpreter** (1.1). Android was the one guest still on the classic loop;
  with the fast one and the lock-free guest clock, apps open about twice as fast.
- **Lighter memory accesses, and hot blocks compiled together as regions** (1.1, build 37). An access
  that misses the fast address lookup hands the rest of its block to the interpreter, so the common
  path in compiled code carries no resume bookkeeping. CPU-Z 12.8 → 15.6 under WebKit, Android
  CoreMark +27%.
- **No more drop to a tenth of the speed after about 12 minutes** (1.1, build 41). WebKit keeps
  compiled code in a 512 MB pool and frees the code of dropped blocks only on a full collection,
  which a busy guest never triggered. Every engine thread now asks for one once a second; the pool
  stays near 90 MB instead of filling.
- **Plain loads for hot atomic reads** (1.2). WebKit turns a WebAssembly `atomic.load` into a locked
  read-modify-write; reads on every block entry made eight cores take turns. sysbench 8 threads
  850 → 2,212 events/s.
- **Bigger blocks** (1.2): a short forward conditional jump stays inside the block instead of ending
  it. sysbench +30%, CPU-Z +3–6% under WebKit.
- **Interpreter fusion** (1.2): the interpreter that runs a block before it is hot does
  compare+branch, constant+add, constant+store and load/add/store sequences in one dispatch.
  Desktop program launches 15% faster.
- **Indirect jumps answered in compiled code** (1.2): the jump-cache lookup for a return or a call
  through a table is emitted inline and the helper runs only on a miss. A Python workload takes 7%
  fewer host cycles; CPU-Z and glmark2 are unchanged.

---

## Feature highlights

### A Linux desktop with a real browser
The Desktop system boots straight to an **Openbox** desktop with a **tint2** taskbar: tap **Apps**
(bottom left) or right-click / long-press the desktop for programs. It comes with a terminal, the
**PCManFM** file manager, a text editor, Python 3.12, a system monitor and **bbweb**, a WebKitGTK
browser tuned for emulation (one web process, the mimalloc allocator, an ad blocker, Lite and Fast
page modes). bbweb runs real sites such as Wikipedia, DuckDuckGo and GitHub inside the emulated PC.
Its **Web** icon can also hand a page to the device's own browser, which is far faster, with a
**Back to Linux** button.

A **Benchmarks hub** runs CPU-Z (the real Windows program, under Wine), 7-Zip, sysbench, glmark2 and
a web benchmark, singly or with **Run all**, and keeps a history you can screenshot.

### Real multi-core (x86-64, up to 8 cores) — and it *actually* parallelizes
The x86-64 console guest boots **dual-core by default** (`nproc` = 2) and scales to **8**.
This is genuine parallelism, not a cosmetic core count: each vCPU is its own WebAssembly
worker running MTTCG, and a direct measurement (four CPU spinners for 8 s wall-clock,
integrating `/proc/stat`) shows the guest accruing **~4 cores' worth of CPU-time at
`-smp 4`** — i.e. ~4× throughput on parallel work (builds, `numpy`, compiles). A busy
program no longer freezes the shell.

Pick the count in the emulator toolbar (also in UEFI Setup → Advanced). Because a live
WebAssembly engine **cannot be re-instantiated in place** (its pthread workers and shared
memory are one-shot), changing cores or RAM **cleanly reloads the page and auto-resumes the
guest** with the new setting — so the selector always takes effect (an earlier build could
get "stuck" at the first boot's core count). More cores run genuinely faster **and hotter**
under load, since each core is a full software-emulated CPU — the selector is an honest
speed/heat knob: **1 = coolest, 2 = balanced, 4–8 for heavy parallel compute.**

### Cooling: three independent wins
Every guest instruction is software-translated by WebKit's WASM JIT — there's no
Hypervisor.framework on iOS, so the translation *is* the heat. Bootbox attacks it three ways:

1. **Idle busy-poll → futex sleep (engine).** Emscripten's `poll()` returns immediately
   regardless of timeout, so QEMU's `qemu_poll_ns()` degenerated into a busy-spin — **~1.2
   host cores at an idle shell prompt.** The patched engine polls non-blocking and sleeps
   the *remaining* timeout on a real zero-CPU futex in adaptive 1→8 ms slices. Idle host CPU
   **~120% → ~32%**, and boot/parallel workloads got *faster* (the spin had been starving
   the vCPU threads).
2. **Tickless guest kernels.** The guest kernels are built `NO_HZ_IDLE` + `HIGH_RES_TIMERS`,
   so an idle CPU stops taking the 100 Hz scheduler tick — under emulation each avoided tick
   is an emulated LAPIC IRQ + TB execution + a worker wake-up saved. Combined with the futex
   engine, **idle drops to ~3–6% host CPU.**
3. **Stripped engine binaries (`-g`).** The shipped engines were compiled with `-g`, which
   embedded full DWARF debug info — that was the *bulk* of the binary. Dropping it for
   release cut **x86-64 41.2 MB → 11.4 MB** and **aarch64 55.7 MB → 15.5 MB (−72%)** with
   byte-identical codegen (same `-O3`) — so zero runtime-speed cost, just far less to fetch,
   parse, instantiate and keep resident (~30 MB less memory per engine), and lower WebKit JIT
   pressure. Cooler startup, cooler idle, a smaller app.

Under *sustained* heavy load, heat is `N_cores × cost-per-instruction × duty-cycle` — you
can't make an emulated instruction cheap, so the honest levers are fewer cores / less
duty-cycle (hence the cores knob above). The three wins here cut everything *around* the
core emulation: idle, startup, memory, and the engine tax.

### Full Android 12 on iPadOS

The Android option is a real **ARM64 (arm64-v8a) AOSP userspace**, the same architecture as phones,
so apps that ship only ARM native code install and run. Android init, Binder/HwBinder/VndBinder,
ART, Package Manager, System UI and the Lawnchair home screen all run inside a full-system
QEMU-Wasm virtual machine: the aarch64 build of the Bootbox engine, with 4 cores and 1024 MB of
RAM. There is no container runtime in the guest: a small initramfs prepares the devices and
starts Android's own `init`. The system is a read-only SquashFS, and a real ext4 virtio userdata
disk gives `/data` the security xattrs Android requires.

- **Drawn on the device's GPU.** SurfaceFlinger and every app render through the
  [Bootbox GPU bridge](#the-gpu-bridge) (Mesa in the guest, WebGL2 in the page) instead of a
  software renderer on the emulated CPU.
- **Direct touch.** Finger events go straight to a virtio multi-touch screen in the guest, with
  on-screen Back / Home / Recents buttons and a dot that shows where a touch landed.
- **Internet and the right time** are set up when Android resumes (image v15: by a small service
  in the guest that reads the time the app wrote into the pack share); developer options are enabled.
- **Web browser** (image v15, `ubuntu-build/android-arm/web/`): Android's own WebView behind a plain
  toolbar: back, forward, reload, home, an address / search bar and tabs, the same shape as the Linux
  desktop's browser. Pages are fetched and drawn inside the guest.
- **Typing.** ⌨ Keyboard (or a hardware keyboard) types into the focused Android field. Up to image
  v14 the guest's key table followed the alphabet instead of the keyboard rows, so most letters came
  out wrong (`e` typed `g`); fixed in v15.
- **Resumes instead of booting.** A cold boot under WebAssembly takes many minutes, so the image
  carries a **snapshot taken at the home screen** (captured on four cores) and resumes from it in
  seconds. Compressed memory (zram) keeps more apps alive in the fixed RAM.
- **▤ Shell** opens a root Android shell beside the screen: the app speaks adb's wire protocol
  (`vendor/qemu/adbshell.js`) to the guest's `adbd` through the in-app network stack, so
  `am start -n com.android.settings/.Settings`, `pm list packages` or `logcat` stay responsive
  while Android is busy.

This is **AOSP**, so Google Play, Google Mobile Services and Play certification are not
included. The guest is software-emulated because Apple exposes Hypervisor.framework and
Virtualization.framework on macOS, not iPadOS: there is no native ARM execution, every guest
instruction is translated to WebAssembly, so it suits trying apps rather than graphics-heavy
games. The image downloads once (about 1 GB) and stays outside the app bundle.

### Python that actually works
- `pip install` is backed by **uv** (a static Rust resolver — no slow Python import tree)
- ~24 common pure-Python packages **pre-installed** (`flask`, `requests`, `jinja2`, …)
- **10-minute download timeouts** baked in — large wheels (scipy is 35 MB) download fine
  over the emulated NIC
- **`pip install numpy` just works**: a baked-in constraints file resolves to the
  NumPy 1.x line, whose wheels do *runtime* CPU-feature dispatch. (NumPy 2.x wheels need
  x86-64-v2, which the default emulated CPU doesn't advertise; see engineering note 6.)
  scipy/pandas/matplotlib/pillow ship Alpine (musllinux) wheels; for scikit-learn use
  `apk add py3-scikit-learn`.
- Common TUI/file tools are pre-installed (`ncdu`, `htop`, `tree`, `tmux`, `nano`, `less`).

### A built-in file browser + iPad ↔ guest transfers
The 64-bit console has a **📁 Files tab** — an iOS-Files-style, point-and-tap browser of the
live guest filesystem (it drives `ls`/`cat`/`cp`/`rm` over the serial pty, no extra daemon).
Browse folders, view text files, **⬇ save a guest file to the iPad** (Files app → Bootbox),
**⬆ copy an iPad file into the guest** (via a shared 9p folder), and delete. Hidden dotfiles
are shown. The first listing right after boot is slow only because the emulated CPU is still
finishing boot; once settled a listing is **<0.5 s**.

### Windows programs
Classic Windows boots in **v86** from install media and disk images you supply (an imported
Windows 9x disk gets 256 MB of RAM automatically). 32-bit `.exe` run in **BoxedWine**
(import an `.exe` → Compatibility Center → 🍷 Run with Wine → the window renders via noVNC).

**Wine in the 64-bit guest (experimental, v2):** the first attempt (Wine 9.0) deadlocked on-device
on `RtlpWaitForCriticalSection` — the loader lock — even with the device services disabled. Two
root causes were identified and both are attacked in the current build:

1. **Engine:** `qemu64` advertises CX16, so Windows/Wine x64 code uses `lock cmpxchg16b` for its
   lock-free SLISTs (loader queues, heap lookasides) — and the Linux kernel's SLUB allocator uses
   it on every alloc/free. wasm32 has no 128-bit atomics, so each one used to freeze **all** vCPUs
   (a stop-the-world exclusive section). The engine now emulates 16-byte CAS behind a host spinlock
   (with hardware-faithful CAS-read semantics), speeding up *every* x64 guest, not just Wine
   (`winetest cx16` in the console measures it).
2. **Wine:** upgraded to **wine-staging 11.5** (two major loader rewrites past 9.0) with **esync**
   (`WINEESYNC=1`) — sync objects become kernel eventfds, bypassing the wineserver round-trips the
   old deadlock lived in.

Run `winetest` in the console: it runs the cx16 probe, then `winemine` under esync, then
plain — with full `WINEDEBUG` logs in `/root/winetest-*.log`. A pass leaves the window visible in
the 🖥️ GUI tab. (The GUI pipeline itself was never the problem — X apps render fine via Xvnc→noVNC.)
For production Windows software today, still prefer **v86 (your own Windows image)** or **BoxedWine
(32-bit `.exe`)**; for Python tools, run them natively in the Linux guest.

### Your files, in the Files app
An **iSH-style File Provider** exposes the Bootbox folder in the iOS Files app — drop
`.img`/`.iso`/`.exe` files in, pull guest exports out, organize them in folders. Three folders
show what Bootbox keeps for itself: **System Images** (downloaded guest images; open or delete),
**Saved States** (saved VM progress) and **Logs** (the app log and the Files-extension log). It deliberately uses the classic
(non-replicated) `NSFileProviderExtension`: the modern replicated API runs iOS's cloud-sync
engine, which permanently shows *"Syncing Paused"* for a purely-local provider. Materialized
files are hard links — zero copies even for multi-GB disk images.

### Real internet, no proxies
`Iosnet.xcframework` embeds a **gVisor userspace TCP/IP stack** (from container2wasm's
`c2w-net`): the guest's virtio NIC frames travel over a local WebSocket into native
sockets. `pip`, `apk`, `wget`, DNS — everything works, fully on-device. The same stack carries the
Linux desktop's and Android's screens to noVNC and, since 1.1, the adb connection behind Android's
▤ Shell. Its Go source is in [`Frameworks/Iosnet-src/`](Frameworks/Iosnet-src/).

### A boot experience, not a settings screen
GRUB-style **boot menu** with per-system notes → a tabbed **UEFI Setup**
(CPU cores / instruction set / RAM / engine / kernel options / default system / auto-boot / boot
order / network / background settings, a Storage manager and Tools) →
serial console on the left, GUI on the right. The terminal fills its pane, taps focus it,
keyboard routing follows your last tap, and full-screen TUIs (`ncdu`, `mc`, `vi`) get the
right arrow-key sequences (application-cursor mode). The **Keys** button (1.1) adds an on-screen PC
keyboard for the keys an iPad lacks. A 🔧 File-Sync diagnostics panel is in UEFI Setup › Tools.

---

## Repository layout

```
Bootbox.xcodeproj/          Xcode project (app + FileProvider extension targets)
Bootbox/                    Swift host app
  HostView.swift              WKWebView shell (cross-origin isolated)
  LocalServer.swift           in-app HTTP server: COOP/COEP headers, gzip-on-the-fly,
                              size-tagged download cache for guest images
  BackgroundKeepAlive.swift   a short background task (~30 s) when you switch apps, then
                              iOS suspends and the guest resumes on return
  Bridge/                     native bridges: Downloader, BinaryBridge (import/gunzip),
                              DomainRegistrar (File Provider), System/Media/Clipboard…
  web/                        the whole "firmware" UI + engines (served by LocalServer)
    js/boot.js                  power-on → POST → boot manager (+ reboot-to-apply resume)
    js/apps/biosmenu.js         boot menu + UEFI setup
    js/apps/emulator.js         guest orchestration, toolbar (RAM/cores), download-on-demand
    vendor/qemu/                QEMU-Wasm glue: run.js (boot, RAM/-smp overrides, noVNC
                                pre-warm), panel.js (terminal/GUI/Files panes),
                                adbshell.js (adb client for Android's ▤ Shell)
    vendor/qemu-aload/          x86-64 engine (patched QEMU-Wasm, -g-stripped) + loader
    vendor/qemu-aarch64/        ARM64 engine (Android)
    vendor/qemu-desktop/        desktop-guest loader (shares the x86-64 engine binary)
    vendor/qemu-android/        Android guest QEMU arguments (runs on the ARM64 engine)
    vendor/v86/                 v86 (32-bit x86 in wasm)
    vendor/novnc/               noVNC (guest GUI)
FileProvider/               Files-app integration (classic NSFileProviderExtension)
Frameworks/Iosnet.xcframework   gVisor netstack (Go, via gomobile)
Frameworks/Iosnet-src/      its Go source (WebSocket endpoints for the NIC, VNC and adb)
engine/                     the x86-64 engine's source (QEMU-Wasm, GPL-2.0) + build recipe
ubuntu-build/               Dockerfiles for the guest rootfs images (see below)
docs/                       App Store review checklist, privacy policy, screenshots, icon,
                            and historical design docs (the MiniOS web-shell era)
tools/, build.sh            misc build helpers
```

---

## Building the app

Requirements: Xcode 26.4 or newer (releases are built with Xcode 27.1), an Apple developer team for
device installs. The app runs on iPadOS / iOS 16 and later. It sizes guest RAM to what the device
lets a page use, and Android needs about 2.4 GB of it, so newer devices with more RAM run it best.

```bash
open Bootbox.xcodeproj          # build & run the "Bootbox" scheme on an iPad or iPhone
```

CLI (unsigned build):

```bash
xcodebuild -project Bootbox.xcodeproj -scheme Bootbox -configuration Release \
  -destination 'generic/platform=iOS' build CODE_SIGNING_ALLOWED=NO
```

> **Speed note:** WKWebView JITs WebAssembly under normal App Store rules, so emulation is
> fast without sideloading; the in-app benchmark badge shows your device's tier.

---

## Rebuilding the guest images

Guest rootfs/kernel/engine packs are produced by
[container2wasm](https://github.com/container2wasm/container2wasm) from ordinary Docker
images. The Dockerfiles live in `ubuntu-build/`:

| Dockerfile | Produces | Used by |
|---|---|---|
| `Dockerfile.base` → `Dockerfile.pw` | Alpine + Python 3.12 + pip/uv + Wine + Xvnc + TUI tools (+ constraints, timeouts) | x86-64 console guest |
| `Dockerfile.desktop` | Alpine + Openbox/tint2 desktop + WebKitGTK browser (`bbweb`) + benchmarks | x86-64 desktop guest |
| `Dockerfile.arm64` | aarch64 Alpine + Python | ARM64 guest |
| `android-arm/` + `android-gpu/` + `Dockerfile.android-vnc-arm64` | Android 12 ARM64: kernel config, initramfs, GPU overlay, display bridge, snapshot capture | Android guest |

The Android image is assembled without container2wasm: a Linux 6.1 arm64 kernel, the ReDroid
arm64 userspace as a SquashFS root, Mesa with the Bootbox GPU driver, and a warm snapshot captured
with native QEMU. The recipe is in
[`ubuntu-build/android-arm/README.md`](ubuntu-build/android-arm/README.md) and
[`ubuntu-build/android-gpu/README.md`](ubuntu-build/android-gpu/README.md). (`Dockerfile.android64`
and `README.android64.md` describe the earlier x86-64 Android guest.)

Two small public forks carry the fixes that make multi-core, low-power and small binaries
possible (single-purpose branches over the upstream pins — diff them to see exactly what
changed):

- **[yu314-coder/container2wasm](https://github.com/yu314-coder/container2wasm)**, branch
  `lowpower` — (a) enables `CONFIG_ACPI` in the guest kernel so CPU discovery uses QEMU's
  MADT table (SMP), (b) builds the kernel tickless (`NO_HZ_IDLE` + `HIGH_RES_TIMERS`), and
  (c) drops `-g` from the QEMU/emscripten build flags for a release-size engine.
- **[yu314-coder/qemu-wasm](https://github.com/yu314-coder/qemu-wasm)**, branch
  `idle-sleep` — replaces the event-loop busy-poll with adaptive futex sleeps. (The guest images
  are built with this branch; the engine the app itself runs is newer and lives in
  [`engine/`](engine/), see below.)

**The engine source is in this repository:** [`engine/qemu-wasm/`](engine/qemu-wasm/) is the
QEMU-Wasm tree the App Store build's x86-64 engine is compiled from, plus one later experiment
(cross-vCPU module sharing, off by default), with [`engine/Dockerfile.engine`](engine/Dockerfile.engine)
as its build recipe. How to build it and
what changed is in [`engine/README.md`](engine/README.md).

Example (x86-64 console pack) — note `--dockerfile` selects the fork's `-g`-stripped build
recipe instead of `c2w`'s embedded default:

```bash
docker buildx build --platform linux/amd64 -t alpine-pw:latest \
  -f ubuntu-build/Dockerfile.pw ubuntu-build
c2w --to-js \
  --dockerfile /path/to/container2wasm-fork/Dockerfile \
  --build-arg SOURCE_REPO=https://github.com/yu314-coder/container2wasm \
  --build-arg SOURCE_REPO_VERSION=lowpower \
  --build-arg QEMU_REPO=https://github.com/yu314-coder/qemu-wasm \
  --build-arg QEMU_REPO_VERSION=idle-sleep \
  alpine-pw:latest ./out/           # add --target-arch=aarch64 for the ARM64 pack
```

The output pack is stripped of its dead migration snapshot, gzipped, uploaded to a GitHub
Release, and referenced by a **size-tagged filename** (`qemu64-rootfs-<bytes>.data.gz`,
`qemu-aarch64-engine-<bytes>.wasm.gz`, …) in `emulator.js` + `LocalServer.swift`. The size
tag is the cache-buster: change the image → the tag changes → devices re-download exactly
once. (The x86-64 engine binary ships in the app; the ARM64 engine and all rootfs images
are download-on-demand.)

---

## Engineering notes (the fun bugs)

Some of the problems this app had to solve are unusual enough to write down:

**1. Why `-smp 2` used to boot with one CPU.**
QEMU parsed it, created both vCPUs, both threads ran, the second CPU even *answered the
BIOS's wake-up call* — and Linux still saw one CPU. The culprit: SeaBIOS counts responding
CPUs into a bitmap written by the *application processor's thread*, and under the wasm
engine's memory model that write wasn't visible to the boot CPU when it built the MP
table, so the table listed one processor. Fix: enable **ACPI in the guest kernel** — QEMU
builds the MADT itself (single-threaded, lists every CPU), the kernel does its own
INIT/SIPI bring-up, and every core comes online.

**2. Why the core count could get "stuck."**
Selecting more cores wrote the setting and re-launched the guest — but a running
WebAssembly engine can't be re-instantiated in the same page realm (its emscripten pthread
workers and `SharedArrayBuffer` memory are one-shot), so the loader silently reused the live
module and kept the *first* boot's `-smp`. Fix: a 64-bit reboot now stashes the target
guest + cores + RAM in `sessionStorage` and reloads the page; the firmware boot path
(`boot.js`) picks that up and auto-resumes the guest in a fresh realm with the new setting.

**3. Why the emulator burned a core doing nothing.**
Emscripten's `poll()` returns immediately regardless of timeout, so QEMU's
`qemu_poll_ns()` degenerated into a busy-spin — ~1.2 host cores at an idle shell prompt.
The `idle-sleep` engine patch polls non-blocking and sleeps the *remaining* timeout on a
real futex in adaptive 1→8 ms slices; the tickless guest kernel then stops even the idle
scheduler tick. Idle host CPU dropped from ~120% to ~3–6%, and boot/parallel workloads got
*faster* — the spin had been starving the vCPU threads all along.

**4. Why the shipped engines were 3–4× too big.**
The QEMU/emscripten builds passed `-g`, which retained full DWARF debug sections in the
production `.wasm` (and extra debug metadata in the JS glue) — the majority of the binary.
Dropping `-g` for release cut the x86-64 engine 41.2 → 11.4 MB and the aarch64 engine
55.7 → 15.5 MB with **byte-identical codegen** (`-O3` unchanged), so no runtime-speed cost —
purely faster download/parse/instantiate, less resident memory, and lower JIT pressure.
`c2w` embeds its own Dockerfile, so the strip only takes effect when the build passes
`--dockerfile` pointing at the fork's recipe.

**5. Why the ARM64 guest crashed at 1.5 GB RAM.**
The aarch64 engine has a *fixed* 2300 MB WebAssembly heap. Booting with `-m 1536` and the
inherited `tb-size=500` (a 500 MB translation-block buffer) plus the `virt` machine's edk2
firmware overflowed it — *"memory access out of bounds"* the moment QEMU started, before the
guest kernel ran. (This was a latent crash in the shipped 1.5 GB ARM config too.) Fix:
lower the ARM `tb-size` to 192 (matching x86-64), freeing ~308 MB — now it boots at 1536 MB.

**6. Why `pip install numpy` needs NumPy 1.x here.**
NumPy 2.x musllinux wheels are compiled for the x86-64-v2 baseline (SSSE3/SSE4/POPCNT), and
the default emulated CPU (`qemu64`) doesn't advertise those. Advertising them used to break
guests outright: the wasm TCG backend's POPCNT wrote its result into its *source* register
(Go runtime panics, every new Android process crashing at the same address). That bug is
fixed, and since 1.1 the Linux guests get every instruction set the emulator supports (AVX2, FMA, AES-NI, SHA-NI, …) on top of `qemu64` by default; UEFI Setup can switch back to the plain `qemu64` set.
NumPy 1.x wheels detect CPU features at **runtime** and run correctly on it; a baked
`pip`/`uv` constraints file pins that line so a plain `pip install numpy` does the right thing.

**7. Why big guests ran 18× slower than they should.**
Each hot translated block becomes its own small WebAssembly module, and a cap limits how many live
instances exist. Evicted instances were only uncounted when a `FinalizationRegistry` callback
fired, which waits for JavaScript's garbage collector. Busy vCPU workers almost never GC, so once
a big working set filled the cap, *nothing new was compiled ever again* and the guest ran fully in
the interpreter. Freeing the cap slot at eviction made CPU-Z 18× and glmark2 8× faster.

**8. Why the translation cache flushed every eight seconds.**
QEMU's 256 MB code buffer held every translated block, and each block also stored its finished
wasm module, which was 75% of the bytes while only ~2% of blocks ever got compiled. Under Wine
the buffer filled and was flushed every ~8 s, throwing away all compiled code. Blocks now carry an
empty module and are re-translated into a scratch buffer only when they turn hot. That needs
care: live addresses biased into the scratch copy, matching alignment, and a final byte-compare
against the live block before compiling.

**9. Why every kernel memory allocation froze all CPUs.**
The guest kernel's SLUB allocator uses 16-byte `cmpxchg16b`, and the build container compiled
QEMU without `CONFIG_CMPXCHG128`, so every 16-byte atomic *load* fell back to
stop-the-world exclusive execution on all vCPUs. 16-byte loads and stores now go through the
engine's spinlock CAS. The first version of the fix halved multi-core speed by sending every
aligned SSE store through the lock; the shipped one only locks real 128-bit atomics.

**10. Why WebKit (the iPad's engine) was slower than Chrome on the same code.**
Sampling WebKit's own content process showed costs Chrome never has:
- wasm table growth one slot at a time, O(n) each, up to 25% of busy time;
- a `performance` property lookup on every clock read;
- seconds of optimizing-compiler time at every boot on one 43 KB interpreter switch;
- the classic, Asyncify-instrumented interpreter sometimes never reaching WebKit's fast tier.

The fixes, in order: pre-grow the table once, cache the clock object, split the switch into 21
small functions kept out of line, and make the compact interpreter loop the default.

**11. Why a third of the GPU benchmark was one instruction.**
A QEMU plugin that counts executed guest instructions by opcode showed that in glmark2's clear
scene, 33% of everything the emulated CPU ran was `rep movs`/`rep stos` iterations: frame copies,
the kernel's `clear_page` and `copy_user`. QEMU translates a string instruction as a block that does
*one* iteration and jumps back to itself, so a 4 KB page clear costs hundreds of block runs. A
helper now does every iteration that can't fault or touch a device in one call (pages that are
plain RAM in the TLB, forward direction, overlaps cut to the safe distance) and leaves the rest to
the ordinary path, so a page fault still stops on the exact iteration with the exact registers.
Guest memset went from 49 to 10,800 MB/s and the Terminal's glmark2 from 30 to 53.

**12. Why every SSE instruction saved and reloaded the guest's registers.**
SSE instructions are C helper calls in QEMU. A helper may read or write any guest register, so
TCG wrote every cached register back to memory before each call and reloaded them after, even
when the backend had already replaced the call with a single wasm SIMD instruction. Marking the
pure SSE helpers as not touching guest registers (`TCG_CALL_NO_RWG`) removed that traffic. The
`comiss`/`comisd` helpers wrote the flags directly, so they now return them instead. With the SIMD
inlining, CPU-Z single-thread rose about 10%; three test suites (float math, every inlined SIMD op with every shuffle
immediate and rounding mode, string copies with mid-copy faults) stay bit-identical to native
QEMU and to an x86 container in Docker.

---

## Privacy

Bootbox collects no data: no accounts, no analytics, no ads, no tracking. Guest images download
from this repository's GitHub releases, and the Linux and Android guests' internet traffic goes
straight from the device to the sites it contacts (the 32-bit engine for your own images uses a
public WebSocket relay instead, and can be switched offline). Details:
[privacy policy](https://yu314-coder.github.io/privacy.html#bootbox).

---

## Credits

Bootbox stands on excellent open source:

- **[v86](https://github.com/copy/v86)** — x86 virtualization in WebAssembly (BSD-2-Clause)
- **[QEMU](https://www.qemu.org/)** (GPL-2.0) via
  **[ktock/qemu-wasm](https://github.com/ktock/qemu-wasm)** — QEMU compiled to WebAssembly
- **[container2wasm](https://github.com/container2wasm/container2wasm)** (Apache-2.0) —
  container → wasm packaging, guest init, and the `c2w-net`/gVisor networking approach
- **[noVNC](https://github.com/novnc/noVNC)** (MPL-2.0) — the guest GUI viewer
- **[ReDroid](https://github.com/remote-android/redroid-doc)** — Android-in-container userspace
- **[LibVNCServer](https://github.com/LibVNC/libvncserver)** (GPL-2.0+) — Android framebuffer/input bridge
- **[xterm.js](https://github.com/xtermjs/xterm.js)** (MIT) +
  [xterm-pty](https://github.com/mame/xterm-pty) — the serial console
- **[iSH](https://github.com/ish-app/ish)** — whose classic File Provider implementation
  showed the way past "Syncing Paused"
- In the guest images: **[Alpine Linux](https://alpinelinux.org/)**,
  **[Android Open Source Project](https://source.android.com/)** (Apache-2.0),
  **[Wine](https://www.winehq.org/)** / wine-staging (LGPL-2.1),
  **[WebKitGTK](https://webkitgtk.org/)** (LGPL-2.1), **[Openbox](http://openbox.org/)** and
  **[tint2](https://gitlab.com/o9000/tint2)** (GPL-2.0), **[PCManFM](https://github.com/lxde/pcmanfm)**
  (GPL-2.0), **[mimalloc](https://github.com/microsoft/mimalloc)** (MIT), **[Mesa](https://mesa3d.org/)**
  (MIT), **[glmark2](https://github.com/glmark2/glmark2)** (GPL-3.0),
  **[sysbench](https://github.com/akopytov/sysbench)** (GPL-2.0), **[7-Zip](https://www.7-zip.org/)**
  (LGPL-2.1) and **[CPU-Z](https://www.cpuid.com/softwares/cpu-z.html)** (CPUID freeware, run
  unmodified under Wine)

Modified engine sources are published per the GPL: the app's engine in
[`engine/qemu-wasm/`](engine/qemu-wasm/), the guest-image build changes in the two forks above.
Guest Linux images are built from Alpine Linux packages. Bootbox does not download or include
Windows; any Windows image is user-supplied.

---

## License

App source (Swift + `web/js`): MIT. Vendored engines keep their own licenses (see Credits).
